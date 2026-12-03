// SPDX-License-Identifier: Apache-2.0

#include "binaural.h"
#include "channel_eq.h"

#include <errno.h>
#include <hardware/audio_effect.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <system/audio_effects/effect_spatializer.h>

static const effect_descriptor_t descriptor = {
    .type = FX_IID_SPATIALIZER__,
    .uuid = {0xe5c292d6, 0x55c6, 0x4538, 0x9575, {0xf6, 0x85, 0x4f, 0xc5, 0xea, 0xc9}},
    .apiVersion = EFFECT_CONTROL_API_VERSION,
    .flags = EFFECT_FLAG_TYPE_INSERT | EFFECT_FLAG_INSERT_FIRST,
    .name = "Scout Binaural Spatializer",
    .implementor = "Scout",
};

typedef struct {
    const struct effect_interface_s *interface;
    Binaural renderer;
    Direction last_pose;
    audio_channel_mask_t input_mask;
    int back_left;
    int back_right;
    bool enabled;
    bool tracking;
    bool wide_back;
    bool accumulate;
} Spatializer;

static const uint32_t channel_masks[] = {
    4, AUDIO_CHANNEL_OUT_5POINT1, AUDIO_CHANNEL_OUT_5POINT1_SIDE,
    AUDIO_CHANNEL_OUT_7POINT1, AUDIO_CHANNEL_OUT_7POINT1POINT4,
};

_Static_assert(EQ_TAPS == BINAURAL_EQ_TAPS, "channel_eq.h does not match binaural.h");

static const struct {
    audio_channel_mask_t bit;
    int azimuth;
    int elevation;
    int eq;
} positions[] = {
    {AUDIO_CHANNEL_OUT_FRONT_LEFT,        -30,  0, EQ_FL},
    {AUDIO_CHANNEL_OUT_FRONT_RIGHT,        30,  0, EQ_FR},
    {AUDIO_CHANNEL_OUT_FRONT_CENTER,        0,  0, EQ_FC},
    {AUDIO_CHANNEL_OUT_LOW_FREQUENCY,       0,  0, -1},
    {AUDIO_CHANNEL_OUT_BACK_LEFT,        -150,  0, EQ_BL150},
    {AUDIO_CHANNEL_OUT_BACK_RIGHT,        150,  0, EQ_BR150},
    {AUDIO_CHANNEL_OUT_SIDE_LEFT,         -90,  0, EQ_SL},
    {AUDIO_CHANNEL_OUT_SIDE_RIGHT,         90,  0, EQ_SR},
    {AUDIO_CHANNEL_OUT_TOP_FRONT_LEFT,    -35, 45, EQ_TFL},
    {AUDIO_CHANNEL_OUT_TOP_FRONT_RIGHT,    35, 45, EQ_TFR},
    {AUDIO_CHANNEL_OUT_TOP_BACK_LEFT,    -145, 45, EQ_TBL},
    {AUDIO_CHANNEL_OUT_TOP_BACK_RIGHT,    145, 45, EQ_TBR},
};

static void update_back_speakers(Spatializer *effect) {
    const float azimuth = effect->wide_back ? 110.f : 150.f;
    if (effect->back_left >= 0) {
        effect->renderer.speakers[effect->back_left] = binaural_direction(-azimuth, 0.f);
        effect->renderer.eq[effect->back_left] =
                channel_eq[effect->wide_back ? EQ_BL110 : EQ_BL150];
    }
    if (effect->back_right >= 0) {
        effect->renderer.speakers[effect->back_right] = binaural_direction(azimuth, 0.f);
        effect->renderer.eq[effect->back_right] =
                channel_eq[effect->wide_back ? EQ_BR110 : EQ_BR150];
    }
    effect->renderer.dirty = true;
}

