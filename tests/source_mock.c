#include "source_mock.h"

static gint atomic_int_exchange(gint *ptr, gint value)
{
    gint old_value;

    do
    {
        old_value = g_atomic_int_get(ptr);
    }
    while (!g_atomic_int_compare_and_exchange(
        ptr, old_value, value));

    return old_value;
}

static int mock_open(void *context)
{
    source_mock_t *mock = context;

    g_atomic_int_inc(&mock->open_calls);

    int error = atomic_int_exchange(
        &mock->next_open_error,
        ACQUISITION_OK);

    if (error != ACQUISITION_OK)
        return error;

    if (mock->opened)
        return ACQUISITION_ERR_INVALID_STATE;

    mock->zero_count = mock->saved_zero_count;
    mock->opened = true;
    mock->configured = false;

    return ACQUISITION_OK;
}


static void mock_close(void *context)
{
    source_mock_t *mock = context;

    g_atomic_int_inc(&mock->close_calls);

    mock->opened = false;
    mock->configured = false;
}


static int mock_configure(
    void *context,
    const acquisition_config_t *config)
{
    source_mock_t *mock = context;

    g_atomic_int_inc(
        &mock->configure_calls);

    int error = atomic_int_exchange(
        &mock->next_configure_error,
        ACQUISITION_OK);

    if (error != ACQUISITION_OK)
        return error;

    if (!mock->opened)
        return ACQUISITION_ERR_INVALID_STATE;

    if (!acquisition_config_validate(config))
        return ACQUISITION_ERR_INVALID_PARAMETER;

    mock->config = *config;
    mock->configured = true;

    return ACQUISITION_OK;
}


static int mock_capture(
    void *context,
    waveform_data_t *frame,
    uint32_t timeout_ms)
{
    source_mock_t *mock = context;

    g_atomic_int_inc(
        &mock->capture_calls);

    while (g_atomic_int_get(&mock->capture_blocked))
        g_usleep(1000);

    int error = atomic_int_exchange(
        &mock->next_capture_error,
        ACQUISITION_OK);

    if (error != ACQUISITION_OK)
        return error;

    if (!mock->opened ||
        !mock->configured)
        return ACQUISITION_ERR_INVALID_STATE;

    if (!frame || timeout_ms == 0)
        return ACQUISITION_ERR_INVALID_PARAMETER;

    waveform_data_init(frame);

    frame->sample_count =
        WAVEFORM_MAX_SAMPLES;

    frame->sample_interval_s =
        mock->config.seconds_per_div / 250.0;

    frame->triggered = true;

    frame->trigger_sample =
        frame->sample_count / 2;

    for (unsigned ch = 0;
         ch < WAVEFORM_MAX_CHANNELS;
         ch++) {

        frame->channels[ch].valid =
            mock->config.channels[ch].enabled;
    }

    return ACQUISITION_OK;
}


static int mock_calibrate(
    void *context,
    acquisition_calibration_kind_t kind,
    acquisition_calibration_result_t *result)
{
    source_mock_t *mock = context;

    *result = (acquisition_calibration_result_t){0};

    if (!mock->opened)
        return ACQUISITION_ERR_INVALID_STATE;

    g_atomic_int_set(&mock->calibration_kind, kind);
    g_atomic_int_inc(&mock->calibration_calls);

    /* Test gate lets a test hold the job in RUNNING deterministically. */
    while (g_atomic_int_get(&mock->calibration_blocked))
        g_usleep(1000);

    mock->configured = false;

    int error = atomic_int_exchange(
        &mock->next_calibration_error, ACQUISITION_OK);

    result->recovery_required = atomic_int_exchange(
        &mock->next_calibration_recovery, 0) != 0;

    if (error != ACQUISITION_OK)
        return error;

    result->committed = true;

    if (kind == ACQUISITION_CALIBRATION_FULL)
        mock->zero_count = 288;
    else if (mock->zero_count == 0)
        mock->zero_count = 48;

    error = atomic_int_exchange(
        &mock->next_save_error, ACQUISITION_OK);

    if (error != ACQUISITION_OK)
        return error;

    mock->saved_zero_count = mock->zero_count;
    result->saved = true;
    return ACQUISITION_OK;
}


static bool mock_get_zero_status(
    void *context, acquisition_zero_status_t *status)
{
    source_mock_t *mock = context;

    if (!mock->opened || !status)
        return false;

    *status = (acquisition_zero_status_t){
        .valid_coefficients = mock->zero_count,
        .total_coefficients = 288,
        .timestamp = mock->zero_count ? 123456789 : 0
    };

    if (mock->zero_count == 288) {

        for (unsigned m = 0; m < 3; m++)
            for (unsigned bw = 0; bw < 2; bw++)
                status->valid_by_mode_bw[m][bw] = 48;

    } else if (mock->zero_count == 48) {

        status->valid_by_mode_bw[2][0] = 48;
    }

    return true;
}


static const acquisition_source_ops_t mock_ops = {

    .open = mock_open,
    .close = mock_close,
    .configure = mock_configure,
    .capture = mock_capture,

    .calibrate = mock_calibrate,
    .get_zero_status = mock_get_zero_status
};


void source_mock_init(
    source_mock_t *mock)
{
    *mock = (source_mock_t){0};

    acquisition_config_init(
        &mock->config);
}


acquisition_source_t source_mock_get_source(
    source_mock_t *mock)
{
    return (acquisition_source_t){

        .ops = &mock_ops,
        .context = mock
    };
}
