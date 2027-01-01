#include "source_hantek.h"
#include "app_storage.h"

#include <errno.h>
#include <math.h>
#include <string.h>
#include <sys/stat.h>
#include <glib.h>
#include <glib/gstdio.h>

#include "hantek.h"
#include "hantek_error.h"

#define HANTEK_TIMEOUT_MARGIN_MS 2000u
#define HANTEK_CALIBRATION_TIMEOUT_MS 2000u
#define HANTEK_CENTER_POSITION 128u


static const double vdiv_values[] = {

    0.002, 0.005, 0.010,
    0.020, 0.050, 0.100,
    0.200, 0.500, 1.0,
    2.0, 5.0, 10.0
};


static const double timebase_values[] = {

    2e-9,   5e-9,   10e-9,
    20e-9,  50e-9,  100e-9,
    200e-9, 500e-9,

    1e-6,   2e-6,   5e-6,
    10e-6,  20e-6,  50e-6,
    100e-6, 200e-6, 500e-6,

    1e-3,   2e-3,   5e-3,
    10e-3,  20e-3,  50e-3,
    100e-3, 200e-3, 500e-3,

    1.0, 2.0, 5.0,
    10.0, 20.0, 50.0,
    100.0, 200.0, 500.0,
    1000.0
};


_Static_assert(
    G_N_ELEMENTS(vdiv_values) ==
        HANTEK_VDIV_COUNT,
    "Incorrect vdiv table");


_Static_assert(
    G_N_ELEMENTS(timebase_values) ==
        HANTEK_TIMEBASE_COUNT,
    "Incorrect timebase table");

/* These are the same ranges used by hardware conversion below. */
static const acquisition_capabilities_t hantek_capabilities = {
    .channel_count = HANTEK_MAX_CHANNELS,
    .volts_per_div = {vdiv_values, G_N_ELEMENTS(vdiv_values)},
    .seconds_per_div = {timebase_values, G_N_ELEMENTS(timebase_values)},
    .coupling_mask = ACQUISITION_CAP_COUPLING_DC | ACQUISITION_CAP_COUPLING_AC,
    .trigger_slope_mask = ACQUISITION_CAP_SLOPE_RISING |
                          ACQUISITION_CAP_SLOPE_FALLING,
    .trigger_sweep_mask = ACQUISITION_CAP_SWEEP_AUTO |
                          ACQUISITION_CAP_SWEEP_NORMAL,
    .bandwidth_limit = true,
    .trigger_source_selectable = true,
    .trigger_level_adjustable = true,
    .adc_bits = 8
};

static unsigned find_nearest(
    const double *values,
    unsigned count,
    double value)
{
    unsigned best = 0;

    double best_error =
        fabs(log(value / values[0]));

    for (unsigned i = 1; i < count; i++) {

        double error =
            fabs(log(value / values[i]));

        if (error < best_error) {

            best = i;
            best_error = error;
        }
    }

    return best;
}


static hantek_vdiv_t convert_vdiv(
    double volts_per_div)
{
    return (hantek_vdiv_t)find_nearest(
        vdiv_values,
        G_N_ELEMENTS(vdiv_values),
        volts_per_div);
}


static uint8_t convert_timebase(
    double seconds_per_div)
{
    return (uint8_t)find_nearest(
        timebase_values,
        G_N_ELEMENTS(timebase_values),
        seconds_per_div);
}

static int translate_error(int error)
{
    if (error == HANTEK_OK)
        return ACQUISITION_OK;

    g_warning(
        "Hantek error %d: %s",
        error,
        hantek_strerror(error));

    switch (error) {

    case HANTEK_ERR_NOT_FOUND:
    case -4: /* LIBUSB_ERROR_NO_DEVICE */

        return ACQUISITION_ERR_DISCONNECTED;

    case HANTEK_ERR_INVALID_PARAMETER:

        return ACQUISITION_ERR_INVALID_PARAMETER;

    case HANTEK_ERR_INVALID_STATE:

        return ACQUISITION_ERR_INVALID_STATE;

    default:

        return ACQUISITION_ERR_IO;
    }
}

/*
 * The serial is also a directory name. Restrict it to the same
 * alphanumeric form accepted by libhantek's calibration CSV.
 */
