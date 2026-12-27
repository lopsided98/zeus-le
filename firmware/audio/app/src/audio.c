// SPDX-License-Identifier: GPL-3.0-or-later
#include "audio.h"

#include <errno.h>
#include <hal/nrf_clock.h>
#include <hal/nrf_i2s.h>
#include <helpers/nrfx_gppi.h>
#include <math.h>
#include <nrfx_egu.h>
#include <zephyr/drivers/i2s.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/settings/settings.h>

#include "drivers/input_codec.h"
#include "fixed.h"
#include "freq_ctlr.h"
#include "freq_est.h"
#include "record.h"
#include "sync_timer.h"
#include "zeus/util.h"

LOG_MODULE_REGISTER(audio, LOG_LEVEL_DBG);

struct audio_block_time {
    /// Number of timer ticks (as Q32.32) that should have elapsed from the time
    /// I2S was started to the start of the I2S buffer.
    qu32_32 i2s_time;
    /// Local timer count captured at the start of the I2S buffer. This is a
    /// local timestamp, before correction by the state estimator.
    uint32_t ref_time;
};

/// Peak hold used to prevent modulation of the high/low gain channel mixing
/// factor as the audio signal repeatedly crosses zero.
struct peak_hold {
    /// Current peak value
    float peak;  // Current peak value
    /// Remaining samples in hold phase
    uint32_t hold_counter;
    /// Number of samples to hold each time a new peak is reached
    uint32_t hold_samples;
    /// Expontial decay coefficient used to decay the peak after the hold time
    /// expires.
    float release_coeff;
};

struct audio_float_params {
    // Scaling for high gain channel to place it on the same scale as the low
    // gain channel
    float gain_ratio_inv;
    /// Amplitude of the high gain channel (after scaling) that starts the
    /// transition to the low gain channel.
    float transition_low;
    /// Inverse
    float transition_inv_span;
    float cal_high;
    float cal_low;
    float cal_filter_alpha;
    _Atomic bool cal_enabled;
    float cal_gain;
};

#define AUDIO_CHANNEL_HIGH_GAIN AUDIO_CHANNEL_FRONT_LEFT
#define AUDIO_CHANNEL_LOW_GAIN AUDIO_CHANNEL_FRONT_RIGHT

#define AUDIO_FLOAT_DEFAULT_GAIN_OFFSET_0_5_DB (30 * 2)  // 0.5 dB units
#define AUDIO_FLOAT_TRANSITION_LOW_DB (-12)
#define AUDIO_FLOAT_TRANSITION_HIGH_DB (-6)
#define AUDIO_FLOAT_CAL_LOW_DB (-50)
#define AUDIO_FLOAT_CAL_HIGH_DB (-6)
#define AUDIO_FLOAT_CAL_FILTER_TAU (1.0f)

#define AUDIO_SAMPLE_RATE_HZ (48000)
// TODO: sample rate must currently be divisible by the number of samples
#define AUDIO_BLOCK_SIZE (14400)
#if IS_ENABLED(CONFIG_I2S_NRFX)
// Queue size limits the number of buffered blocks, so no point having more than
// the queue size plus one for the block currently being used by the hardware.
#define AUDIO_BLOCK_COUNT (CONFIG_I2S_NRFX_RX_BLOCK_COUNT + 1)
#else
#define AUDIO_BLOCK_COUNT 5
#endif

K_MEM_SLAB_DEFINE_STATIC(audio_slab, AUDIO_BLOCK_SIZE, AUDIO_BLOCK_COUNT, 4);

static K_SEM_DEFINE(audio_started, 0, 1);
static K_THREAD_STACK_DEFINE(audio_thread_stack, 2048);

#define AUDIO_SYNC_ENABLED IS_ENABLED(CONFIG_I2S_NRFX)

#define AUDIO_EGU_IDX 0
#define AUDIO_EGU_IRQ_PRIO IRQ_PRIO_LOWEST

#if AUDIO_SYNC_ENABLED
#define AUDIO_HFCLKAUDIO_FREQ_NOMINAL \
    DT_PROP(DT_NODELABEL(hfclkaudio), hfclkaudio_frequency)
#else
#define AUDIO_HFCLKAUDIO_FREQ_NOMINAL 12288000
#endif

#define AUDIO_HFCLKAUDIO_FREQ_REG_MIN 36834
#define AUDIO_HFCLKAUDIO_FREQ_REG_MAX 42874

static K_MUTEX_DEFINE(audio_mutex);
static K_MUTEX_DEFINE(audio_float_mutex);

K_MSGQ_DEFINE(audio_block_time_queue, sizeof(struct audio_block_time),
              AUDIO_BLOCK_COUNT, 1);