static int configure(Spatializer *effect, const effect_config_t *config) {
    const buffer_config_t *input = &config->inputCfg;
    const buffer_config_t *output = &config->outputCfg;
    bool supported_mask = false;
    for (unsigned i = 1; i <= channel_masks[0]; ++i) {
        supported_mask |= input->channels == channel_masks[i];
    }
    if (!supported_mask || output->channels != AUDIO_CHANNEL_OUT_STEREO
            || input->format != AUDIO_FORMAT_PCM_FLOAT || output->format != AUDIO_FORMAT_PCM_FLOAT
            || input->samplingRate != output->samplingRate
            || (input->samplingRate != 48000 && input->samplingRate != 44100)
            || input->accessMode != EFFECT_BUFFER_ACCESS_READ
            || (output->accessMode != EFFECT_BUFFER_ACCESS_WRITE
                && output->accessMode != EFFECT_BUFFER_ACCESS_ACCUMULATE)) {
        return -EINVAL;
    }

    effect->accumulate = output->accessMode == EFFECT_BUFFER_ACCESS_ACCUMULATE;
    if (effect->input_mask == input->channels && effect->renderer.rate == input->samplingRate) {
        return 0;
    }

    Binaural *renderer = &effect->renderer;
    renderer->channels = 0;
    renderer->lfe = -1;
    renderer->rate = input->samplingRate;
    effect->input_mask = input->channels;
    effect->back_left = effect->back_right = -1;
    effect->wide_back = input->channels == AUDIO_CHANNEL_OUT_5POINT1;
    // Android position masks pack interleaved samples in ascending bit order.
    for (unsigned i = 0; i < sizeof(positions) / sizeof(positions[0]); ++i) {
        const audio_channel_mask_t bit = positions[i].bit;
        if ((input->channels & bit) == 0) {
            continue;
        }
        const unsigned channel = renderer->channels++;
        renderer->speakers[channel] = binaural_direction(positions[i].azimuth,
                                                         positions[i].elevation);
        renderer->eq[channel] = positions[i].eq >= 0 ? channel_eq[positions[i].eq] : NULL;
        if (bit == AUDIO_CHANNEL_OUT_LOW_FREQUENCY) {
            renderer->lfe = channel;
        } else if (bit == AUDIO_CHANNEL_OUT_BACK_LEFT) {
            effect->back_left = channel;
        } else if (bit == AUDIO_CHANNEL_OUT_BACK_RIGHT) {
            effect->back_right = channel;
        }
    }
    update_back_speakers(effect);
    binaural_reset(renderer);
    return 0;
}

static int32_t process(effect_handle_t handle, audio_buffer_t *input, audio_buffer_t *output) {
    Spatializer *effect = (Spatializer *)handle;
    if (effect == NULL || input == NULL || output == NULL || input->f32 == NULL
            || output->f32 == NULL || input->frameCount != output->frameCount
            || effect->input_mask == AUDIO_CHANNEL_NONE) {
        return -EINVAL;
    }
    if (!effect->enabled) {
        return -ENODATA;
    }
    binaural_process(&effect->renderer, input->frameCount, input->f32, output->f32,
                      effect->accumulate);
    return 0;
}