static gchar *runtime_zero_path(
    const hantek_device_info_t *info, bool legacy)
{
    if (!info->serial[0] ||
        !memchr(info->serial, '\0', sizeof(info->serial)))
        return NULL;

    for (const char *p = info->serial; *p; p++) {

        if (!g_ascii_isalnum(*p))
            return NULL;
    }

    if (legacy)
        return g_build_filename(g_get_user_data_dir(),
            SCOPE_LEGACY_DIRECTORY, "calibration",
            info->serial, "runtime_zero.csv", NULL);

    return g_build_filename(g_get_user_data_dir(),
        SCOPE_APP_DIRECTORY, "calibration", "hantek",
        info->serial, "runtime_zero.csv", NULL);
}


/*
 * A brand-new libhantek context has no runtime corrections.
 * Load the saved table after open and before the first configuration
 * (which computes the trigger level from the active scaling).
 *
 * Loading is optional. The library checks the serial and scaling
 * fingerprint and leaves its correction table unchanged on failure.
 */
static void load_runtime_zero(
    source_hantek_t *source,
    const hantek_device_info_t *info)
{
    gchar *path = runtime_zero_path(info, false);

    if (!path) {

        g_warning("Cannot load runtime zero calibration: invalid device serial");
        return;
    }

    gchar *legacy = runtime_zero_path(info, true);
    GError *error = NULL;
    if (!app_storage_migrate_file(legacy, path, &error)) {
        g_warning("Cannot migrate runtime zero calibration: %s",
            error ? error->message : "unknown error");
        g_clear_error(&error);
        g_free(legacy);
        goto done;
    }
    g_free(legacy);

    GStatBuf st;

    if (g_stat(path, &st) != 0) {

        int saved_errno = errno;

        if (saved_errno == ENOENT) {

            g_message("Runtime zero calibration not found: %s", path);

        } else {

            g_warning(
                "Cannot access runtime zero calibration: %s: %s",
                path, g_strerror(saved_errno));
        }

        goto done;
    }

    if (!S_ISREG(st.st_mode)) {

        g_warning("Runtime zero calibration is not a regular file: %s", path);
        goto done;
    }

    int rc = hantek_zero_load(source->device, path);

    if (rc != HANTEK_OK) {

        g_warning(
            "Runtime zero calibration not loaded: %s: %d (%s). "
            "Using reference scaling.",
            path, rc, hantek_strerror(rc));

        goto done;
    }

    g_message("Runtime zero calibration loaded: %s", path);

    int64_t timestamp;

    rc = hantek_zero_get_timestamp(source->device, &timestamp);

    if (rc == HANTEK_OK) {

        g_message(
            "Runtime zero calibration timestamp: %" G_GINT64_FORMAT,
            (gint64)timestamp);
    }

done:

    g_free(path);
}


static int source_open(void *context)
{
    source_hantek_t *source = context;

    if (!source)
        return ACQUISITION_ERR_INVALID_PARAMETER;

    if (source->device)
        return ACQUISITION_ERR_INVALID_STATE;

    int result =
        hantek_create(&source->device);

    if (result != HANTEK_OK) {

        source->device = NULL;

        return translate_error(result);
    }

    result = hantek_open(source->device);

    if (result != HANTEK_OK) {

        hantek_destroy(source->device);

        source->device = NULL;

        return translate_error(result);
    }

    source->configured = false;
    source->channels_enabled = false;

    hantek_device_info_t info;

    if (hantek_get_info(
            source->device,
            &info) == HANTEK_OK) {

        g_message(
            "Hantek connected: %s, serial %s",
            info.name,
            info.serial);

        load_runtime_zero(source, &info);

    } else {

        g_warning(
            "Cannot read Hantek device information; "
            "using reference scaling");
    }

    return ACQUISITION_OK;
}

static void source_close(void *context)
{
    source_hantek_t *source = context;

    if (!source)
        return;

    if (source->device) {

        hantek_close(source->device);

        hantek_destroy(source->device);

        source->device = NULL;

        g_message("Hantek disconnected");
    }

    source->configured = false;
    source->channels_enabled = false;
}

static uint32_t calculate_capture_timeout_ms(
    const hantek_config_t *config)
{
    double interval_ns =
        hantek_config_sample_interval_ns(config);

    double capture_ms =
        interval_ns *
        config->buffer_len / 1e6;

    double timeout_ms =
        2.0 * capture_ms +
        HANTEK_TIMEOUT_MARGIN_MS;

    return (uint32_t)ceil(timeout_ms);
}