static const struct audio_config {
    struct k_mutex *mutex;
    const struct device *const codec;
    const struct device *const i2s;
    struct k_mem_slab *const slab;
    struct k_sem *const started;

    const struct freq_est_config freq_est_cfg;
    const struct freq_ctlr freq_ctlr;

    struct k_msgq *const block_time_queue;

    struct k_mutex *float_mutex;
} audio_config = {
    .mutex = &audio_mutex,
    .codec = DEVICE_DT_GET(DT_ALIAS(codec)),
    .i2s = DEVICE_DT_GET(DT_ALIAS(i2s)),
    .slab = &audio_slab,
    .started = &audio_started,

    .freq_est_cfg =
        {
            .nominal_freq = ZEUS_TIME_NOMINAL_FREQ,
            .k_u = 32e6 / (12.0 * (1 << 16) * AUDIO_HFCLKAUDIO_FREQ_NOMINAL),
            .q_theta = 0.0,
            .q_f = 256.0,
            .r = 390625.0,
            .p0 = 1e6,
            .outlier_threshold = 20.0f,
            .outlier_resync_count = 5,
        },
    .freq_ctlr =
        {
            .k_theta = 4.03747559e-11,
            .k_f = 6.45996094e-05,
            .max_step = 1000,
        },
    .block_time_queue = &audio_block_time_queue,

    .float_mutex = &audio_float_mutex,
};

static struct audio_data {
    nrfx_egu_t egu;
    _Atomic bool init;
    /// Whether audio has been requested to start
    bool running;
    struct k_thread thread;
    /// Audio sampling period (Q32.32)
    qu32_32 sample_period;
    /// Time increment per buffer (Q32.32)
    qu32_32 block_duration;
    struct freq_est freq_est;
    /// Number of timer ticks (as Q32.32) that should have elapsed from the time
    /// I2S was started to the start of the latest I2S buffer.
    qu32_32 i2s_time;
    /// Controller target phase difference between the elapsed ticks counter
    /// (`i2s_time` variable) and central time (recovered via state estimator).
    /// This is set once after both I2S has started and the state estimator is
    /// initialized.
    qu32_32 target_theta;
    /// Last controller input
    int16_t hfclkaudio_increment;

    struct audio_float_params float_params;
    struct peak_hold float_mix_hold;
} audio_data = {
    .egu = NRFX_EGU_INSTANCE(NRF_EGU_INST_GET(AUDIO_EGU_IDX)),
};

NRFX_INSTANCE_IRQ_HANDLER_DEFINE(egu, AUDIO_EGU_IDX, &audio_data.egu);

/// Update the I2S frequency estimator and controller, and return the starting
/// central time for the block if available. If the central time is not
/// available, return false.
static bool audio_sync_update(const struct audio_block_time *block_time,
                              uint32_t *block_start_time) {
    const struct audio_config *config = &audio_config;
    struct audio_data *data = &audio_data;
    qu32_32 ref_time = qu32_32_from_int(block_time->ref_time);

    // Convert local timer to central timestamp, if available. If no central
    // reference is available yet, continue anyway. This will sync the audio
    // clock with the local timer. When the central time becomes available, it
    // will cause an outlier reset and the controller will resync with the
    // central clock.
    sync_timer_local_to_central(&ref_time);

    enum freq_est_result result =
        freq_est_update(&data->freq_est, block_time->i2s_time, ref_time,
                        data->hfclkaudio_increment);

    struct freq_est_state state = freq_est_get_state(&data->freq_est);
    if (result == FREQ_EST_RESULT_INIT) {
        LOG_INF("phase target reset");
        // Round target phase to multiple of sample period. This will
        // synchronize the sampling times of all devices.
        data->target_theta =
            DIV_ROUND_CLOSEST(state.theta, data->sample_period) *
            data->sample_period;
    }

    // Calculate central node block timestamp assuming the controller is
    // maintaining the setpoint perfectly. If the controller is still
    // converging, this means the start of the recording may not be perfectly in
    // sync, but it will gradually synchronize over time.
    *block_start_time =
        qu32_32_whole(block_time->i2s_time - data->target_theta);

    data->hfclkaudio_increment =
        freq_ctlr_update(&config->freq_ctlr, data->target_theta, state);

    uint16_t freq = nrf_clock_hfclkaudio_config_get(NRF_CLOCK);

    // Clamp frequency in bounds
    int16_t max_inc = AUDIO_HFCLKAUDIO_FREQ_REG_MAX - freq;
    int16_t min_inc = AUDIO_HFCLKAUDIO_FREQ_REG_MIN - freq;
    if (data->hfclkaudio_increment > max_inc) {
        data->hfclkaudio_increment = max_inc;
    } else if (data->hfclkaudio_increment < min_inc) {
        data->hfclkaudio_increment = min_inc;
    }
    freq += data->hfclkaudio_increment;

    nrf_clock_hfclkaudio_config_set(NRF_CLOCK, freq);
    // printk("audio,%" PRIu64 ",%" PRIu64 ",%" PRIu16 ",%" PRIi16 ",%e\n",
    //        block_time->i2s_time - data->target_theta, ref_time, freq,
    //        data->hfclkaudio_increment, (double)(state.f / QU32_32_ONE));
    return true;
}

/// Compute the first order IIR coefficient (alpha) given a sample rate and time
/// constant.
static float iir_coefficient(float sample_rate_hz, float tau_sec) {
    if (tau_sec <= 0) {
        return 1.0f;
    } else {
        return 1.0f - expf(-1.0f / (sample_rate_hz * tau_sec));
    }
}

