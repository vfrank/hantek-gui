#include "source_simulator.h"
#include "waveform_simulator.h"

#define PHASE_INCREMENT 0.05
#define TWO_PI 6.28318530717958647692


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

        .context = simulator
    };
}
