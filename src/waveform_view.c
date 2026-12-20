#include "waveform_view.h"

#include <math.h>

#define HORIZONTAL_DIVISIONS 10
#define VERTICAL_DIVISIONS    8

#define DISPLAY_MARGIN 12.0

typedef struct {
    double x;
    double y;
    double width;
    double height;
} plot_area_t;

typedef struct {
    waveform_data_t data;
    waveform_display_t display;

} waveform_view_state_t;

static const double channel_colors
    [WAVEFORM_MAX_CHANNELS][3] = {

    {1.0, 0.8, 0.1},  /* CH1: Yellow  */
    {0.1, 0.8, 0.9},  /* CH2: Cyan    */
    {0.9, 0.3, 0.7},  /* CH3: Magenta */
    {0.3, 0.9, 0.4}   /* CH4: Green   */
};

static waveform_view_state_t *get_state(
    GtkWidget *widget)
{
    if (!widget)
        return NULL;

    return g_object_get_data(
        G_OBJECT(widget),
        "waveform-view-state");
}

static void draw_graticule(
    cairo_t *cr,
    const plot_area_t *area)
{
    double dx =
        area->width / HORIZONTAL_DIVISIONS;

    double dy =
        area->height / VERTICAL_DIVISIONS;

    cairo_set_source_rgb(cr, 0.16, 0.20, 0.24);
    cairo_set_line_width(cr, 1.0);

    /* Vertical grid lines. */

    for (unsigned i = 0;
         i <= HORIZONTAL_DIVISIONS;
         i++) {

        double x = area->x + i * dx;

        cairo_move_to(cr, x, area->y);

        cairo_line_to(
            cr, x, area->y + area->height);
    }

    /* Horizontal grid lines. */

    for (unsigned i = 0;
         i <= VERTICAL_DIVISIONS;
         i++) {

        double y = area->y + i * dy;

        cairo_move_to(cr, area->x, y);

        cairo_line_to(
            cr, area->x + area->width, y);
    }

    cairo_stroke(cr);

    /* Central axes. */

    cairo_set_source_rgb(cr, 0.35, 0.39, 0.43);

    double cx = area->x + area->width / 2.0;
    double cy = area->y + area->height / 2.0;

    cairo_move_to(cr, cx, area->y);

    cairo_line_to(
        cr, cx, area->y + area->height);

    cairo_move_to(cr, area->x, cy);

    cairo_line_to(
        cr, area->x + area->width, cy);

    cairo_stroke(cr);

    /* Outer border. */

    cairo_rectangle(
        cr,
        area->x,
        area->y,
        area->width,
        area->height);

    cairo_stroke(cr);
}

static double sample_to_x(
    const plot_area_t *area,
    const waveform_data_t *data,
    const waveform_display_t *display,
    uint32_t index)
{
    double pixels_per_div =
        area->width / HORIZONTAL_DIVISIONS;

    double reference_sample =
        data->triggered ?
        data->trigger_sample : 0.0;

    double time =
        ((double)index - reference_sample) *
        data->sample_interval_s;

    double position =
        data->triggered ?
        display->horizontal_position_div : 0.0;

    return area->x +
        (position +
         time / display->seconds_per_div) *
        pixels_per_div;
}


static double voltage_to_y(
    const plot_area_t *area,
    const waveform_channel_display_t *display,
    double voltage)
{
    double pixels_per_div =
        area->height / VERTICAL_DIVISIONS;

    double center_y =
        area->y + area->height / 2.0;

    return center_y -
        (display->zero_position_div +
         voltage / display->volts_per_div) *
        pixels_per_div;
}

static void draw_zero_markers(
    cairo_t *cr,
    const plot_area_t *area,
    const waveform_view_state_t *state)
{
    for (unsigned ch = 0;
         ch < WAVEFORM_MAX_CHANNELS;
         ch++) {

        const waveform_channel_display_t *cfg =
            &state->display.channels[ch];

        if (!cfg->visible ||
            !state->data.channels[ch].valid ||
            !isfinite(cfg->volts_per_div) ||
            cfg->volts_per_div <= 0.0)
            continue;

        double y =
            voltage_to_y(area, cfg, 0.0);

        if (!isfinite(y) ||
            y < area->y ||
            y > area->y + area->height)
            continue;

        cairo_set_source_rgb(
            cr,
            channel_colors[ch][0],
            channel_colors[ch][1],
            channel_colors[ch][2]);

        cairo_move_to(cr, area->x, y);

        cairo_line_to(
            cr, area->x - 8.0, y - 5.0);

        cairo_line_to(
            cr, area->x - 8.0, y + 5.0);

        cairo_close_path(cr);

        cairo_fill(cr);
    }
}

