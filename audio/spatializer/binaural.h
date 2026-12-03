// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <stdbool.h>
#include <stddef.h>

enum { BINAURAL_CHANNELS = 12, BINAURAL_TAPS = 128, BINAURAL_CROSSFADE = 240,
       BINAURAL_EQ_TAPS = 129, ROOM_TAPS = 4, ROOM_FRAMES = 2048,
       DELAY_PHASES = 128, DELAY_TAPS = 16 };

typedef struct {
    float x, y, z;
} Direction;

typedef struct {
    Direction speakers[BINAURAL_CHANNELS];
    Direction rotation;
    struct {
        unsigned channel, delay;
        float gain;
    } reflections[BINAURAL_CHANNELS][ROOM_TAPS];
    float arrivals[BINAURAL_CHANNELS][ROOM_FRAMES];
    float wall_lowpass[BINAURAL_CHANNELS], wall_alpha;
    unsigned room_cursor;
    float fractional_delay[DELAY_PHASES + 1][DELAY_TAPS];
    float history[BINAURAL_CHANNELS][2 * BINAURAL_TAPS];
    float filters[2][BINAURAL_CHANNELS][2][BINAURAL_TAPS];
    unsigned tail[BINAURAL_CHANNELS];
    unsigned channels;
    int lfe;
    unsigned rate;
    unsigned cursor;
    unsigned target;
    unsigned remaining;
    bool dirty;
    bool ready;
    // Low shelf that restores the bass the short KEMAR filters lose.
    float shelf_b[3], shelf_a[2], shelf_z[2][2];
    float limiter_gain, limiter_release;
    // Per-channel level/timbre correction toward the stereo downmix balance.
    const float *eq[BINAURAL_CHANNELS];
    float eq_history[BINAURAL_CHANNELS][2 * BINAURAL_EQ_TAPS];
    unsigned eq_tail[BINAURAL_CHANNELS];
    unsigned eq_cursor;
} Binaural;

Direction binaural_direction(float azimuth, float elevation);
void binaural_configure_room(Binaural *state);
void binaural_reset(Binaural *state);
void binaural_set_rotation(Binaural *state, Direction rotation);
void binaural_process(Binaural *state, size_t frames, const float *input, float *output,
                      bool accumulate);