static int configure_trigger_level(
    source_hantek_t *source,
    hantek_config_t *hw,
    double voltage)
{
    hantek_scaling_t scaling;

    int rc = hantek_get_scaling(
        source->device,
        hw,
        hw->trigger.source,
        &scaling);

    if (rc != HANTEK_OK)
        return rc;

    double min_voltage =
        hantek_scaling_adc_to_voltage(
            &scaling, 0);

    double max_voltage =
        hantek_scaling_adc_to_voltage(
            &scaling, HANTEK_TRIGGER_LEVEL_MAX);

    double limited_voltage =
        CLAMP(voltage, min_voltage, max_voltage);

    uint8_t code;

    rc = hantek_scaling_voltage_to_adc(
        &scaling,
        limited_voltage,
        &code);

    if (rc != HANTEK_OK)
        return rc;

    hw->trigger.level = code;

    //g_message(
    //    "Trigger CH%u: requested=%.4f V, "
    //    "actual=%.4f V, raw=%u",
    //    (unsigned)hw->trigger.source + 1u,
    //    voltage,
    //    hantek_scaling_adc_to_voltage(
    //        &scaling, code),
    //    (unsigned)code);

    return HANTEK_OK;
}

static int source_configure(
    void *context,
    const acquisition_config_t *config)
{
    source_hantek_t *source = context;

    if (!source ||
        !acquisition_config_validate(config))
        return ACQUISITION_ERR_INVALID_PARAMETER;

    if (!source->device)
        return ACQUISITION_ERR_INVALID_STATE;

    source->configured = false;

    hantek_config_t hw;

    int result = hantek_config_default(&hw);

    if (result != HANTEK_OK)
        return translate_error(result);

    hw.timebase =
        convert_timebase(
            config->seconds_per_div);

    unsigned enabled_count = 0;

    unsigned first_enabled = 0;

    for (unsigned ch = 0;
         ch < WAVEFORM_MAX_CHANNELS;
         ch++) {

        const acquisition_channel_config_t *c =
            &config->channels[ch];

        hw.channels[ch].enabled =
            c->enabled;

        hw.channels[ch].vdiv =
            convert_vdiv(c->volts_per_div);

        hw.channels[ch].coupling =
            c->coupling == ACQUISITION_COUPLING_AC
                ? HANTEK_COUPLING_AC
                : HANTEK_COUPLING_DC;

        hw.channels[ch].bandwidth_limit =
            c->bandwidth_limit;

        /*
         * Runtime zero calibration is valid at position 128.
         * Display positioning is independent of the analog offset.
         */

        hw.channels[ch].position = HANTEK_CENTER_POSITION;

        if (c->enabled) {

            if (enabled_count == 0)
                first_enabled = ch;

            enabled_count++;
        }
    }

    source->channels_enabled =
        enabled_count != 0;

    /*
     * All channels disabled is a valid
     * GUI state, but not a valid Hantek
     * hardware configuration.
     */

    if (enabled_count == 0) {

        source->configured = true;

        return ACQUISITION_OK;
    }

    /*
     * Ensure that the trigger source
     * is an enabled channel.
     */

    unsigned trigger_source =
        config->trigger.source;

    if (!hw.channels[trigger_source].enabled)
        trigger_source = first_enabled;

    hw.trigger.source =
        (uint8_t)trigger_source;

    hw.trigger.slope =
        config->trigger.slope ==
            ACQUISITION_TRIGGER_FALLING
                ? HANTEK_TRIGGER_FALLING
                : HANTEK_TRIGGER_RISING;

    hw.trigger.sweep =
        config->trigger.sweep ==
            ACQUISITION_TRIGGER_NORMAL
                ? HANTEK_TRIGGER_NORMAL
                : HANTEK_TRIGGER_AUTO;

    hw.trigger.horizontal_position_percent =
        config->trigger.horizontal_position_div *
        10.0;

    result = configure_trigger_level(
          source,
          &hw,
          config->trigger.level_volts);

    if (result != HANTEK_OK)
       return translate_error(result);

    result = hantek_configure(
          source->device,
          &hw);

    if (result != HANTEK_OK)
       return translate_error(result);

    source->capture_timeout_ms =
       calculate_capture_timeout_ms(&hw);

    //g_message(
    //      "Hantek capture timeout: %u ms",
    //      (unsigned)source->capture_timeout_ms);

    source->configured = true;

    return ACQUISITION_OK;
}