static int set_parameter(Spatializer *effect, uint32_t key, const uint8_t *value, uint32_t size) {
    switch (key) {
    case SPATIALIZER_PARAM_LEVEL:
        return size == 1 && value[0] <= SPATIALIZATION_LEVEL_MULTICHANNEL ? 0 : -EINVAL;
    case SPATIALIZER_PARAM_HEADTRACKING_MODE:
        if (size != 1 || value[0] > 3) {
            return -EINVAL;
        }
        // The AIDL HeadTracking.Mode enum has DISABLED=1, RELATIVE_WORLD=2,
        // RELATIVE_SCREEN=3. The framework supplies an identity pose on disable.
        effect->tracking = value[0] >= 2;
        if (!effect->tracking) {
            effect->last_pose = (Direction){0};
        }
        binaural_set_rotation(&effect->renderer, effect->last_pose);
        return 0;
    case SPATIALIZER_PARAM_HEAD_TO_STAGE: {
        float pose[6];
        if (size != sizeof(pose)) {
            return -EINVAL;
        }
        memcpy(pose, value, sizeof(pose));
        for (unsigned i = 0; i < 6; ++i) {
            if (!isfinite(pose[i])) {
                return -EINVAL;
            }
        }
        const float magnitude_squared = pose[3] * pose[3] + pose[4] * pose[4] + pose[5] * pose[5];
        if (magnitude_squared > 40.f) {
            return -EINVAL;
        }
        effect->last_pose = (Direction){pose[3], pose[4], pose[5]};
        if (effect->tracking) {
            binaural_set_rotation(&effect->renderer, effect->last_pose);
        }
        return 0;
    }
    case SPATIALIZER_PARAM_HEADTRACKING_CONNECTION: {
        // Legacy framework encodes the connection mode and sensor handle as uint32_t.
        uint32_t mode;
        if (size != 2 * sizeof(mode)) {
            return -EINVAL;
        }
        memcpy(&mode, value, sizeof(mode));
        return mode == HEADTRACKING_CONNECTION_FRAMEWORK_PROCESSED ? 0 : -EINVAL;
    }
    case SPATIALIZER_PARAM_INPUT_CHANNEL_MASK: {
        if (size == 0 || size % sizeof(uint32_t) != 0) {
            return -EINVAL;
        }
        bool wide = true;
        for (uint32_t offset = 0; offset < size; offset += sizeof(uint32_t)) {
            uint32_t mask;
            memcpy(&mask, value + offset, sizeof(mask));
            wide &= mask == AUDIO_CHANNEL_OUT_5POINT1;
        }
        if (wide != effect->wide_back) {
            effect->wide_back = wide;
            update_back_speakers(effect);
            binaural_configure_room(&effect->renderer);
        }
        return 0;
    }
    // The app supplies these even for fixed, head-relative headphone geometry.
    case SPATIALIZER_PARAM_DISPLAY_ORIENTATION:
    case SPATIALIZER_PARAM_HINGE_ANGLE:
        return size == sizeof(float) ? 0 : -EINVAL;
    case SPATIALIZER_PARAM_FOLD_STATE:
        return size == 1 ? 0 : -EINVAL;
    default:
        return -EINVAL;
    }
}

static int get_parameter(uint32_t key, effect_param_t *reply, uint32_t capacity) {
    static const uint8_t levels[] = {
        2, SPATIALIZATION_LEVEL_NONE, SPATIALIZATION_LEVEL_MULTICHANNEL,
    };
    static const uint8_t head_tracking[] = {1};
    static const uint8_t modes[] = {1, SPATIALIZATION_MODE_BINAURAL};
    static const uint8_t connections[] = {1, HEADTRACKING_CONNECTION_FRAMEWORK_PROCESSED};
    const void *source;
    uint32_t size;
    switch (key) {
    case SPATIALIZER_PARAM_SUPPORTED_LEVELS:
        source = levels;
        size = sizeof(levels);
        break;
    case SPATIALIZER_PARAM_HEADTRACKING_SUPPORTED:
        source = head_tracking;
        size = sizeof(head_tracking);
        break;
    case SPATIALIZER_PARAM_SUPPORTED_SPATIALIZATION_MODES:
        source = modes;
        size = sizeof(modes);
        break;
    case SPATIALIZER_PARAM_SUPPORTED_HEADTRACKING_CONNECTION:
        source = connections;
        size = sizeof(connections);
        break;
    case SPATIALIZER_PARAM_SUPPORTED_CHANNEL_MASKS:
    case SPATIALIZER_PARAM_SPATIALIZED_CHANNEL_MASKS:
        source = channel_masks;
        size = sizeof(channel_masks);
        break;
    default:
        return -EINVAL;
    }
    if (size > capacity || size > reply->vsize) {
        return -EINVAL;
    }
    memcpy(reply->data + sizeof(key), source, size);
    reply->vsize = size;
    return 0;
}

