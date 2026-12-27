// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <stddef.h>
#include <stdint.h>
#include <zephyr/audio/codec.h>

#ifdef __cplusplus
extern "C" {
#endif

struct audio_block {
    uint8_t *buf;
    size_t len;
    uint32_t start_time;
    uint32_t duration;
    uint8_t bytes_per_frame;
};

int audio_init(void);

/// Power on the ADC. The I2S peripheral is always running to allow
/// synchronization. Return -EALREADY if ADC is already running.
int audio_start(void);

/// Shutdown the ADC to save power. The I2S peripheral is remains running to
/// allow synchronization. Return -EALREADY if ADC is already powered off.
int audio_stop(void);

/// Start floating point channel gain calibration. Automatically starts the ADC.
/// The input should be a sine wave in the calibration amplitude region.
int audio_float_calibration_start(void);

/// Stop floating point channel gain calibration and save the current
/// calibration value. Automatically shuts down the ADC if not in use.
int audio_float_calibration_save(void);

/// Get the analog gain offset for the high gain channel, in units of 0.5dB.
int audio_get_float_gain_offset(int32_t *gain);

/// Set and save the analog gain offset for the high gain channel, in units of
/// 0.5dB. The configured gain persists across reboots.
int audio_set_float_gain_offset(int32_t gain);

int audio_get_float_calibration_gain(float *cal_gain);

/// Get the input impedance, in units of ohms.
int audio_get_float_impedance(uint32_t *impedance_ohms);

/// Set and save the input impedance, in units of ohms. The configured impedance
/// persists across reboots.
int audio_set_float_impedance(uint32_t impedance_ohms);

#ifdef __cplusplus
}
#endif