static int source_capture(
    void *context,
    waveform_data_t *frame,
    uint32_t timeout_ms)
{
    source_hantek_t *source = context;

    if (!source || !frame ||
        timeout_ms == 0)
        return ACQUISITION_ERR_INVALID_PARAMETER;

    if (!source->device ||
        !source->configured)
        return ACQUISITION_ERR_INVALID_STATE;

    waveform_data_init(frame);

    /*
     * Publish an empty frame when all
     * channels are disabled.
     */

    if (!source->channels_enabled)
        return ACQUISITION_OK;

    hantek_frame_t raw;

    if (timeout_ms < source->capture_timeout_ms)
       timeout_ms = source->capture_timeout_ms;

    int result = hantek_capture(
        source->device,
        source->raw_buffer,
        sizeof(source->raw_buffer),
        timeout_ms,
        &raw);

    if (result == HANTEK_ERR_TIMEOUT &&
          !hantek_recovery_required(source->device)) {

       return ACQUISITION_ERR_TIMEOUT;
    }

    if (result != HANTEK_OK)
       return translate_error(result);

    if (raw.sample_count == 0 ||
        raw.sample_count >
            WAVEFORM_MAX_SAMPLES ||
        !isfinite(raw.sample_interval_ns) ||
        raw.sample_interval_ns <= 0.0) {

        return ACQUISITION_ERR_IO;
    }

    frame->sample_count =
        raw.sample_count;

    frame->sample_interval_s =
        raw.sample_interval_ns * 1e-9;

    frame->triggered =
        raw.triggered;

    frame->trigger_sample =
        raw.trigger_sample;

    for (unsigned ch = 0;
         ch < WAVEFORM_MAX_CHANNELS;
         ch++) {

        if (!(raw.channel_mask & (1u << ch)))
            continue;

        for (uint32_t i = 0;
             i < frame->sample_count;
             i++) {

            double voltage;

            result = hantek_frame_get_voltage(
                &raw,
                ch,
                i,
                &voltage);

            if (result != HANTEK_OK)
                return translate_error(result);

            frame->channels[ch].samples[i] =
                (float)voltage;
        }

        frame->channels[ch].valid = true;
    }

    return ACQUISITION_OK;
}

/*
 * Calibration needs a real configured device, even when the GUI
 * currently has every channel disabled. Prepare a known valid
 * configuration. The worker reapplies its acquisition configuration
 * afterwards, recomputing the trigger level.
 */
static int prepare_calibration(source_hantek_t *source)
{
    hantek_config_t hw;

    int rc = hantek_config_default(&hw);

    if (rc != HANTEK_OK)
        return rc;

    hw.timebase = 15;
    hw.buffer_len = HANTEK_BUFFER_LEN;
    hw.trigger.source = 0;
    hw.trigger.level = 128;
    hw.trigger.sweep = HANTEK_TRIGGER_AUTO;
    hw.trigger.slope = HANTEK_TRIGGER_RISING;
    hw.trigger.horizontal_position_percent = 50.0;

    for (unsigned ch = 0; ch < HANTEK_MAX_CHANNELS; ch++) {

        hw.channels[ch].enabled = true;
        hw.channels[ch].vdiv = HANTEK_VDIV_100MV;
        hw.channels[ch].position = HANTEK_CENTER_POSITION;
        hw.channels[ch].coupling = HANTEK_COUPLING_DC;
        hw.channels[ch].bandwidth_limit = false;
    }

    source->configured = false;

    return hantek_configure(source->device, &hw);
}


