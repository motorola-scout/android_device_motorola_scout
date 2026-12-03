// SPDX-License-Identifier: Apache-2.0

#include "binaural.h"

#include <math.h>
#include <stdint.h>
#include <string.h>
#if defined(__aarch64__)
#include <arm_neon.h>
#endif

#include "kemar_hrtf.h"

#define DEGREES_TO_RADIANS 0.017453292519943295f
#define RADIANS_TO_DEGREES 57.29577951308232f

enum { MEASURED_TAPS = 96 };
static const float elevations[] = {-40, -20, 0, 20, 40, 60, 80, 90};

Direction binaural_direction(float azimuth, float elevation) {
    azimuth *= DEGREES_TO_RADIANS;
    elevation *= DEGREES_TO_RADIANS;
    const float horizontal = cosf(elevation);
    // Android head coordinates: right, forward, up.
    return (Direction){sinf(azimuth) * horizontal, cosf(azimuth) * horizontal, sinf(elevation)};
}

static Direction rotate(Direction point, Direction axis, float sine, float cosine) {
    const float along = (axis.x * point.x + axis.y * point.y + axis.z * point.z)
                        * (1.f - cosine);
    return (Direction){
        point.x * cosine + (axis.y * point.z - axis.z * point.y) * sine + axis.x * along,
        point.y * cosine + (axis.z * point.x - axis.x * point.z) * sine + axis.y * along,
        point.z * cosine + (axis.x * point.y - axis.y * point.x) * sine + axis.z * along,
    };
}

static void load_filters(float filters[2][BINAURAL_TAPS], Direction direction, const Binaural *state) {
    const float azimuth = atan2f(direction.x, direction.y) * RADIANS_TO_DEGREES;
    const float elevation = asinf(fminf(1.f, fmaxf(-1.f, direction.z))) * RADIANS_TO_DEGREES;
    const float az_position = fminf(12.f, fabsf(azimuth) / 15.f);
    const unsigned az_low = (unsigned)fminf(11.f, az_position);
    const float az_weight = az_position - az_low;
    unsigned el_low = 0;
    while (el_low < 6 && elevation > elevations[el_low + 1]) {
        ++el_low;
    }
    const float el_weight = fminf(1.f, fmaxf(0.f,
            (elevation - elevations[el_low]) / (elevations[el_low + 1] - elevations[el_low])));
    const float weights[] = {
        (1.f - el_weight) * (1.f - az_weight), (1.f - el_weight) * az_weight,
        el_weight * (1.f - az_weight), el_weight * az_weight,
    };
    const float ratio = 48000.f / state->rate;
    for (unsigned ear = 0; ear < 2; ++ear) {
        const unsigned measured_ear = azimuth < 0 ? 1 - ear : ear;
        const int16_t *responses[] = {
            kemar[el_low][az_low][measured_ear], kemar[el_low][az_low + 1][measured_ear],
            kemar[el_low + 1][az_low][measured_ear], kemar[el_low + 1][az_low + 1][measured_ear],
        };
        float aligned[MEASURED_TAPS + 2 * DELAY_TAPS] = {0};
        float delay = 0.f;
        for (unsigned i = 0; i < 4; ++i) {
            delay += weights[i] * responses[i][0] / 256.f;
            for (unsigned tap = 0; tap < MEASURED_TAPS; ++tap) {
                aligned[tap + DELAY_TAPS] += weights[i] * responses[i][tap + 1] / 32768.f;
            }
        }
        memset(filters[ear], 0, sizeof(filters[ear]));
        for (unsigned tap = 0; tap < BINAURAL_TAPS; ++tap) {
            const float position = tap * ratio - delay + DELAY_TAPS;
            if (position >= DELAY_TAPS / 2 && position < MEASURED_TAPS + 1.5f * DELAY_TAPS) {
                const unsigned index = (unsigned)position;
                const unsigned phase = (unsigned)((position - index) * DELAY_PHASES + 0.5f);
                const float *samples = aligned + index - (DELAY_TAPS / 2 - 1);
                float value = 0.f;
                for (unsigned k = 0; k < DELAY_TAPS; ++k)
                    value += samples[k] * state->fractional_delay[phase][k];
                filters[ear][tap] = value;
            }
        }
    }
}

