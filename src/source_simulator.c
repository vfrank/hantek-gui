#include "source_simulator.h"
#include "waveform_simulator.h"

#define PHASE_INCREMENT 0.05
#define TWO_PI 6.28318530717958647692


/* Selectable display ranges for the synthetic source. The simulator
 * accepts other positive finite ranges, too. Keep these independent of
 * Hantek, so a simulator-only build has no hardware dependency.
 */
static const double simulator_vdiv_values[] = {
    0.002, 0.005, 0.010, 0.020, 0.050, 0.100,
    0.200, 0.500, 1.0, 2.0, 5.0, 10.0
};

static const double simulator_timebase_values[] = {
    2e-9, 5e-9, 10e-9, 20e-9, 50e-9, 100e-9, 200e-9, 500e-9,
    1e-6, 2e-6, 5e-6, 10e-6, 20e-6, 50e-6, 100e-6, 200e-6, 500e-6,
    1e-3, 2e-3, 5e-3, 10e-3, 20e-3, 50e-3, 100e-3, 200e-3, 500e-3,
    1.0, 2.0, 5.0, 10.0, 20.0, 50.0, 100.0, 200.0, 500.0, 1000.0
};

static const acquisition_capabilities_t simulator_capabilities = {
    .channel_count = WAVEFORM_MAX_CHANNELS,
    .volts_per_div = {simulator_vdiv_values,
        sizeof(simulator_vdiv_values) / sizeof(simulator_vdiv_values[0])},
    .seconds_per_div = {simulator_timebase_values,
        sizeof(simulator_timebase_values) / sizeof(simulator_timebase_values[0])},
    .coupling_mask = ACQUISITION_CAP_COUPLING_DC,
    /* These are accepted simulation configuration choices. They do not
     * imply that a physical trigger circuit is modeled. */
    .trigger_slope_mask = ACQUISITION_CAP_SLOPE_RISING |
                          ACQUISITION_CAP_SLOPE_FALLING,
    .trigger_sweep_mask = ACQUISITION_CAP_SWEEP_AUTO |
                          ACQUISITION_CAP_SWEEP_NORMAL,
    .bandwidth_limit = false,
    .adc_bits = 0
};

static int simulator_open(
    void *context)
{
    source_simulator_t *simulator =
        context;

    if (!simulator)
        return ACQUISITION_ERR_INVALID_PARAMETER;

    if (simulator->opened)
        return ACQUISITION_ERR_INVALID_STATE;

    simulator->opened = true;
    simulator->configured = false;

    return ACQUISITION_OK;
}


static void simulator_close(
    void *context)
{
    source_simulator_t *simulator =
        context;

    if (!simulator)
        return;

    simulator->opened = false;
    simulator->configured = false;
}


static int simulator_configure(
    void *context,
    const acquisition_config_t *config)
{
    source_simulator_t *simulator =
        context;

    if (!simulator ||
        !acquisition_config_validate(config))
        return ACQUISITION_ERR_INVALID_PARAMETER;

    if (!simulator->opened)
        return ACQUISITION_ERR_INVALID_STATE;

    simulator->config = *config;

    simulator->configured = true;

    return ACQUISITION_OK;
}


static int simulator_capture(
    void *context,
    waveform_data_t *frame,
    uint32_t timeout_ms)
{
    source_simulator_t *simulator =
        context;

    if (!simulator ||
        !frame ||
        timeout_ms == 0)
        return ACQUISITION_ERR_INVALID_PARAMETER;

    if (!simulator->opened ||
        !simulator->configured)
        return ACQUISITION_ERR_INVALID_STATE;

    waveform_simulator_generate_configured(
        frame,
        &simulator->config,
        simulator->phase_rad);

    simulator->phase_rad +=
        PHASE_INCREMENT;

    if (simulator->phase_rad >= TWO_PI)
        simulator->phase_rad -= TWO_PI;

    return ACQUISITION_OK;
}


static const acquisition_source_ops_t simulator_ops = {

    .open = simulator_open,

    .close = simulator_close,

    .configure = simulator_configure,

    .capture = simulator_capture
};


void source_simulator_init(
    source_simulator_t *simulator)
{
    if (!simulator)
        return;

    *simulator = (source_simulator_t){0};

    acquisition_config_init(
        &simulator->config);
}


acquisition_source_t source_simulator_get_source(
    source_simulator_t *simulator)
{
    return (acquisition_source_t){

        .ops = &simulator_ops,

        .context = simulator,
        .capabilities = &simulator_capabilities
    };
}