/// Initialize the peak hold algorithm
static void peak_hold_init(struct peak_hold *h,
                           /// Signal sample rate in Hz
                           float sample_rate_hz,
                           /// Time to hold a peak value in seconds
                           float hold_sec,
                           /// Release exponential decay time constant
                           float release_sec) {
    h->peak = 0.0f;
    h->hold_counter = 0;

    h->hold_samples = roundf(hold_sec * sample_rate_hz);
    h->release_coeff = iir_coefficient(sample_rate_hz, release_sec);
}

static float peak_hold_update(struct peak_hold *h, float value) {
    if (value >= h->peak) {
        h->peak = value;
        h->hold_counter = h->hold_samples;
    } else if (h->hold_counter > 0) {
        --h->hold_counter;
    } else {
        h->peak += h->release_coeff * (value - h->peak);
    }

    return h->peak;
}

/// Convert decibels to a fraction.
static inline float audio_decibels(float db) { return powf(10, db / 20); }

static void audio_float_init(
    struct audio_float_params *params,
    /// Audio sampling rate, used to compute calibration filter parameter
    float sample_rate_hz,
    /// Gain on the high gain channel relative to the low gain
    /// channel e.g. 15.848932f for +24 dB
    float gain_ratio_db,
    /// Raw (before scaling) amplitude of the high gain channel that starts the
    /// transition to the low gain channel, in decibels.
    float transition_low_db,
    /// Raw (before scaling) amplitude of the high gain channel that completes
    /// the transition to the low gain channel, in decibels.
    float transition_high_db,
    /// Minimum value of the low gain chain channel to allow using a sample for
    /// gain calibration, in decibels.
    float cal_low_db,
    /// Maximum raw (before scaling) value of the high gain channel to allow
    /// using the sample for gain calibration, in decibels.
    float cal_high_db,
    /// Calibration low pass filter time constant, in seconds.
    float cal_filter_tau) {
    float gain_ratio = audio_decibels(gain_ratio_db);

    // The transition thresholds are compared against the high gain channel
    // after scaling, so scale them down by the gain ratio.
    float transition_high = audio_decibels(transition_high_db);
    transition_high /= gain_ratio;

    *params = (struct audio_float_params){
        // Invert the gain applied to the high channel.
        .gain_ratio_inv = 1 / gain_ratio,

        .transition_low = audio_decibels(transition_low_db) / gain_ratio,

        .cal_low = audio_decibels(cal_low_db),
        .cal_high = audio_decibels(cal_high_db),
        .cal_filter_alpha = iir_coefficient(sample_rate_hz, cal_filter_tau),
        .cal_enabled = false,
        .cal_gain = 1.0f,
    };

    // Precomputed scaling for alpha calculation
    params->transition_inv_span =
        1.0f / (transition_high - params->transition_low);
}

#define AUDIO_INT32_TO_FLOAT_SCALE (1.0f / INT32_MAX)

static void audio_float_process(
    /// 32-bit signed integer array of samples from both the high and log gain
    /// channels. The two channels are interleaved with the high gian channel
    /// first.
    const int32_t samples[],
    /// 32-bit float output samples. May point to the same memory as the input
    /// samples.
    float samples_out[],
    /// Number of frames (pairs of samples from each channel)
    size_t frame_count,
    /// Conversion parameters
    struct audio_float_params *params,
    /// Optional, peak hold to prevent high frequency modulation of channel
    /// mixing factor (alpha)
    struct peak_hold *mix_peak_hold) {
    for (size_t i = 0; i < frame_count; i++) {
        // High gain ADC value converted to float without gain scaling
        float sample_high_raw =
            (float)samples[i * 2] * AUDIO_INT32_TO_FLOAT_SCALE;
        // Apply nominal gain scaling to high gain ADC. Calibration gain will be
        // applied below, after it is updated.
        float sample_high = sample_high_raw * params->gain_ratio_inv;
        float sample_low =
            (float)samples[i * 2 + 1] * AUDIO_INT32_TO_FLOAT_SCALE;

        if (sample_high_raw < params->cal_high &&
            sample_low > params->cal_low) {
            // New calibration gain, before filtering
            float cal_gain_new = sample_low / sample_high;
            // Apply low pass filter to calibration gain
            params->cal_gain +=
                params->cal_filter_alpha * (cal_gain_new - params->cal_gain);
        }

        // Apply updated calibration gain
        sample_high *= params->cal_gain;

        // Mixing factor between high and low gain channels. 1.0 = low gain
        // only, 0.0 = high gain only
        float alpha = (fabsf(sample_high) - params->transition_low) *
                      params->transition_inv_span;
        if (alpha > 1.0f) {
            alpha = 1.0f;
        } else if (alpha < 0.0f) {
            alpha = 0.0f;
        }

        if (mix_peak_hold) {
            alpha = peak_hold_update(mix_peak_hold, alpha);
        }

        samples_out[i] = alpha * sample_low + (1.0f - alpha) * sample_high;

        // if (i == frame_count - 1) {
        //     LOG_INF("alpha: %.3f, cal: %.4f", (double)alpha,
        //             (double)params->cal_gain);
        // }
    }
}