static int source_calibrate(
    void *context,
    acquisition_calibration_kind_t kind,
    acquisition_calibration_result_t *result)
{
    source_hantek_t *source = context;

    if (!result)
        return ACQUISITION_ERR_INVALID_PARAMETER;

    *result = (acquisition_calibration_result_t){0};

    if (!source ||
        (kind != ACQUISITION_CALIBRATION_QUICK &&
         kind != ACQUISITION_CALIBRATION_FULL))
        return ACQUISITION_ERR_INVALID_PARAMETER;

    if (!source->device)
        return ACQUISITION_ERR_INVALID_STATE;

    /* Check the destination before starting a long calibration. */
    hantek_device_info_t info;

    int rc = hantek_get_info(source->device, &info);

    if (rc != HANTEK_OK) {

        result->device_error = rc;
        int outcome = translate_error(rc);

        result->recovery_required =
            hantek_recovery_required(source->device) ||
            outcome == ACQUISITION_ERR_DISCONNECTED;

        return outcome;
    }

    gchar *path = runtime_zero_path(&info, false);

    if (!path) {

        g_warning("Cannot save calibration: invalid device serial");
        return ACQUISITION_ERR_IO;
    }

    gchar *directory = g_path_get_dirname(path);

    int mkdir_result = g_mkdir_with_parents(directory, 0700);
    int saved_errno = errno;

    g_free(directory);

    if (mkdir_result != 0) {

        g_warning("Cannot create calibration directory: %s",
                  g_strerror(saved_errno));

        g_free(path);
        return ACQUISITION_ERR_IO;
    }

    int outcome = ACQUISITION_OK;

    rc = prepare_calibration(source);

    if (rc != HANTEK_OK) {

        result->recovery_required = true;

        goto library_error;
    }

    if (kind == ACQUISITION_CALIBRATION_QUICK) {

        hantek_zero_report_t report = {0};

        rc = hantek_zero_calibrate_all(
            source->device, source->raw_buffer,
            sizeof(source->raw_buffer),
            HANTEK_CALIBRATION_TIMEOUT_MS, &report);

        result->committed = report.committed;

        if (report.restore_status != HANTEK_OK)
            result->recovery_required = true;

        if (rc == HANTEK_OK &&
            (!report.committed ||
             report.completed_ranges != HANTEK_VDIV_COUNT))
            rc = HANTEK_ERR_INCOMPLETE_CALIBRATION;

    } else {

        hantek_zero_full_report_t report = {0};

        rc = hantek_zero_calibrate_full(
            source->device, source->raw_buffer,
            sizeof(source->raw_buffer),
            HANTEK_CALIBRATION_TIMEOUT_MS, &report);

        result->committed = report.committed;

        if (report.restore_status != HANTEK_OK)
            result->recovery_required = true;

        if (rc == HANTEK_OK &&
            (!report.committed ||
             report.valid_coefficients !=
                HANTEK_MAX_CHANNELS * HANTEK_VDIV_COUNT *
                HANTEK_ADC_MODE_COUNT * 2u))
            rc = HANTEK_ERR_INCOMPLETE_CALIBRATION;
    }

    if (rc != HANTEK_OK)
        goto library_error;

    /* The library's atomic save preserves the old file on failure. */
    rc = hantek_zero_save(source->device, path);

    if (rc != HANTEK_OK)
        goto library_error;

    result->saved = true;

    g_message("Runtime zero calibration saved: %s", path);

    goto done;

library_error:

    result->device_error = rc;
    outcome = translate_error(rc);

    if (hantek_recovery_required(source->device) ||
        outcome == ACQUISITION_ERR_DISCONNECTED)
        result->recovery_required = true;

done:

    source->configured = false;
    g_free(path);

    return outcome;
}


static bool source_get_zero_status(
    void *context, acquisition_zero_status_t *status)
{
    source_hantek_t *source = context;

    if (!source || !source->device || !status)
        return false;

    hantek_zero_status_t raw;

    if (hantek_zero_get_status(source->device, &raw) != HANTEK_OK)
        return false;

    _Static_assert(HANTEK_ADC_MODE_COUNT == 3 &&
                   HANTEK_BW_MODE_COUNT == 2,
                   "Unexpected calibration coverage dimensions");

    *status = (acquisition_zero_status_t){
        .valid_coefficients = raw.valid_coefficients,
        .total_coefficients = raw.total_coefficients,
        .timestamp = raw.timestamp
    };

    for (unsigned m = 0; m < HANTEK_ADC_MODE_COUNT; m++)
        for (unsigned bw = 0; bw < HANTEK_BW_MODE_COUNT; bw++)
            status->valid_by_mode_bw[m][bw] =
                raw.valid_by_mode_bw[m][bw];

    return true;
}


static const acquisition_source_ops_t hantek_ops = {

    .open = source_open,

    .close = source_close,

    .configure = source_configure,

    .capture = source_capture,

    .calibrate = source_calibrate,
    .get_zero_status = source_get_zero_status
};


void source_hantek_init(
    source_hantek_t *source)
{
    if (!source)
        return;

    *source = (source_hantek_t){0};
}


acquisition_source_t source_hantek_get_source(
    source_hantek_t *source)
{
    return (acquisition_source_t){

        .ops = &hantek_ops,

        .context = source,
        .capabilities = &hantek_capabilities
    };
}