static void update_filters(Binaural *state) {
    const Direction rotation = state->rotation;
    const float angle = sqrtf(rotation.x * rotation.x + rotation.y * rotation.y
                              + rotation.z * rotation.z);
    // Apply HEAD_TO_STAGE as given. Inverting it made sources follow the
    // head on Moto Buds+ (look right, front source moved to the right ear).
    const Direction axis = angle > 1e-6f
            ? (Direction){rotation.x / angle, rotation.y / angle, rotation.z / angle}
            : (Direction){0.f, 0.f, 1.f};
    const float sine = sinf(angle);
    const float cosine = cosf(angle);
    state->target ^= 1;
    for (unsigned channel = 0; channel < state->channels; ++channel) {
        if ((int)channel != state->lfe) {
            load_filters(state->filters[state->target][channel],
                         rotate(state->speakers[channel], axis, sine, cosine), state);
        }
    }
    state->remaining = state->ready ? BINAURAL_CROSSFADE : 0;
    state->ready = true;
    state->dirty = false;
}

static float convolve(const float *history, const float *filter) {
#if defined(__aarch64__)
    float32x4_t a = vdupq_n_f32(0);
    float32x4_t b = a;
    for (unsigned i = 0; i < BINAURAL_TAPS; i += 8) {
        a = vfmaq_f32(a, vld1q_f32(history + i), vld1q_f32(filter + i));
        b = vfmaq_f32(b, vld1q_f32(history + i + 4), vld1q_f32(filter + i + 4));
    }
    return vaddvq_f32(vaddq_f32(a, b));
#else
    float sum = 0.f;
    for (unsigned i = 0; i < BINAURAL_TAPS; ++i) {
        sum += history[i] * filter[i];
    }
    return sum;
#endif
}

// The 96-tap KEMAR responses roll off below about 250 Hz (about -10 dB at
// 31-63 Hz relative to the midrange). An RBJ low shelf at 120 Hz, +10 dB,
// slope 1, restores a downmix-like bass balance.
enum { SHELF_HZ = 120 };
#define SHELF_DB 10.f
#define OUTPUT_GAIN 0.45f
// LFE goes to both ears at -3 dB after the output gain, like the stereo downmix.
#define LFE_GAIN (0.7071f / OUTPUT_GAIN)
#define LIMIT 0.89f

static void init_shelf(Binaural *state) {
    const float rate = state->rate ? (float)state->rate : 48000.f;
    const float A = powf(10.f, SHELF_DB / 40.f);
    const float w = 2.f * (float)M_PI * SHELF_HZ / rate;
    const float cw = cosf(w), sw = sinf(w);
    const float alpha = sw / 2.f * sqrtf(2.f);  // shelf slope S = 1
    const float k = 2.f * sqrtf(A) * alpha;
    const float a0 = (A + 1.f) + (A - 1.f) * cw + k;
    state->shelf_b[0] = A * ((A + 1.f) - (A - 1.f) * cw + k) / a0;
    state->shelf_b[1] = 2.f * A * ((A - 1.f) - (A + 1.f) * cw) / a0;
    state->shelf_b[2] = A * ((A + 1.f) - (A - 1.f) * cw - k) / a0;
    state->shelf_a[0] = -2.f * ((A - 1.f) + (A + 1.f) * cw) / a0;
    state->shelf_a[1] = ((A + 1.f) + (A - 1.f) * cw - k) / a0;
    memset(state->shelf_z, 0, sizeof(state->shelf_z));
    state->limiter_gain = 1.f;
    // Recover from limiting over about 150 ms.
    state->limiter_release = 1.f / (0.15f * rate);
}

static float shelf(Binaural *state, unsigned ear, float x) {
    float *z = state->shelf_z[ear];
    const float y = state->shelf_b[0] * x + z[0];
    z[0] = state->shelf_b[1] * x - state->shelf_a[0] * y + z[1];
    z[1] = state->shelf_b[2] * x - state->shelf_a[1] * y;
    return y;
}