static void draw_trigger_marker(
    cairo_t *cr,
    const plot_area_t *area,
    const waveform_view_state_t *state)
{
    if (!state->data.triggered)
        return;

    double position =
        state->display.horizontal_position_div;

    if (!isfinite(position) ||
        position < 0.0 ||
        position > HORIZONTAL_DIVISIONS)
        return;

    double x = area->x +
        position * area->width /
        HORIZONTAL_DIVISIONS;

    double y = area->y;

    cairo_set_source_rgb(cr, 0.9, 0.9, 0.9);

    cairo_move_to(cr, x, y);

    cairo_line_to(cr, x - 5.0, y - 8.0);
    cairo_line_to(cr, x + 5.0, y - 8.0);

    cairo_close_path(cr);

    cairo_fill(cr);
}

static void draw_waveforms(
    cairo_t *cr,
    const plot_area_t *area,
    const waveform_view_state_t *state)
{
    const waveform_data_t *data =
        &state->data;

    const waveform_display_t *display =
        &state->display;

    if (data->sample_count == 0 ||
        data->sample_count > WAVEFORM_MAX_SAMPLES ||
        !isfinite(data->sample_interval_s) ||
        data->sample_interval_s <= 0.0 ||
        !isfinite(display->seconds_per_div) ||
        display->seconds_per_div <= 0.0)
        return;

    cairo_save(cr);

    cairo_rectangle(
        cr,
        area->x,
        area->y,
        area->width,
        area->height);

    cairo_clip(cr);

    cairo_set_line_width(cr, 1.5);

    for (unsigned ch = 0;
         ch < WAVEFORM_MAX_CHANNELS;
         ch++) {

        const waveform_channel_t *channel =
            &data->channels[ch];

        const waveform_channel_display_t *cfg =
            &display->channels[ch];

        if (!channel->valid ||
            !cfg->visible ||
            !isfinite(cfg->volts_per_div) ||
            cfg->volts_per_div <= 0.0)
            continue;

        cairo_set_source_rgb(
            cr,
            channel_colors[ch][0],
            channel_colors[ch][1],
            channel_colors[ch][2]);

        bool path_started = false;

        for (uint32_t i = 0;
             i < data->sample_count;
             i++) {

            double x = sample_to_x(
                area, data, display, i);

            double y = voltage_to_y(
                area, cfg, channel->samples[i]);

            if (!isfinite(x) || !isfinite(y)) {
                path_started = false;
                continue;
            }

            if (!path_started) {

                cairo_move_to(cr, x, y);
                path_started = true;

            } else {

                cairo_line_to(cr, x, y);
            }
        }

        cairo_stroke(cr);
    }

    cairo_restore(cr);
}

static void on_draw(
    GtkDrawingArea *drawing_area,
    cairo_t *cr,
    int width,
    int height,
    gpointer user_data)
{
    (void)drawing_area;

    const waveform_view_state_t *state =
        user_data;

    cairo_set_source_rgb(cr, 0.03, 0.05, 0.07);
    cairo_paint(cr);

    if (width <= 2.0 * DISPLAY_MARGIN ||
        height <= 2.0 * DISPLAY_MARGIN)
        return;

    plot_area_t area = {
        .x = DISPLAY_MARGIN,
        .y = DISPLAY_MARGIN,

        .width =
            width - 2.0 * DISPLAY_MARGIN,

        .height =
            height - 2.0 * DISPLAY_MARGIN
    };

    draw_graticule(cr, &area);

    draw_waveforms(cr, &area, state);

    draw_zero_markers(cr, &area, state);

    draw_trigger_marker(cr, &area, state);
}

GtkWidget *waveform_view_new(void)
{
    GtkWidget *widget =
        gtk_drawing_area_new();

    waveform_view_state_t *state =
        g_new0(waveform_view_state_t, 1);

    waveform_data_init(&state->data);

    waveform_display_init(&state->display);

    g_object_set_data_full(
        G_OBJECT(widget),
        "waveform-view-state",
        state,
        g_free);

    gtk_widget_set_hexpand(widget, TRUE);
    gtk_widget_set_vexpand(widget, TRUE);

    gtk_drawing_area_set_content_width(
        GTK_DRAWING_AREA(widget), 320);

    gtk_drawing_area_set_content_height(
        GTK_DRAWING_AREA(widget), 240);

    gtk_drawing_area_set_draw_func(
        GTK_DRAWING_AREA(widget),
        on_draw,
        state,
        NULL);

    return widget;
}

void waveform_view_set_data(
    GtkWidget *widget,
    const waveform_data_t *data)
{
    waveform_view_state_t *state =
        get_state(widget);

    if (!state || !data)
        return;

    state->data = *data;

    gtk_widget_queue_draw(widget);
}

void waveform_view_set_display(
    GtkWidget *widget,
    const waveform_display_t *display)
{
    waveform_view_state_t *state =
        get_state(widget);

    if (!state || !display)
        return;

    state->display = *display;

    gtk_widget_queue_draw(widget);
}

