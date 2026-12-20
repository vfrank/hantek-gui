#include "controller.h"
#include "waveform_view.h"
#include "waveform_data.h"
#include "waveform_simulator.h"

#include <math.h>

struct controller {
    GtkWidget *waveform;

    waveform_display_t display;
};


static void update_display(
    controller_t *controller)
{
    waveform_view_set_display(
        controller->waveform,
        &controller->display);
}


controller_t *controller_create(
    GtkWidget *waveform)
{
    if (!waveform)
        return NULL;

    controller_t *controller =
        g_new0(controller_t, 1);

    controller->waveform = waveform;

    waveform_display_init(
        &controller->display);

    controller->display.channels[0].visible =
        true;

    controller->display.channels[0].volts_per_div =
        0.5;

    controller->display.channels[1].visible =
        true;

    controller->display.channels[1].volts_per_div =
        0.5;

    controller->display.channels[1].zero_position_div =
        -2.0;

    waveform_data_t *data =
        g_new0(waveform_data_t, 1);

    waveform_simulator_generate(data);

    waveform_view_set_data(waveform, data);

    g_free(data);

    update_display(controller);

    return controller;
}

bool controller_get_display(
    const controller_t *controller,
    waveform_display_t *display)
{
    if (!controller || !display)
        return false;

    *display = controller->display;

    return true;
}

void controller_destroy(
    controller_t *controller)
{
    g_free(controller);
}


void controller_set_channel_visible(
    controller_t *controller,
    unsigned channel,
    bool visible)
{
    if (!controller ||
        channel >= WAVEFORM_MAX_CHANNELS)
        return;

    controller->display.channels[channel].visible =
        visible;

    update_display(controller);
}


void controller_set_channel_scale(
    controller_t *controller,
    unsigned channel,
    double volts_per_div)
{
    if (!controller ||
        channel >= WAVEFORM_MAX_CHANNELS ||
        !isfinite(volts_per_div) ||
        volts_per_div <= 0.0)
        return;

    controller->display.channels[channel].volts_per_div =
        volts_per_div;

    update_display(controller);
}


void controller_set_channel_position(
    controller_t *controller,
    unsigned channel,
    double position_div)
{
    if (!controller ||
        channel >= WAVEFORM_MAX_CHANNELS ||
        !isfinite(position_div))
        return;

    controller->display.channels[channel].zero_position_div =
        position_div;

    update_display(controller);
}


void controller_set_timebase(
    controller_t *controller,
    double seconds_per_div)
{
    if (!controller ||
        !isfinite(seconds_per_div) ||
        seconds_per_div <= 0.0)
        return;

    controller->display.seconds_per_div =
        seconds_per_div;

    update_display(controller);
}


void controller_set_horizontal_position(
    controller_t *controller,
    double position_div)
{
    if (!controller ||
        !isfinite(position_div) ||
        position_div < 0.0 ||
        position_div > 10.0)
        return;

    controller->display.horizontal_position_div =
        position_div;

    update_display(controller);
}