static void audio_thread_run(void *p1, void *p2, void *p3) {
    const struct audio_config *config = &audio_config;
    struct audio_data *data = &audio_data;
    int err;

    err = i2s_trigger(config->i2s, I2S_DIR_RX, I2S_TRIGGER_START);
    if (err) {
        LOG_ERR("failed to trigger I2S (err %d)", err);
        return;
    }

    while (true) {
        void *block_buf = NULL;
        uint32_t block_size;

        err = i2s_read(config->i2s, &block_buf, &block_size);
        if (err) {
            LOG_ERR("failed to read I2S (err %d)", err);

            err = i2s_trigger(config->i2s, I2S_DIR_RX, I2S_TRIGGER_PREPARE);
            if (err) {
                LOG_ERR("failed to clear I2S error (err %d)", err);
                break;
            }
            err = i2s_trigger(config->i2s, I2S_DIR_RX, I2S_TRIGGER_START);
            if (err) {
                LOG_ERR("failed to re-start I2S (err %d)", err);
                break;
            }
            continue;
        }

        const size_t bytes_per_sample = sizeof(uint32_t);
        uint32_t frame_count = block_size / (bytes_per_sample * 2);

        {
            K_MUTEX_AUTO_LOCK(config->float_mutex);
            audio_float_process((int32_t *)block_buf, (float *)block_buf,
                                frame_count, &data->float_params,
                                &data->float_mix_hold);
        }

        bool block_start_time_valid = false;
        uint32_t block_start_time;
        if (AUDIO_SYNC_ENABLED) {
            struct audio_block_time block_time;
            // RXPTRUPD should trigger at the beginning of each block, so we
            // should never have to wait for a timestamp to become available
            err = k_msgq_get(config->block_time_queue, &block_time, K_NO_WAIT);
            if (err) {
                // If this happens, EGU interrupt never ran
                LOG_ERR("did not receive block timestamp (err %d)", err);
                break;
            }
            block_start_time_valid =
                audio_sync_update(&block_time, &block_start_time);
        } else {
            block_start_time = qu32_32_whole(sync_timer_get_central_time());
            block_start_time_valid = true;
        }

        k_sem_give(config->started);

        // Don't pass buffer to recording module if we don't have a valid
        // timestamp for it
        if (block_start_time_valid) {
            const struct audio_block block = {
                .buf = block_buf,
                .len = bytes_per_sample * frame_count,
                .start_time = block_start_time,
                .duration = qu32_32_whole(data->block_duration),
                // TODO: don't hardcode
                .bytes_per_frame = bytes_per_sample * 1,
            };

            record_buffer(&block);
        }

        k_mem_slab_free(config->slab, block_buf);
    }
}

static void audio_egu_handler(uint8_t event_idx, void *p_context) {
    const struct audio_config *config = &audio_config;
    struct audio_data *data = &audio_data;
    const struct audio_block_time block_time = {
        .i2s_time = data->i2s_time,
        .ref_time = sync_timer_get_i2s_time(),
    };
    data->i2s_time += data->block_duration;
    int err = k_msgq_put(config->block_time_queue, &block_time, K_NO_WAIT);
    if (err < 0) {
        // I2S buffer should overrun before this happens
        LOG_ERR("failed to queue block timestamp (err %d)", err);
    }
}

/// Check whether the first `str_len` characters of `str` are equal to `match`,
/// including being the same length.
static bool string_partial_match(const char *str, size_t str_len,
                                 const char *match) {
    return strlen(match) == str_len && strncmp(str, match, str_len) == 0;
}

static const char *audio_channel_to_string(audio_channel_t channel) {
    switch (channel) {
        case AUDIO_CHANNEL_FRONT_LEFT:
            return "left";
        case AUDIO_CHANNEL_FRONT_RIGHT:
            return "right";
        default:
            return NULL;
    }
}

/// Convert the prefix of the specified string to a channel enum value. Pass the
/// string and the length of the prefix to match. Return 0 on success, or -1 if
/// the string does not match a channel name.
int audio_channel_from_string_prefix(const char *str, size_t str_len,
                                     audio_channel_t *channel) {
    if (string_partial_match(str, str_len, "left")) {
        *channel = AUDIO_CHANNEL_FRONT_LEFT;
    } else if (string_partial_match(str, str_len, "right")) {
        *channel = AUDIO_CHANNEL_FRONT_RIGHT;
    } else {
        return -1;
    }
    return 0;
}

/// Wrapper around settings_save_one() to save a setting for the specified ADC
/// channel.
static int audio_settings_channel_save_one(audio_channel_t channel,
                                           const char *setting, void *val,
                                           size_t len) {
    int ret;

    const char *channel_str = audio_channel_to_string(channel);
    if (!channel_str) return -EINVAL;

    char key[32];
    ret = snprintf(key, sizeof(key), "audio/ch/%s/%s", channel_str, setting);
    if (ret < 0) return ret;
    if (ret >= sizeof(key)) return -EINVAL;

    return settings_save_one(key, val, len);
}

/// Wrapper around settings_save_one() to save a setting in the audio namespace.
static int audio_settings_float_save_one(const char *setting, void *val,
                                         size_t len) {
    char key[32];
    int ret = snprintf(key, sizeof(key), "audio/float/%s", setting);
    if (ret < 0) return ret;
    if (ret >= sizeof(key)) return -EINVAL;

    return settings_save_one(key, val, len);
}

