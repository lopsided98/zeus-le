#include <math.h>
#include <stdlib.h>
#include <zephyr/shell/shell.h>

#include "audio.h"
#include "mgr.h"
#include "record.h"

static int parse_uint32(const char *str, uint32_t *u) {
    BUILD_ASSERT(sizeof(unsigned long) == sizeof(uint32_t),
                 "unsigned long is not 32-bits");
    char *endptr;
    errno = 0;
    *u = strtoul(str, &endptr, 10);
    if (str == endptr) {
        // Did not convert anything
        return -EINVAL;
    } else if (errno != 0) {
        return -errno;
    }
    if (*endptr) {
        // More characters after the end of the number
        return -EINVAL;
    }
    return 0;
}

static int parse_float(const char *str, float *f) {
    char *endptr;
    errno = 0;
    *f = strtof(str, &endptr);
    if (str == endptr) {
        // Did not convert anything
        return -EINVAL;
    } else if (errno != 0) {
        return -errno;
    }
    if (*endptr) {
        // More characters after the end of the number
        return -EINVAL;
    }
    return 0;
}

static int cmd_pair(const struct shell *sh, size_t argc, char **argv) {
    shell_print(sh, "start pairing command");
    return mgr_pair_start();
}

SHELL_SUBCMD_ADD((zeus), pair, NULL, "Pair with a central node", cmd_pair, 1,
                 0);

static int cmd_prefix(const struct shell *sh, size_t argc, char **argv) {
    int ret = record_set_file_name_prefix(argv[1]);
    if (ret) {
        shell_error(sh, "failed to set prefix (err %d)", ret);
        return ret;
    }
    return 0;
}

SHELL_SUBCMD_ADD((zeus), prefix, NULL, "Set file name prefix", cmd_prefix, 2,
                 0);

static int cmd_analog_gain(const struct shell *sh, size_t argc, char **argv) {
    int ret;

    const char *gain_str = argv[1];
    float gain;
    ret = parse_float(gain_str, &gain);
    if (ret) {
        shell_error(sh, "invalid gain: %s", gain_str);
        return ret;
    }

    ret = audio_set_float_gain_offset((int32_t)roundf(gain * 2));
    if (ret) {
        shell_error(sh, "failed to set gain (err %d)", ret);
        return ret;
    }

    return 0;
}

SHELL_SUBCMD_ADD((zeus), analog_gain, NULL, "Adjust analog gain offset",
                 cmd_analog_gain, 2, 0);

static int cmd_impedance(const struct shell *sh, size_t argc, char **argv) {
    int ret;

    const char *impedance_str = argv[1];
    uint32_t impedance_ohms;
    ret = parse_uint32(impedance_str, &impedance_ohms);
    if (ret) {
        shell_error(sh, "invalid impedance: %s", impedance_str);
        return ret;
    }

    // Duplicated logic, but worth it to get better errors
    switch (impedance_ohms) {
        case 1250:
        case 5000:
        case 10000:
            break;
        default:
            shell_error(
                sh,
                "unsupported impedance; supported values: 1250, 5000, 10000");
            return -EINVAL;
    }

    ret = audio_set_float_impedance(impedance_ohms);
    if (ret) {
        shell_error(sh, "failed to set impedance (err %d)", ret);
        return ret;
    }

    return 0;
}

SHELL_SUBCMD_ADD((zeus), impedance, NULL, "Adjust channel input impedance",
                 cmd_impedance, 2, 0);

static int cmd_calibrate(const struct shell *sh, size_t argc, char **argv) {
    int ret = audio_float_calibration_start();
    if (ret) {
        shell_error(sh, "failed to start calibration (err %d)", ret);
        return ret;
    }

    return 0;
}

SHELL_SUBCMD_ADD((zeus), calibrate, NULL,
                 "Start floating point gain calibration", cmd_calibrate, 1, 0);

static int cmd_save_calibration(const struct shell *sh, size_t argc,
                                char **argv) {
    int ret = audio_float_calibration_save();
    if (ret) {
        shell_error(sh, "failed to save calibration (err %d)", ret);
        return ret;
    }

    return 0;
}

SHELL_SUBCMD_ADD((zeus), save_calibration, NULL,
                 "Stop calibration and save current value",
                 cmd_save_calibration, 1, 0);

static int cmd_status(const struct shell *sh, size_t argc, char **argv) {
    int ret;

    char prefix[RECORD_FILE_NAME_PREFIX_LEN];
    ret = record_get_file_name_prefix(prefix, sizeof(prefix));
    if (ret != 0) {
        strcpy(prefix, "<error>");
    }
    shell_print(sh, "File Prefix: %s", prefix);

    int32_t gain;
    ret = audio_get_float_gain_offset(&gain);
    if (ret) return ret;
    shell_print(sh, "Gain offset:      %6.1f dB", (double)(gain / 2.0f));

    float cal_gain;
    ret = audio_get_float_calibration_gain(&cal_gain);
    if (ret) return ret;
    shell_print(sh, "Gain calibration: %6.4f (%.3f dB)", (double)cal_gain,
                (double)(20.0f * log10f(cal_gain)));

    uint32_t impedance;
    ret = audio_get_float_impedance(&impedance);
    if (ret) return ret;
    shell_print(sh, "Impedance:        %6.3g kΩ",
                (double)(impedance / 1000.0f));

    return 0;
}

SHELL_SUBCMD_ADD((zeus), status, NULL, "Get ADC/recording status", cmd_status,
                 1, 0);