// First-order image sources for two lateral walls and two rear-facing panels.
void binaural_configure_room(Binaural *state) {
    static const float panels[ROOM_TAPS][4] = {
        {-1.f, 0.f, 2.9f, .32f}, {1.f, 0.f, 2.9f, .32f},
        {-.707107f, -.707107f, 4.2f, .24f}, {.707107f, -.707107f, 4.2f, .24f}
    };
    const float radius = 1.5f;
    for (unsigned ch = 0; ch < state->channels; ++ch) {
        Direction s = state->speakers[ch];
        for (unsigned k = 0; k < ROOM_TAPS; ++k) {
            const float *p = panels[k];
            float offset = 2.f * (p[2] - radius * (p[0]*s.x + p[1]*s.y));
            Direction image = {radius*s.x + offset*p[0], radius*s.y + offset*p[1], radius*s.z};
            float distance = sqrtf(image.x*image.x + image.y*image.y + image.z*image.z);
            float best = -INFINITY;
            unsigned dest = 0;
            for (unsigned j = 0; j < state->channels; ++j) {
                Direction v = state->speakers[j];
                float dot = image.x*v.x + image.y*v.y + image.z*v.z;
                if ((int)j != state->lfe && dot > best) { best = dot; dest = j; }
            }
            state->reflections[ch][k].channel = dest;
            state->reflections[ch][k].delay = lroundf((distance-radius)*state->rate/343.f);
            state->reflections[ch][k].gain = p[3]*radius/distance;
        }
    }
}

static void init_fractional_delay(Binaural *state) {
    const float cutoff = fminf(1.f, state->rate / 48000.f);
    for (unsigned phase = 0; phase <= DELAY_PHASES; ++phase) {
        float sum = 0.f;
        for (unsigned k = 0; k < DELAY_TAPS; ++k) {
            float x = (float)k - (DELAY_TAPS / 2 - 1) - (float)phase / DELAY_PHASES;
            float w = (float)M_PI * x / (DELAY_TAPS / 2);
            float window = .42f + .5f*cosf(w) + .08f*cosf(2.f*w);
            float sinc = fabsf(x) < 1.e-6f ? cutoff : sinf((float)M_PI*cutoff*x)/((float)M_PI*x);
            state->fractional_delay[phase][k] = window*sinc;
            sum += window*sinc;
        }
        for (unsigned k = 0; k < DELAY_TAPS; ++k)
            state->fractional_delay[phase][k] /= sum;
    }
}

void binaural_reset(Binaural *state) {
    init_shelf(state);
    if (state->rate) {
        init_fractional_delay(state);
        binaural_configure_room(state);
        state->wall_alpha = 1.f - expf(-2.f * (float)M_PI * 4200.f / state->rate);
    }
    memset(state->arrivals, 0, sizeof(state->arrivals));
    memset(state->wall_lowpass, 0, sizeof(state->wall_lowpass));
    state->room_cursor = 0;
    memset(state->eq_history, 0, sizeof(state->eq_history));
    memset(state->eq_tail, 0, sizeof(state->eq_tail));
    state->eq_cursor = 0;
    memset(state->history, 0, sizeof(state->history));
    memset(state->tail, 0, sizeof(state->tail));
    state->cursor = 0;
    state->remaining = 0;
    state->ready = false;
    state->dirty = true;
}

void binaural_set_rotation(Binaural *state, Direction rotation) {
    if (rotation.x != state->rotation.x || rotation.y != state->rotation.y
            || rotation.z != state->rotation.z) {
        state->rotation = rotation;
        state->dirty = true;
    }
}