static int audio_settings_apply_gain_locked(int32_t gain_0_5_db) {
    const struct audio_config *config = &audio_config;
    struct audio_data *data = &audio_data;

    // Set gain of high gain channel only. Other channel is fixed at 0 dB
    // gain.
    int ret = input_codec_set_property(config->codec,
                                       INPUT_CODEC_PROPERTY_ANALOG_GAIN,
                                       AUDIO_CHANNEL_HIGH_GAIN,
                                       (union input_codec_property_value){
                                           .gain = gain_0_5_db,
                                       });
    if (ret) return ret;

    float gain_db = (float)gain_0_5_db * 0.5f;

    K_MUTEX_AUTO_LOCK(config->float_mutex);
    audio_float_init(&data->float_params, AUDIO_SAMPLE_RATE_HZ, gain_db,
                     AUDIO_FLOAT_TRANSITION_LOW_DB,
                     AUDIO_FLOAT_TRANSITION_HIGH_DB, AUDIO_FLOAT_CAL_LOW_DB,
                     AUDIO_FLOAT_CAL_HIGH_DB, AUDIO_FLOAT_CAL_FILTER_TAU);

    return 0;
}

static void audio_settings_apply_float_calibration_gain_locked(float cal_gain) {
    const struct audio_config *config = &audio_config;
    struct audio_data *data = &audio_data;

    K_MUTEX_AUTO_LOCK(config->float_mutex);
    data->float_params.cal_gain = cal_gain;
}

/// Callback for settings_load_subtree_direct() to apply audio settings. Called
/// with mutex locked.
static int audio_settings_load_cb(const char *key, size_t len,
                                  settings_read_cb read_cb, void *cb_arg,
                                  void *param) {
    const struct audio_config *config = &audio_config;
    int ret;
    const char *next;

    if (settings_name_steq(key, "ch", &next)) {
        // FIXME: support stereo integer recording in addition to float
        return 0;

        if (!next) return 0;

        const char *channel_str = next;
        int channel_len = settings_name_next(next, &next);
        audio_channel_t channel;
        ret = audio_channel_from_string_prefix(channel_str, channel_len,
                                               &channel);
        if (ret) {
            LOG_WRN("setting for unknown channel: %s", next);
            return 0;
        }

        if (strcmp(next, "a_gain") == 0) {
            int32_t gain;
            ret = read_cb(cb_arg, &gain, sizeof(gain));
            if (ret != sizeof(gain)) {
                LOG_WRN("failed to read setting: %s (read %d)", key, ret);
                return 0;
            }

            ret = input_codec_set_property(
                config->codec, INPUT_CODEC_PROPERTY_ANALOG_GAIN, channel,
                (union input_codec_property_value){
                    .gain = gain,
                });
            if (ret) {
                LOG_WRN("failed to apply analog gain (err %d)", ret);
                return 0;
            }
        } else if (strcmp(next, "d_gain") == 0) {
            int32_t gain;
            ret = read_cb(cb_arg, &gain, sizeof(gain));
            if (ret != sizeof(gain)) {
                LOG_WRN("failed to read setting: %s (read %d)", key, ret);
                return 0;
            }

            ret = input_codec_set_property(
                config->codec, INPUT_CODEC_PROPERTY_DIGITAL_GAIN, channel,
                (union input_codec_property_value){
                    .gain = gain,
                });
            if (ret) {
                LOG_WRN("failed to apply digital gain (err %d)", ret);
                return 0;
            }
        } else if (strcmp(next, "imp") == 0) {
            uint32_t impedance_ohms;
            ret = read_cb(cb_arg, &impedance_ohms, sizeof(impedance_ohms));
            if (ret != sizeof(impedance_ohms)) {
                LOG_WRN("failed to read setting: %s (read %d)", key, ret);
                return 0;
            }

            ret = input_codec_set_property(
                config->codec, INPUT_CODEC_PROPERTY_IMPEDANCE, channel,
                (union input_codec_property_value){
                    .impedance = impedance_ohms,
                });
            if (ret) {
                LOG_WRN("failed to apply impedance (err %d)", ret);
                return 0;
            }
        } else {
            LOG_WRN("unknown channel setting: %s", key);
            return 0;
        }
    } else if (settings_name_steq(key, "float", &next)) {
        if (strcmp(next, "gain") == 0) {
            int32_t gain;
            ret = read_cb(cb_arg, &gain, sizeof(gain));
            if (ret != sizeof(gain)) {
                LOG_WRN("failed to read setting: %s (read %d)", key, ret);
                return 0;
            }

            ret = audio_settings_apply_gain_locked(gain);
            if (ret) {
                LOG_WRN("failed to apply gain offset (err %d)", ret);
                return 0;
            }
        } else if (strcmp(next, "cal") == 0) {
            float cal_gain;
            ret = read_cb(cb_arg, &cal_gain, sizeof(cal_gain));
            if (ret != sizeof(cal_gain)) {
                LOG_WRN("failed to read setting: %s (read %d)", key, ret);
                return 0;
            }

            audio_settings_apply_float_calibration_gain_locked(cal_gain);
        } else if (strcmp(next, "imp") == 0) {
            uint32_t impedance_ohms;
            ret = read_cb(cb_arg, &impedance_ohms, sizeof(impedance_ohms));
            if (ret != sizeof(impedance_ohms)) {
                LOG_WRN("failed to read setting: %s (read %d)", key, ret);
                return 0;
            }

            // Two channels are connected in parallel, so the combined input
            // impedance is half the configured value.
            impedance_ohms *= 2;

            ret = input_codec_set_property(config->codec,
                                           INPUT_CODEC_PROPERTY_IMPEDANCE,
                                           AUDIO_CHANNEL_HIGH_GAIN,
                                           (union input_codec_property_value){
                                               .impedance = impedance_ohms,
                                           });
            if (ret) {
                LOG_WRN("failed to apply high gain impedance (err %d)", ret);
                return 0;
            }

            ret = input_codec_set_property(config->codec,
                                           INPUT_CODEC_PROPERTY_IMPEDANCE,
                                           AUDIO_CHANNEL_LOW_GAIN,
                                           (union input_codec_property_value){
                                               .impedance = impedance_ohms,
                                           });
            if (ret) {
                LOG_WRN("failed to apply low gain impedance (err %d)", ret);
                return 0;
            }
        } else {
            LOG_WRN("unknown float setting: %s", key);
            return 0;
        }
    } else {
        LOG_WRN("unknown audio setting: %s", key);
        return 0;
    }

    return 0;
}