static int32_t command(effect_handle_t handle, uint32_t code, uint32_t cmd_size, void *cmd,
                       uint32_t *reply_size, void *reply) {
    const uint32_t header_size = sizeof(effect_param_t) + sizeof(uint32_t);
    Spatializer *effect = (Spatializer *)handle;
    if (effect == NULL) {
        return -EINVAL;
    }
    if (code == EFFECT_CMD_RESET) {
        binaural_reset(&effect->renderer);
        return 0;
    }
    if (code == EFFECT_CMD_SET_DEVICE || code == EFFECT_CMD_SET_AUDIO_MODE
            || code == EFFECT_CMD_SET_VOLUME) {
        return 0;
    }
    if (code == EFFECT_CMD_GET_PARAM) {
        if (cmd == NULL || cmd_size < header_size || reply == NULL || reply_size == NULL
                || *reply_size < header_size || ((effect_param_t *)cmd)->psize != sizeof(uint32_t)) {
            return -EINVAL;
        }
        effect_param_t *param = reply;
        memcpy(param, cmd, header_size);
        uint32_t key;
        memcpy(&key, param->data, sizeof(key));
        param->status = get_parameter(key, param, *reply_size - header_size);
        if (param->status != 0) {
            param->vsize = 0;
        }
        *reply_size = header_size + param->vsize;
        return 0;
    }
    if (reply_size == NULL || *reply_size != sizeof(int32_t) || reply == NULL) {
        return -EINVAL;
    }

    int32_t status = 0;
    switch (code) {
    case EFFECT_CMD_INIT:
        effect->enabled = false;
        effect->tracking = false;
        effect->last_pose = (Direction){0};
        binaural_set_rotation(&effect->renderer, effect->last_pose);
        binaural_reset(&effect->renderer);
        break;
    case EFFECT_CMD_SET_CONFIG:
        status = cmd != NULL && cmd_size == sizeof(effect_config_t)
                ? configure(effect, cmd) : -EINVAL;
        break;
    case EFFECT_CMD_ENABLE:
        if (effect->input_mask == AUDIO_CHANNEL_NONE) {
            status = -EINVAL;
        } else {
            effect->enabled = true;
            binaural_reset(&effect->renderer);
        }
        break;
    case EFFECT_CMD_DISABLE:
        effect->enabled = false;
        break;
    case EFFECT_CMD_SET_PARAM: {
        const effect_param_t *param = cmd;
        if (param == NULL || cmd_size < header_size || param->psize != sizeof(uint32_t)
                || param->vsize > cmd_size - header_size) {
            return -EINVAL;
        }
        uint32_t key;
        memcpy(&key, param->data, sizeof(key));
        status = set_parameter(effect, key, (const uint8_t *)param->data + sizeof(key),
                               param->vsize);
        break;
    }
    default:
        return -EINVAL;
    }
    memcpy(reply, &status, sizeof(status));
    return 0;
}

static int32_t instance_descriptor(effect_handle_t handle, effect_descriptor_t *output) {
    if (handle == NULL || output == NULL) {
        return -EINVAL;
    }
    *output = descriptor;
    return 0;
}

static const struct effect_interface_s interface = {
    .process = process,
    .command = command,
    .get_descriptor = instance_descriptor,
};

static int32_t create(const effect_uuid_t *uuid, int32_t session, int32_t io,
                      effect_handle_t *handle) {
    (void)session;
    (void)io;
    if (uuid == NULL || handle == NULL || memcmp(uuid, &descriptor.uuid, sizeof(*uuid)) != 0) {
        return -EINVAL;
    }
    Spatializer *effect = calloc(1, sizeof(*effect));
    if (effect == NULL) {
        return -ENOMEM;
    }
    effect->interface = &interface;
    effect->back_left = effect->back_right = -1;
    *handle = (effect_handle_t)&effect->interface;
    return 0;
}

static int32_t release(effect_handle_t handle) {
    free(handle);
    return 0;
}

static int32_t library_descriptor(const effect_uuid_t *uuid, effect_descriptor_t *output) {
    if (uuid == NULL || output == NULL || memcmp(uuid, &descriptor.uuid, sizeof(*uuid)) != 0) {
        return -EINVAL;
    }
    *output = descriptor;
    return 0;
}

__attribute__((visibility("default"))) audio_effect_library_t AUDIO_EFFECT_LIBRARY_INFO_SYM = {
    .tag = AUDIO_EFFECT_LIBRARY_TAG,
    .version = EFFECT_LIBRARY_API_VERSION,
    .name = "Scout Binaural Spatializer",
    .implementor = "Scout",
    .create_effect = create,
    .release_effect = release,
    .get_descriptor = library_descriptor,
};