void binaural_process(Binaural *state, size_t frames, const float *input, float *output,
                      bool accumulate) {
    for (size_t frame = 0; frame < frames; ++frame) {
        if (state->dirty && state->remaining == 0) {
            update_filters(state);
        }
        const unsigned cursor = (state->cursor - 1) & (BINAURAL_TAPS - 1);
        const unsigned eq_cursor = state->eq_cursor == 0 ? BINAURAL_EQ_TAPS - 1
                                                         : state->eq_cursor - 1;
        const float old_weight = (float)state->remaining / BINAURAL_CROSSFADE;
        float mix[2] = {0.f, 0.f};
        float lfe = 0.f;
        for (unsigned channel = 0; channel < state->channels; ++channel) {
            const float value_in = *input++;
            const float sample = isfinite(value_in) ? value_in : 0.f;
            if ((int)channel == state->lfe) {
                lfe = LFE_GAIN * sample;
                continue;
            }
            // Only the dry input excites the room. Arrivals follow the same
            // head-tracked HRTF path as a speaker at their incident direction.
            const unsigned pos = state->room_cursor;
            float wall = state->wall_lowpass[channel];
            wall += state->wall_alpha * (sample - wall);
            state->wall_lowpass[channel] = fabsf(wall) < 1.e-20f ? 0.f : wall;
            if (state->wall_lowpass[channel] != 0.f) {
                for (unsigned k = 0; k < ROOM_TAPS; ++k) {
                    unsigned dest = state->reflections[channel][k].channel;
                    unsigned at = (pos + state->reflections[channel][k].delay) & (ROOM_FRAMES - 1);
                    state->arrivals[dest][at] += wall * state->reflections[channel][k].gain;
                }
            }
            const float received = sample + state->arrivals[channel][pos];
            state->arrivals[channel][pos] = 0.f;
            float sample_eq = received;
            if (state->eq[channel] != NULL) {
                float *eq_history = state->eq_history[channel];
                eq_history[eq_cursor] = eq_history[eq_cursor + BINAURAL_EQ_TAPS] = received;
                if (received != 0.f) {
                    state->eq_tail[channel] = BINAURAL_EQ_TAPS;
                }
                sample_eq = 0.f;
                if (state->eq_tail[channel] != 0) {
                    --state->eq_tail[channel];
                    const float *taps = state->eq[channel];
                    const float *recent = eq_history + eq_cursor;
                    for (unsigned tap = 0; tap < BINAURAL_EQ_TAPS; ++tap) {
                        sample_eq += recent[tap] * taps[tap];
                    }
                }
            }
            float *history = state->history[channel];
            history[cursor] = history[cursor + BINAURAL_TAPS] = sample_eq;
            if (sample_eq != 0.f) {
                state->tail[channel] = BINAURAL_TAPS;
            }
            if (state->tail[channel] == 0) {
                continue;
            }
            --state->tail[channel];
            for (unsigned ear = 0; ear < 2; ++ear) {
                float value = convolve(history + cursor, state->filters[state->target][channel][ear]);
                if (state->remaining != 0) {
                    const float old = convolve(history + cursor,
                            state->filters[state->target ^ 1][channel][ear]);
                    value += old_weight * (old - value);
                }
                mix[ear] += value;
            }
        }
        float out[2];
        for (unsigned ear = 0; ear < 2; ++ear) {
            out[ear] = OUTPUT_GAIN * (shelf(state, ear, mix[ear]) + lfe);
        }
        // Peak limiter: instant attack, slow release, then a hard safety clip.
        const float peak = fmaxf(fabsf(out[0]), fabsf(out[1]));
        float gain = fminf(1.f, state->limiter_gain + state->limiter_release);
        if (peak * gain > LIMIT) {
            gain = LIMIT / peak;
        }
        state->limiter_gain = gain;
        for (unsigned ear = 0; ear < 2; ++ear) {
            const float value = fminf(1.f, fmaxf(-1.f, gain * out[ear]));
            output[ear] = accumulate ? output[ear] + value : value;
        }
        output += 2;
        state->room_cursor = (state->room_cursor + 1) & (ROOM_FRAMES - 1);
        state->cursor = cursor;
        state->eq_cursor = eq_cursor;
        if (state->remaining != 0) {
            --state->remaining;
        }
    }
}