int audio_init() {
    int ret;
    const struct audio_config *config = &audio_config;
    struct audio_data *data = &audio_data;

    K_MUTEX_AUTO_LOCK(config->mutex);
    if (data->init) return -EALREADY;

    if (!device_is_ready(config->codec)) {
        LOG_ERR("%s is not ready\n", config->codec->name);
        return -ENODEV;
    }

    if (!device_is_ready(config->i2s)) {
        LOG_ERR("%s is not ready\n", config->i2s->name);
        return -ENODEV;
    }

    struct audio_codec_cfg cfg = {
#if AUDIO_SYNC_ENABLED
        .mclk_freq = AUDIO_HFCLKAUDIO_FREQ_NOMINAL,
#else
        .mclk_freq = 0,
#endif
        .dai_type = AUDIO_DAI_TYPE_I2S,
        .dai_cfg.i2s =
            {
                .word_size = 32,
                .channels = 2,
                .format = I2S_FMT_DATA_FORMAT_LEFT_JUSTIFIED,
                .options =
                    I2S_OPT_BIT_CLK_CONTROLLER | I2S_OPT_FRAME_CLK_CONTROLLER,
                .frame_clk_freq = AUDIO_SAMPLE_RATE_HZ,
                .mem_slab = config->slab,
                .block_size = config->slab->info.block_size,
                .timeout = 1000,
            },
    };

    data->sample_period = qu32_32_from_int(ZEUS_TIME_NOMINAL_FREQ) /
                          cfg.dai_cfg.i2s.frame_clk_freq;

    uint32_t frames_per_block = AUDIO_BLOCK_SIZE / cfg.dai_cfg.i2s.channels /
                                (cfg.dai_cfg.i2s.word_size / 8);
    __ASSERT(frames_per_block * cfg.dai_cfg.i2s.channels *
                     cfg.dai_cfg.i2s.word_size ==
                 AUDIO_BLOCK_SIZE * 8,
             "Block size not a multiple of frame size");
    // TODO: allow sample-rates that aren't a multiple of frame/block.
    // Naive implementation overflows 64-bit integer with intermediate
    // result.
    data->block_duration =
        qu32_32_from_int((uint64_t)ZEUS_TIME_NOMINAL_FREQ * frames_per_block /
                         cfg.dai_cfg.i2s.frame_clk_freq);
    __ASSERT(data->block_duration * cfg.dai_cfg.i2s.frame_clk_freq ==
                 qu32_32_from_int(ZEUS_TIME_NOMINAL_FREQ * frames_per_block),
             "Block duration not a whole number of timer ticks");

    freq_est_init(&data->freq_est, &config->freq_est_cfg);

    IRQ_CONNECT(NRFX_IRQ_NUMBER_GET(NRF_EGU_INST_GET(AUDIO_EGU_IDX)),
                AUDIO_EGU_IRQ_PRIO, nrfx_isr,
                NRFX_CONCAT_3(nrfx_egu_, AUDIO_EGU_IDX, _irq_handler), 0);

    ret = nrfx_egu_init(&audio_data.egu, AUDIO_EGU_IRQ_PRIO, audio_egu_handler,
                        NULL);
    if (ret) {
        LOG_ERR("failed to configure EGU for I2S (err %d)", ret);
        return ret;
    }

    if (AUDIO_SYNC_ENABLED) {
        uint32_t domain_id = nrfx_gppi_domain_id_get((uint32_t)NRF_I2S0);
        uint8_t i2s_dppi = sync_timer_get_i2s_gppi();
        nrf_i2s_publish_set(NRF_I2S0, NRF_I2S_EVENT_RXPTRUPD, i2s_dppi);
        nrf_egu_subscribe_set(audio_data.egu.p_reg, NRF_EGU_TASK_TRIGGER0,
                              i2s_dppi);
        nrfx_egu_int_enable(&audio_data.egu, NRF_EGU_INT_TRIGGERED0);
        nrfx_gppi_channels_enable(domain_id, BIT(i2s_dppi));
    }

    peak_hold_init(&data->float_mix_hold, cfg.dai_cfg.i2s.frame_clk_freq, 10e-3,
                   5e-3);

    // Apply default gain
    audio_settings_apply_gain_locked(AUDIO_FLOAT_DEFAULT_GAIN_OFFSET_0_5_DB);

    ret = settings_load_subtree_direct("audio", audio_settings_load_cb, NULL);
    if (ret) {
        LOG_WRN("failed to load settings (err %d)", ret);
    }

    ret = i2s_configure(config->i2s, I2S_DIR_RX, &cfg.dai_cfg.i2s);
    if (ret) {
        LOG_ERR("failed to configure I2S (err %d)", ret);
        return ret;
    }

    ret = input_codec_configure(config->codec, &cfg);
    if (ret) {
        LOG_ERR("failed to configure codec (err %d)", ret);
        return ret;
    }

    k_thread_create(&data->thread, audio_thread_stack,
                    K_THREAD_STACK_SIZEOF(audio_thread_stack), audio_thread_run,
                    NULL, NULL, NULL, K_PRIO_COOP(12), 0, K_NO_WAIT);
    k_thread_name_set(&data->thread, "audio");

    ret = k_sem_take(config->started, K_MSEC(2000));
    if (ret) {
        LOG_ERR("audio did not start");
        return ret;
    }
    LOG_INF("audio started");

    data->init = true;
    return 0;
}

static int audio_update_adc_power_locked(void) {
    const struct audio_config *config = &audio_config;
    struct audio_data *data = &audio_data;

    if (data->running || data->float_params.cal_enabled) {
        return input_codec_start_input(config->codec);
    } else {
        return input_codec_stop_input(config->codec);
    }
}

int audio_start(void) {
    const struct audio_config *config = &audio_config;
    struct audio_data *data = &audio_data;

    K_MUTEX_AUTO_LOCK(config->mutex);
    data->running = true;
    return audio_update_adc_power_locked();
}

int audio_stop(void) {
    const struct audio_config *config = &audio_config;
    struct audio_data *data = &audio_data;

    K_MUTEX_AUTO_LOCK(config->mutex);
    data->running = false;
    return audio_update_adc_power_locked();
}

int audio_float_calibration_start(void) {
    const struct audio_config *config = &audio_config;
    struct audio_data *data = &audio_data;

    K_MUTEX_AUTO_LOCK(config->mutex);
    data->float_params.cal_enabled = true;
    return audio_update_adc_power_locked();
}

int audio_float_calibration_save(void) {
    const struct audio_config *config = &audio_config;
    struct audio_data *data = &audio_data;

    K_MUTEX_AUTO_LOCK(config->mutex);

    float cal_gain;
    {
        K_MUTEX_AUTO_LOCK(config->float_mutex);
        data->float_params.cal_enabled = false;
        cal_gain = data->float_params.cal_gain;
    }

    int ret = audio_settings_float_save_one("cal", &cal_gain, sizeof(cal_gain));
    if (ret) return ret;

    return audio_update_adc_power_locked();
}

int audio_channel_from_string(const char *str, audio_channel_t *channel) {
    return audio_channel_from_string_prefix(str, strlen(str), channel);
}

int audio_get_analog_gain(audio_channel_t channel, int32_t *gain) {
    const struct audio_config *config = &audio_config;
    struct audio_data *data = &audio_data;
    union input_codec_property_value prop;
    int ret;

    K_MUTEX_AUTO_LOCK(config->mutex);
    if (!data->init) return -EINVAL;

    ret = input_codec_get_property(
        config->codec, INPUT_CODEC_PROPERTY_ANALOG_GAIN, channel, &prop);
    if (ret) return ret;

    *gain = prop.gain;
    return 0;
}

int audio_set_analog_gain(audio_channel_t channel, int32_t gain) {
    const struct audio_config *config = &audio_config;
    struct audio_data *data = &audio_data;
    int ret;

    K_MUTEX_AUTO_LOCK(config->mutex);
    if (!data->init) return -EINVAL;

    ret = input_codec_set_property(config->codec,
                                   INPUT_CODEC_PROPERTY_ANALOG_GAIN, channel,
                                   (union input_codec_property_value){
                                       .gain = gain,
                                   });
    if (ret) return ret;

    ret = input_codec_apply_properties(config->codec);
    if (ret) return ret;

    return audio_settings_channel_save_one(channel, "a_gain", &gain,
                                           sizeof(gain));
}

int audio_get_channel_digital_gain(audio_channel_t channel, int32_t *gain) {
    const struct audio_config *config = &audio_config;
    struct audio_data *data = &audio_data;
    union input_codec_property_value prop;
    int ret;

    K_MUTEX_AUTO_LOCK(config->mutex);
    if (!data->init) return -EINVAL;

    ret = input_codec_get_property(
        config->codec, INPUT_CODEC_PROPERTY_DIGITAL_GAIN, channel, &prop);
    if (ret) return ret;

    *gain = prop.gain;
    return 0;
}

int audio_set_channel_digital_gain(audio_channel_t channel, int32_t gain) {
    const struct audio_config *config = &audio_config;
    struct audio_data *data = &audio_data;
    int ret;

    K_MUTEX_AUTO_LOCK(config->mutex);
    if (!data->init) return -EINVAL;

    ret = input_codec_set_property(config->codec,
                                   INPUT_CODEC_PROPERTY_DIGITAL_GAIN, channel,
                                   (union input_codec_property_value){
                                       .gain = gain,
                                   });
    if (ret) return ret;

    ret = input_codec_apply_properties(config->codec);
    if (ret) return ret;

    return audio_settings_channel_save_one(channel, "d_gain", &gain,
                                           sizeof(gain));
}

int audio_get_channel_impedance(audio_channel_t channel,
                                uint32_t *impedance_ohms) {
    const struct audio_config *config = &audio_config;
    struct audio_data *data = &audio_data;
    union input_codec_property_value prop;
    int ret;

    K_MUTEX_AUTO_LOCK(config->mutex);
    if (!data->init) return -EINVAL;

    ret = input_codec_get_property(
        config->codec, INPUT_CODEC_PROPERTY_IMPEDANCE, channel, &prop);
    if (ret) return ret;

    *impedance_ohms = prop.impedance;
    return 0;
}

int audio_set_channel_impedance(audio_channel_t channel,
                                uint32_t impedance_ohms) {
    const struct audio_config *config = &audio_config;
    struct audio_data *data = &audio_data;
    int ret;

    K_MUTEX_AUTO_LOCK(config->mutex);
    if (!data->init) return -EINVAL;

    ret = input_codec_set_property(config->codec,
                                   INPUT_CODEC_PROPERTY_IMPEDANCE, channel,
                                   (union input_codec_property_value){
                                       .impedance = impedance_ohms,
                                   });
    if (ret) return ret;

    ret = input_codec_apply_properties(config->codec);
    if (ret) return ret;

    return audio_settings_channel_save_one(channel, "imp", &impedance_ohms,
                                           sizeof(impedance_ohms));
}

int audio_get_float_gain_offset(int32_t *gain) {
    const struct audio_config *config = &audio_config;
    struct audio_data *data = &audio_data;
    union input_codec_property_value prop;
    int ret;

    K_MUTEX_AUTO_LOCK(config->mutex);
    if (!data->init) return -EINVAL;

    ret = input_codec_get_property(config->codec,
                                   INPUT_CODEC_PROPERTY_ANALOG_GAIN,
                                   AUDIO_CHANNEL_HIGH_GAIN, &prop);
    if (ret) return ret;

    *gain = prop.gain;
    return 0;
}

int audio_set_float_gain_offset(int32_t gain_0_5_db) {
    const struct audio_config *config = &audio_config;
    struct audio_data *data = &audio_data;
    int ret;

    K_MUTEX_AUTO_LOCK(config->mutex);
    if (!data->init) return -EINVAL;

    ret = audio_settings_apply_gain_locked(gain_0_5_db);
    if (ret) return ret;

    ret = input_codec_apply_properties(config->codec);
    if (ret) return ret;

    return audio_settings_float_save_one("gain", &gain_0_5_db,
                                         sizeof(gain_0_5_db));
}

int audio_get_float_calibration_gain(float *cal_gain) {
    const struct audio_config *config = &audio_config;
    struct audio_data *data = &audio_data;

    if (!data->init) return -EINVAL;

    K_MUTEX_AUTO_LOCK(config->float_mutex);
    *cal_gain = data->float_params.cal_gain;
    return 0;
}

int audio_get_float_impedance(uint32_t *impedance_ohms) {
    const struct audio_config *config = &audio_config;
    struct audio_data *data = &audio_data;
    union input_codec_property_value prop;
    int ret;

    K_MUTEX_AUTO_LOCK(config->mutex);
    if (!data->init) return -EINVAL;

    ret =
        input_codec_get_property(config->codec, INPUT_CODEC_PROPERTY_IMPEDANCE,
                                 AUDIO_CHANNEL_HIGH_GAIN, &prop);
    if (ret) return ret;

    // Two channels are connected in parallel, so the combined input
    // impedance is half the codec's configured value.
    *impedance_ohms = prop.impedance / 2;
    return 0;
}

int audio_set_float_impedance(uint32_t impedance_ohms) {
    const struct audio_config *config = &audio_config;
    struct audio_data *data = &audio_data;
    int ret;

    K_MUTEX_AUTO_LOCK(config->mutex);
    if (!data->init) return -EINVAL;

    ret = input_codec_set_property(
        config->codec, INPUT_CODEC_PROPERTY_IMPEDANCE, AUDIO_CHANNEL_HIGH_GAIN,
        (union input_codec_property_value){
            // Two channels are connected in parallel, so the combined input
            // impedance is half the codec's configured value.
            .impedance = impedance_ohms * 2,
        });
    if (ret) return ret;

    ret = input_codec_set_property(
        config->codec, INPUT_CODEC_PROPERTY_IMPEDANCE, AUDIO_CHANNEL_LOW_GAIN,
        (union input_codec_property_value){
            .impedance = impedance_ohms * 2,
        });
    if (ret) return ret;

    ret = input_codec_apply_properties(config->codec);
    if (ret) return ret;

    return audio_settings_float_save_one("imp", &impedance_ohms,
                                         sizeof(impedance_ohms));
}
