#include "waveform_view.h"
#include "channel_palette.h"
#include "measurement_format.h"
#include "waveform_zoom.h"

#include <math.h>

#define HORIZONTAL_DIVISIONS WAVEFORM_CURSOR_HORIZONTAL_DIVISIONS
#define VERTICAL_DIVISIONS   WAVEFORM_CURSOR_VERTICAL_DIVISIONS
#define CURSOR_HIT_DISTANCE  6.0

#define CHANNEL_HIT_WIDTH  16.0
#define CHANNEL_HIT_HEIGHT 10.0
#define TRIGGER_HIT_WIDTH 12.0
#define TRIGGER_HIT_HEIGHT 16.0

#define DISPLAY_MARGIN 12.0

typedef struct {
    double x;
    double y;
    double width;
    double height;
} plot_area_t;

typedef enum {
    DRAG_NONE = 0,
    DRAG_TRIGGER,
    DRAG_CHANNEL,
    DRAG_TRIGGER_LEVEL,
    DRAG_TIME_CURSOR,
    DRAG_VOLTAGE_CURSOR

} waveform_drag_type_t;

typedef struct {
    waveform_data_t data;
    waveform_display_t display;
    waveform_cursors_t cursors;
    waveform_zoom_t zoom;
    waveform_math_config_t math_config;
    waveform_math_result_t math_result;
    bool zoom_allowed;
    bool panning;
    bool pan_moved;
    double pan_start_div;
    double pan_width;
    bool pointer_known;
    double pointer_x;
    double pointer_y;
    bool trigger_level_enabled;
    unsigned trigger_channel;
    double trigger_level_volts;

    waveform_position_callback_t position_callback;
    void *position_callback_data;

    waveform_vertical_callback_t vertical_callback;
    void *vertical_callback_data;

    waveform_drag_type_t drag_type;

    unsigned drag_channel;
    unsigned drag_cursor;

    waveform_trigger_level_callback_t
       trigger_level_callback;

    void *trigger_level_callback_data;

    double drag_start_volts_per_div;
    double drag_start_position;
    double drag_plot_width;
    double drag_plot_height;

} waveform_view_state_t;

/* Orange distinguishes the virtual trace from all four sources. */
static const double math_color[3] = {1.0, 0.45, 0.16};

static void update_math(waveform_view_state_t *state)
{
    waveform_math_compute(&state->math_config, &state->data,
        &state->display, &state->math_result);
}

static double voltage_to_y(
    const plot_area_t *area,
    const waveform_channel_display_t *display,
    double voltage);

static waveform_view_state_t *get_state(
    GtkWidget *widget)
{
    if (!widget)
        return NULL;

    return g_object_get_data(
        G_OBJECT(widget),
        "waveform-view-state");
}

static bool trigger_hit_test(
    GtkWidget *widget,
    waveform_view_state_t *state,
    double x,
    double y)
{
    /* The zoomed trigger marker is informational. Reset the view
     * before changing the hardware horizontal trigger position.
     */
    if (!state->data.triggered || waveform_zoom_active(&state->zoom))
        return false;

    double width =
        gtk_widget_get_width(widget)
        - 2.0 * DISPLAY_MARGIN;

    if (width <= 0.0)
        return false;

    double trigger_x =
        DISPLAY_MARGIN +
        state->display.horizontal_position_div *
        width / HORIZONTAL_DIVISIONS;

    return
        fabs(x - trigger_x) <= TRIGGER_HIT_WIDTH &&
        fabs(y - DISPLAY_MARGIN) <= TRIGGER_HIT_HEIGHT;
}

static int channel_hit_test(
    GtkWidget *widget,
    waveform_view_state_t *state,
    double x,
    double y)
{
    double height =
        gtk_widget_get_height(widget)
        - 2.0 * DISPLAY_MARGIN;

    if (height <= 0.0)
        return -1;

    if (fabs(x - DISPLAY_MARGIN) >
        CHANNEL_HIT_WIDTH)
        return -1;

    double center_y =
        DISPLAY_MARGIN + height / 2.0;

    double div_height =
        height / VERTICAL_DIVISIONS;

    int best_channel = -1;

    double best_distance =
        CHANNEL_HIT_HEIGHT;

    for (unsigned ch = 0;
         ch < WAVEFORM_MAX_CHANNELS;
         ch++) {

        if (!state->display.channels[ch].visible ||
            !state->data.channels[ch].valid)
            continue;

        double marker_y =
            center_y -
            state->display.channels[ch].zero_position_div *
            div_height;

        if (marker_y < DISPLAY_MARGIN ||
            marker_y > DISPLAY_MARGIN + height)
            continue;

        double distance =
            fabs(y - marker_y);

        if (distance <= best_distance) {

            best_distance = distance;
            best_channel = (int)ch;
        }
    }

    return best_channel;
}

static bool trigger_level_hit_test(
    GtkWidget *widget,
    waveform_view_state_t *state,
    double x,
    double y)
{
    unsigned ch = state->trigger_channel;

    if (!state->trigger_level_enabled || ch >= WAVEFORM_MAX_CHANNELS)
        return false;

    const waveform_channel_display_t *cfg =
        &state->display.channels[ch];

    if (!cfg->visible ||
        !isfinite(cfg->volts_per_div) ||
        cfg->volts_per_div <= 0.0)
        return false;

    plot_area_t area = {
        .x = DISPLAY_MARGIN,
        .y = DISPLAY_MARGIN,

        .width =
            gtk_widget_get_width(widget) -
            2.0 * DISPLAY_MARGIN,

        .height =
            gtk_widget_get_height(widget) -
            2.0 * DISPLAY_MARGIN
    };

    if (area.width <= 0.0 ||
        area.height <= 0.0)
        return false;

    double marker_x =
        area.x + area.width;

    double marker_y =
        voltage_to_y(
            &area,
            cfg,
            state->trigger_level_volts);

    if (!isfinite(marker_y))
       return false;

    marker_y = CLAMP(
          marker_y,
          area.y,
          area.y + area.height);

    return
        fabs(x - marker_x) <= CHANNEL_HIT_WIDTH &&
        fabs(y - marker_y) <= CHANNEL_HIT_HEIGHT;
}

static bool voltage_cursors_visible(const waveform_view_state_t *state)
{
    unsigned ch = state->cursors.voltage_channel;
    return state->cursors.voltage_enabled &&
        ch < WAVEFORM_MAX_CHANNELS && state->display.channels[ch].visible;
}

/* Grid positions are shared by painting and hit testing. */
static double time_cursor_x(const plot_area_t *area, double position)
{
    return area->x + position * area->width / HORIZONTAL_DIVISIONS;
}

static double voltage_cursor_y(const plot_area_t *area, double position)
{
    return area->y + area->height / 2.0 -
        position * area->height / VERTICAL_DIVISIONS;
}

/* Old marker hit tests have priority. Inside the plot pick the nearest
 * enabled cursor. Ties select the first cursor (it can be moved away).
 */
static waveform_drag_type_t cursor_hit_test(
    GtkWidget *widget, const waveform_view_state_t *state,
    double x, double y, unsigned *index)
{
    const plot_area_t area = {
        DISPLAY_MARGIN, DISPLAY_MARGIN,
        gtk_widget_get_width(widget) - 2.0 * DISPLAY_MARGIN,
        gtk_widget_get_height(widget) - 2.0 * DISPLAY_MARGIN
    };

    if (area.width <= 0.0 || area.height <= 0.0 ||
        !isfinite(x) || !isfinite(y) ||
        x < area.x || x > area.x + area.width ||
        y < area.y || y > area.y + area.height)
        return DRAG_NONE;

    double best = CURSOR_HIT_DISTANCE;
    waveform_drag_type_t type = DRAG_NONE;
    unsigned selected = 0;

    for (unsigned i = 0; i < WAVEFORM_CURSOR_COUNT; ++i) {
        if (state->cursors.time_enabled) {
            double distance = fabs(x -
                time_cursor_x(&area, state->cursors.time_div[i]));
            if (distance <= best &&
                (type == DRAG_NONE || distance < best)) {
                best = distance;
                selected = i;
                type = DRAG_TIME_CURSOR;
            }
        }

        if (voltage_cursors_visible(state)) {
            double distance = fabs(y -
                voltage_cursor_y(&area, state->cursors.voltage_div[i]));
            if (distance <= best &&
                (type == DRAG_NONE || distance < best)) {
                best = distance;
                selected = i;
                type = DRAG_VOLTAGE_CURSOR;
            }
        }
    }

    if (type != DRAG_NONE && index)
        *index = selected;

    return type;
}

static void on_drag_begin(
    GtkGestureDrag *gesture,
    double start_x,
    double start_y,
    gpointer user_data)
{
    waveform_view_state_t *state =
        user_data;

    GtkWidget *widget =
        gtk_event_controller_get_widget(
            GTK_EVENT_CONTROLLER(gesture));

    state->drag_type = DRAG_NONE;

    if (state->panning)
        goto denied;

    state->drag_plot_width =
        gtk_widget_get_width(widget)
        - 2.0 * DISPLAY_MARGIN;

    state->drag_plot_height =
        gtk_widget_get_height(widget)
        - 2.0 * DISPLAY_MARGIN;

    if (state->drag_plot_width <= 0.0 ||
        state->drag_plot_height <= 0.0)
        goto denied;

    /* Check horizontal trigger marker. */

    if (trigger_hit_test(
            widget, state, start_x, start_y)) {

        state->drag_type = DRAG_TRIGGER;

        state->drag_start_position =
            state->display.horizontal_position_div;

        gtk_widget_set_cursor_from_name(
            widget, "ew-resize");

        goto claimed;
    }

    /* Check trigger level marker. */

    if (trigger_level_hit_test(
             widget, state, start_x, start_y)) {

       state->drag_type = DRAG_TRIGGER_LEVEL;

       state->drag_channel =
          state->trigger_channel;

       const waveform_channel_display_t *cfg =
          &state->display.channels[
          state->drag_channel];

       double min_voltage =
          (-VERTICAL_DIVISIONS / 2.0 -
           cfg->zero_position_div) *
          cfg->volts_per_div;

       double max_voltage =
          (VERTICAL_DIVISIONS / 2.0 -
           cfg->zero_position_div) *
          cfg->volts_per_div;

       state->drag_start_position = CLAMP(
             state->trigger_level_volts,
             min_voltage,
             max_voltage);

       state->drag_start_volts_per_div =
          cfg->volts_per_div;

       /* Apply the visible boundary voltage. */

       if (state->trigger_level_callback &&
             state->drag_start_position !=
             state->trigger_level_volts) {

          state->trigger_level_callback(
                state->drag_start_position,
                state->trigger_level_callback_data);
       }

       gtk_widget_set_cursor_from_name(
             widget, "ns-resize");

       gtk_widget_queue_draw(widget);

       goto claimed;
    }

    /* Check vertical channel markers. */

    int channel =
        channel_hit_test(
            widget, state, start_x, start_y);

    if (channel >= 0) {

        state->drag_type = DRAG_CHANNEL;

        state->drag_channel =
            (unsigned)channel;

        state->drag_start_position =
            state->display.channels[channel]
                .zero_position_div;

        gtk_widget_set_cursor_from_name(
            widget, "ns-resize");

        goto claimed;
    }

    /* Measurement cursors are independent of the controller. */
    state->drag_type = cursor_hit_test(
        widget, state, start_x, start_y, &state->drag_cursor);

    if (state->drag_type == DRAG_TIME_CURSOR) {
        state->drag_start_position =
            state->cursors.time_div[state->drag_cursor];
        gtk_widget_set_cursor_from_name(widget, "ew-resize");
        goto claimed;
    }

    if (state->drag_type == DRAG_VOLTAGE_CURSOR) {
        state->drag_start_position =
            state->cursors.voltage_div[state->drag_cursor];
        gtk_widget_set_cursor_from_name(widget, "ns-resize");
        goto claimed;
    }

denied:

    gtk_gesture_set_state(
        GTK_GESTURE(gesture),
        GTK_EVENT_SEQUENCE_DENIED);

    return;

claimed:

    gtk_gesture_set_state(
        GTK_GESTURE(gesture),
        GTK_EVENT_SEQUENCE_CLAIMED);
}

static void on_drag_update(
    GtkGestureDrag *gesture,
    double offset_x,
    double offset_y,
    gpointer user_data)
{
    waveform_view_state_t *state =
        user_data;

    switch (state->drag_type) {

    case DRAG_TRIGGER: {

        double delta_div =
            offset_x * HORIZONTAL_DIVISIONS /
            state->drag_plot_width;

        double position =
            state->drag_start_position +
            delta_div;

        position = CLAMP(
            position,
            0.0,
            (double)HORIZONTAL_DIVISIONS);

        if (state->position_callback) {

            state->position_callback(
                position,
                state->position_callback_data);
        }

        break;
    }

    case DRAG_CHANNEL: {

        double delta_div =
            -offset_y * VERTICAL_DIVISIONS /
            state->drag_plot_height;

        double position =
            state->drag_start_position +
            delta_div;

        position = CLAMP(
            position,
            -VERTICAL_DIVISIONS / 2.0,
             VERTICAL_DIVISIONS / 2.0);

        if (state->vertical_callback) {

            state->vertical_callback(
                state->drag_channel,
                position,
                state->vertical_callback_data);
        }

        break;
    }

    case DRAG_TRIGGER_LEVEL: {

        if (state->drag_channel !=
            state->trigger_channel)
            break;

        double delta_div =
            -offset_y * VERTICAL_DIVISIONS /
            state->drag_plot_height;

        double voltage =
            state->drag_start_position +
            delta_div *
            state->drag_start_volts_per_div;

        const waveform_channel_display_t *cfg =
            &state->display.channels[
                state->drag_channel];

        double min_voltage =
            (-VERTICAL_DIVISIONS / 2.0 -
             cfg->zero_position_div) *
            cfg->volts_per_div;

        double max_voltage =
            (VERTICAL_DIVISIONS / 2.0 -
             cfg->zero_position_div) *
            cfg->volts_per_div;

        voltage = CLAMP(
            voltage,
            min_voltage,
            max_voltage);

        if (state->trigger_level_callback) {

            state->trigger_level_callback(
                voltage,
                state->trigger_level_callback_data);
        }

        break;
    }

    case DRAG_TIME_CURSOR:
        if (state->cursors.time_enabled &&
            waveform_cursors_set_time(&state->cursors,
                state->drag_cursor, state->drag_start_position +
                offset_x * HORIZONTAL_DIVISIONS / state->drag_plot_width)) {
            gtk_widget_queue_draw(gtk_event_controller_get_widget(
                GTK_EVENT_CONTROLLER(gesture)));
        }
        break;

    case DRAG_VOLTAGE_CURSOR:
        if (voltage_cursors_visible(state) &&
            waveform_cursors_set_voltage(&state->cursors,
                state->drag_cursor, state->drag_start_position -
                offset_y * VERTICAL_DIVISIONS / state->drag_plot_height)) {
            gtk_widget_queue_draw(gtk_event_controller_get_widget(
                GTK_EVENT_CONTROLLER(gesture)));
        }
        break;

    case DRAG_NONE:
        break;
    }
}

static void on_drag_end(
    GtkGestureDrag *gesture,
    double offset_x,
    double offset_y,
    gpointer user_data)
{
    waveform_view_state_t *state =
        user_data;

    on_drag_update(
        gesture,
        offset_x,
        offset_y,
        user_data);

    state->drag_type = DRAG_NONE;

    GtkWidget *widget =
        gtk_event_controller_get_widget(
            GTK_EVENT_CONTROLLER(gesture));

    gtk_widget_set_cursor_from_name(
        widget, NULL);

    gtk_widget_queue_draw(widget);
}

static void on_pointer_motion(
    GtkEventControllerMotion *motion,
    double x,
    double y,
    gpointer user_data)
{
    waveform_view_state_t *state =
        user_data;

    GtkWidget *widget =
        gtk_event_controller_get_widget(
            GTK_EVENT_CONTROLLER(motion));

    state->pointer_known = true;
    state->pointer_x = x;
    state->pointer_y = y;

    const char *cursor = NULL;

    if (state->panning) {
        cursor = "grabbing";
    } else if (state->drag_type == DRAG_TRIGGER ||
        state->drag_type == DRAG_TIME_CURSOR) {

        cursor = "ew-resize";

    } else if (
          state->drag_type == DRAG_CHANNEL ||
          state->drag_type == DRAG_TRIGGER_LEVEL ||
          state->drag_type == DRAG_VOLTAGE_CURSOR) {

        cursor = "ns-resize";

    } else if (trigger_hit_test(
                   widget, state, x, y)) {

        cursor = "ew-resize";

    } else if (channel_hit_test(
                   widget, state, x, y) >= 0) {

        cursor = "ns-resize";
    } else if (trigger_level_hit_test(
               widget, state, x, y)) {

       cursor = "ns-resize";
    } else {
        waveform_drag_type_t type = cursor_hit_test(
            widget, state, x, y, NULL);

        if (type == DRAG_TIME_CURSOR)
            cursor = "ew-resize";
        else if (type == DRAG_VOLTAGE_CURSOR)
            cursor = "ns-resize";
    }

    gtk_widget_set_cursor_from_name(
        widget, cursor);
}


static void on_pointer_leave(
    GtkEventControllerMotion *motion,
    gpointer user_data)
{
    waveform_view_state_t *state =
        user_data;

    state->pointer_known = false;

    if (state->drag_type != DRAG_NONE || state->panning)
        return;

    GtkWidget *widget =
        gtk_event_controller_get_widget(
            GTK_EVENT_CONTROLLER(motion));

    gtk_widget_set_cursor_from_name(
        widget, NULL);
}

static void on_drag_cancel(
    GtkGesture *gesture,
    GdkEventSequence *sequence,
    gpointer user_data)
{
    (void)sequence;

    waveform_view_state_t *state =
        user_data;

    state->drag_type = DRAG_NONE;

    GtkWidget *widget =
        gtk_event_controller_get_widget(
            GTK_EVENT_CONTROLLER(gesture));

    gtk_widget_set_cursor_from_name(
        widget, NULL);

    gtk_widget_queue_draw(widget);
}

static bool point_in_plot(GtkWidget *widget, double x, double y)
{
    return isfinite(x) && isfinite(y) &&
        x >= DISPLAY_MARGIN && y >= DISPLAY_MARGIN &&
        x <= gtk_widget_get_width(widget) - DISPLAY_MARGIN &&
        y <= gtk_widget_get_height(widget) - DISPLAY_MARGIN &&
        gtk_widget_get_width(widget) > 2.0 * DISPLAY_MARGIN &&
        gtk_widget_get_height(widget) > 2.0 * DISPLAY_MARGIN;
}

static gboolean on_zoom_scroll(
    GtkEventControllerScroll *scroll, double dx, double dy, gpointer user_data)
{
    (void)dx;
    waveform_view_state_t *state = user_data;
    GtkWidget *widget = gtk_event_controller_get_widget(
        GTK_EVENT_CONTROLLER(scroll));

    if (!state->zoom_allowed || !state->zoom.available ||
        state->panning || state->drag_type != DRAG_NONE ||
        !state->pointer_known || !isfinite(dy) || dy == 0.0 ||
        !point_in_plot(widget, state->pointer_x, state->pointer_y))
        return FALSE;

    const double width = gtk_widget_get_width(widget) - 2.0 * DISPLAY_MARGIN;
    const double anchor = (state->pointer_x - DISPLAY_MARGIN) / width;
    const double magnification = pow(1.5, -CLAMP(dy, -8.0, 8.0));

    if (waveform_zoom_at(&state->zoom, anchor, magnification))
        gtk_widget_queue_draw(widget);

    /* Consume wheel events over the plot even at either zoom limit. */
    return TRUE;
}

static void on_pan_begin(
    GtkGestureDrag *gesture, double x, double y, gpointer user_data)
{
    waveform_view_state_t *state = user_data;
    GtkWidget *widget = gtk_event_controller_get_widget(
        GTK_EVENT_CONTROLLER(gesture));

    state->panning = false;

    if (!state->zoom_allowed || !state->zoom.available ||
        state->drag_type != DRAG_NONE || !point_in_plot(widget, x, y)) {
        gtk_gesture_set_state(GTK_GESTURE(gesture), GTK_EVENT_SEQUENCE_DENIED);
        return;
    }

    state->panning = true;
    state->pan_moved = false;
    state->pan_start_div = state->zoom.start_div;
    state->pan_width = gtk_widget_get_width(widget) - 2.0 * DISPLAY_MARGIN;

    /* Wait for movement before claiming, so a middle double-click
     * can be recognized by the grouped click gesture.
     */
}

static void on_pan_update(
    GtkGestureDrag *gesture, double dx, double dy, gpointer user_data)
{
    (void)dy;
    waveform_view_state_t *state = user_data;

    if (!state->panning || !state->zoom_allowed ||
        !isfinite(dx) || state->pan_width <= 0.0)
        return;

    GtkWidget *widget = gtk_event_controller_get_widget(
        GTK_EVENT_CONTROLLER(gesture));

    if (!state->pan_moved) {
        if (fabs(dx) < 2.0)
            return;
        state->pan_moved = true;
        gtk_gesture_set_state(GTK_GESTURE(gesture), GTK_EVENT_SEQUENCE_CLAIMED);
        gtk_widget_set_cursor_from_name(widget, "grabbing");
    }

    if (waveform_zoom_pan(&state->zoom, state->pan_start_div,
            dx / state->pan_width))
        gtk_widget_queue_draw(widget);
}

static void on_pan_end(
    GtkGestureDrag *gesture, double dx, double dy, gpointer user_data)
{
    waveform_view_state_t *state = user_data;

    if (!state->panning)
        return;

    on_pan_update(gesture, dx, dy, user_data);
    state->panning = false;
    gtk_widget_set_cursor_from_name(gtk_event_controller_get_widget(
        GTK_EVENT_CONTROLLER(gesture)), NULL);
}

static void on_pan_cancel(
    GtkGesture *gesture, GdkEventSequence *sequence, gpointer user_data)
{
    (void)sequence;
    waveform_view_state_t *state = user_data;
    state->panning = false;
    gtk_widget_set_cursor_from_name(gtk_event_controller_get_widget(
        GTK_EVENT_CONTROLLER(gesture)), NULL);
}

static void on_middle_released(
    GtkGestureClick *gesture, int n_press, double x, double y, gpointer user_data)
{
    waveform_view_state_t *state = user_data;
    GtkWidget *widget = gtk_event_controller_get_widget(
        GTK_EVENT_CONTROLLER(gesture));

    if (n_press != 2 || !state->zoom_allowed ||
        state->drag_type != DRAG_NONE || !point_in_plot(widget, x, y))
        return;

    state->panning = false;
    waveform_zoom_reset(&state->zoom);
    gtk_widget_set_cursor_from_name(widget, NULL);
    gtk_widget_queue_draw(widget);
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
    const waveform_zoom_t *zoom,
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

    const double original_div = position + time / display->seconds_per_div;

    return area->x + waveform_zoom_to_view(zoom, original_div) *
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

static void draw_trigger_level_marker(
    cairo_t *cr,
    const plot_area_t *area,
    const waveform_view_state_t *state)
{
    unsigned ch = state->trigger_channel;

    if (!state->trigger_level_enabled || ch >= WAVEFORM_MAX_CHANNELS)
        return;

    const waveform_channel_display_t *cfg =
        &state->display.channels[ch];

    if (!cfg->visible ||
        !isfinite(cfg->volts_per_div) ||
        cfg->volts_per_div <= 0.0)
        return;

    double y = voltage_to_y(
        area,
        cfg,
        state->trigger_level_volts);

    if (!isfinite(y))
        return;

    y = CLAMP(
          y,
          area->y,
          area->y + area->height);

    double x = area->x + area->width;

    cairo_set_source_rgb(
        cr,
        channel_colors[ch][0],
        channel_colors[ch][1],
        channel_colors[ch][2]);

    cairo_move_to(cr, x, y);

    cairo_line_to(
        cr, x + 8.0, y - 5.0);

    cairo_line_to(
        cr, x + 8.0, y + 5.0);

    cairo_close_path(cr);

    cairo_fill(cr);

    if (state->drag_type == DRAG_TRIGGER_LEVEL) {

       cairo_save(cr);

       const double dashes[] = {5.0, 4.0};

       cairo_set_dash(cr, dashes, 2, 0.0);

       cairo_set_line_width(cr, 1.0);

       cairo_set_source_rgba(
             cr,
             channel_colors[ch][0],
             channel_colors[ch][1],
             channel_colors[ch][2],
             0.7);

       cairo_move_to(cr, area->x, y);
       cairo_line_to(cr, x, y);

       cairo_stroke(cr);

       cairo_restore(cr);
    }

    /* Trigger voltage readout. */

    char label[32];

    double voltage = waveform_probe_voltage(
        cfg, state->trigger_level_volts);

    if (fabs(voltage) < 1.0) {

       g_snprintf(
             label, sizeof(label),
             "T %.1f mV",
             voltage * 1000.0);

    } else {

       g_snprintf(
             label, sizeof(label),
             "T %.3f V",
             voltage);
    }

    cairo_save(cr);

    cairo_select_font_face(
          cr,
          "Sans",
          CAIRO_FONT_SLANT_NORMAL,
          CAIRO_FONT_WEIGHT_NORMAL);

    cairo_set_font_size(cr, 12.0);

    cairo_text_extents_t extents;

    cairo_text_extents(cr, label, &extents);

    double text_x =
       x - extents.width -
       extents.x_bearing - 6.0;

    double text_y = y - 8.0;

    /* Keep text inside the plot. */

    if (text_y + extents.y_bearing < area->y)
       text_y = y + 18.0;

    /* Draw background for readability. */

    cairo_set_source_rgb(cr, 0.03, 0.05, 0.07);

    cairo_rectangle(
          cr,
          text_x + extents.x_bearing - 3.0,
          text_y + extents.y_bearing - 2.0,
          extents.width + 6.0,
          extents.height + 4.0);

    cairo_fill(cr);

    /* Draw voltage text. */

    cairo_set_source_rgb(
          cr,
          channel_colors[ch][0],
          channel_colors[ch][1],
          channel_colors[ch][2]);

    cairo_move_to(cr, text_x, text_y);

    cairo_show_text(cr, label);

    cairo_restore(cr);
}

static void draw_trigger_marker(
    cairo_t *cr,
    const plot_area_t *area,
    const waveform_view_state_t *state)
{
    if (!state->data.triggered)
        return;

    double position = waveform_zoom_to_view(&state->zoom,
        state->display.horizontal_position_div);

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

static void draw_math_trace(cairo_t *cr, const plot_area_t *area,
    const waveform_view_state_t *state)
{
    const waveform_math_result_t *result = &state->math_result;
    if (result->status != WAVEFORM_MATH_READY ||
        result->sample_count != state->data.sample_count)
        return;

    const double pixels_per_div = area->height / VERTICAL_DIVISIONS;
    const double center = area->y + area->height / 2.0;
    bool started = false;
    cairo_set_source_rgb(cr, math_color[0], math_color[1], math_color[2]);
    cairo_set_line_width(cr, 1.5);
    for (uint32_t i = 0; i < result->sample_count; ++i) {
        const double x = sample_to_x(area, &state->data, &state->display,
            &state->zoom, i);
        const double y = center - result->samples[i] / result->units_per_div *
            pixels_per_div;
        if (!isfinite(x) || !isfinite(y)) {
            started = false;
            continue;
        }
        if (!started) {
            cairo_move_to(cr, x, y);
            started = true;
        } else {
            cairo_line_to(cr, x, y);
        }
    }
    cairo_stroke(cr);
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
                area, data, display, &state->zoom, i);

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

    draw_math_trace(cr, area, state);
    cairo_restore(cr);
}

/* Label centers stay inside the plot, even at the extreme positions.
 * The short dark backing keeps labels readable over waveform traces.
 */
static void draw_cursor_label(
    cairo_t *cr, const plot_area_t *area,
    double x, double y, const char *label, const double color[3])
{
    cairo_text_extents_t extents;
    cairo_text_extents(cr, label, &extents);

    const double half_width = extents.width / 2.0 + 3.0;
    const double half_height = extents.height / 2.0 + 3.0;

    if (area->width < 2.0 * half_width ||
        area->height < 2.0 * half_height)
        return;

    x = CLAMP(x, area->x + half_width,
              area->x + area->width - half_width);
    y = CLAMP(y, area->y + half_height,
              area->y + area->height - half_height);

    cairo_set_source_rgb(cr, 0.03, 0.05, 0.07);
    cairo_rectangle(cr, x - half_width, y - half_height,
                    2.0 * half_width, 2.0 * half_height);
    cairo_fill(cr);

    cairo_set_source_rgb(cr, color[0], color[1], color[2]);
    cairo_move_to(cr, x - extents.width / 2.0 - extents.x_bearing,
                    y - extents.height / 2.0 - extents.y_bearing);
    cairo_show_text(cr, label);
}

static const double cursor_time_color[] = {0.85, 0.9, 1.0};

static void draw_cursors(
    cairo_t *cr, const plot_area_t *area,
    const waveform_view_state_t *state)
{
    if (!state->cursors.time_enabled &&
        !voltage_cursors_visible(state))
        return;

    static const char * const time_labels[] = {"T1", "T2"};
    static const char * const voltage_labels[] = {"V1", "V2"};
    static const double dashes[] = {4.0, 4.0};
    const bool voltage_visible = voltage_cursors_visible(state);

    cairo_save(cr);
    cairo_rectangle(cr, area->x, area->y, area->width, area->height);
    cairo_clip(cr);
    cairo_set_line_width(cr, 1.0);
    cairo_set_dash(cr, dashes, 2, 0.0);

    /* Draw all lines before their labels. */
    for (unsigned i = 0; i < WAVEFORM_CURSOR_COUNT; ++i) {
        if (state->cursors.time_enabled) {
            double x = time_cursor_x(area, state->cursors.time_div[i]);
            cairo_set_source_rgb(cr,
                cursor_time_color[0], cursor_time_color[1], cursor_time_color[2]);
            cairo_move_to(cr, x, area->y);
            cairo_line_to(cr, x, area->y + area->height);
            cairo_stroke(cr);
        }
        if (voltage_visible) {
            double y = voltage_cursor_y(area, state->cursors.voltage_div[i]);
            const double *color = channel_colors[state->cursors.voltage_channel];
            cairo_set_source_rgb(cr, color[0], color[1], color[2]);
            cairo_move_to(cr, area->x, y);
            cairo_line_to(cr, area->x + area->width, y);
            cairo_stroke(cr);
        }
    }

    cairo_set_dash(cr, NULL, 0, 0.0);
    cairo_select_font_face(cr, "Sans",
        CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
    cairo_set_font_size(cr, 11.0);

    for (unsigned i = 0; i < WAVEFORM_CURSOR_COUNT; ++i) {
        if (state->cursors.time_enabled) {
            double x = time_cursor_x(area, state->cursors.time_div[i]);
            /* Stagger labels so coincident cursors remain identifiable. */
            draw_cursor_label(cr, area, x,
                area->y + area->height - 10.0 - 16.0 * i,
                time_labels[i], cursor_time_color);
        }
        if (voltage_visible) {
            double y = voltage_cursor_y(area, state->cursors.voltage_div[i]);
            draw_cursor_label(cr, area, area->x + 32.0 + 24.0 * i, y,
                voltage_labels[i],
                channel_colors[state->cursors.voltage_channel]);
        }
    }

    cairo_restore(cr);
}

/* A small paint-only overlay. It does not take grid divisions or
 * receive mouse events; dragging still uses the plot's hit tests.
 * Each quantity has a stable minimum cell width and wraps when needed.
 */
typedef struct {
    const char *label;
    const char *width_example;
    double value;
    measurement_unit_t unit;
    bool valid;
} cursor_readout_t;

static double draw_cursor_readout_row(
    cairo_t *cr, const plot_area_t *area,
    double top, const cursor_readout_t *fields, unsigned count,
    const double color[3])
{
    const double padding = 5.0;
    const double left = area->x + padding;
    const double right = area->x + area->width - padding;
    const double bottom = area->y + area->height - padding;
    const double height = 19.0;
    const double gap = 2.0;
    double x = left;

    for (unsigned i = 0; i < count; ++i) {
        char value[40];
        char text[80];
        format_measurement(value, sizeof(value),
            fields[i].valid ? fields[i].value : NAN, fields[i].unit);
        g_snprintf(text, sizeof(text), "%s %s", fields[i].label, value);

        cairo_text_extents_t extents, example;
        cairo_text_extents(cr, text, &extents);
        cairo_text_extents(cr, fields[i].width_example, &example);

        const double actual_width = extents.width + 2.0 * padding;
        double cell_width = fmax(actual_width,
            example.width + 2.0 * padding);

        /* On a very narrow plot, prefer fitting the actual text. */
        cell_width = fmin(cell_width, right - left);

        if (cell_width < actual_width)
            continue;

        if (x + cell_width > right && x > left) {
            x = left;
            top += height + gap;
        }

        if (top + height > bottom)
            return top;

        cairo_set_source_rgba(cr, 0.03, 0.05, 0.07, 0.94);
        cairo_rectangle(cr, x, top, cell_width, height);
        cairo_fill(cr);

        cairo_set_source_rgb(cr, color[0], color[1], color[2]);
        cairo_move_to(cr,
            x + padding - extents.x_bearing,
            top + (height - extents.height) / 2.0 - extents.y_bearing);
        cairo_show_text(cr, text);

        x += cell_width + gap;
    }

    return top + height + gap;
}

static bool measure_view_cursors(
    const waveform_view_state_t *state, waveform_cursor_measurements_t *result)
{
    if (!waveform_zoom_active(&state->zoom))
        return waveform_cursors_measure(&state->cursors, &state->display,
            state->data.triggered, result);

    waveform_display_t effective = state->display;
    effective.seconds_per_div = waveform_zoom_seconds_per_div(
        &state->zoom, effective.seconds_per_div);

    const double original_origin = state->data.triggered
        ? state->display.horizontal_position_div : 0.0;

    const double visible_origin = waveform_zoom_to_view(
        &state->zoom, original_origin);

    return waveform_cursors_measure_at_origin(
        &state->cursors, &effective, visible_origin, result);
}

static void draw_math_readout(cairo_t *cr, const plot_area_t *area,
    double top, const waveform_view_state_t *state)
{
    if (!state->math_config.enabled)
        return;

    const waveform_math_result_t *r = &state->math_result;
    const waveform_math_config_t *c = &state->math_config;
    static const char *const operators[] = {"−", "+", "×"};
    char text[96], scale[40];
    if (r->status == WAVEFORM_MATH_READY) {
        if (c->operation == WAVEFORM_MATH_MULTIPLY)
            g_snprintf(scale, sizeof scale, "%.4g V²", r->units_per_div);
        else
            format_measurement(scale, sizeof scale, r->units_per_div, UNIT_VOLTS);
        g_snprintf(text, sizeof text, "M: CH%u %s CH%u   %s/div",
            c->source_a + 1, operators[c->operation], c->source_b + 1, scale);
    } else if (r->status == WAVEFORM_MATH_SOURCE_DISABLED) {
        g_snprintf(text, sizeof text, "M: enable CH%u and CH%u",
            c->source_a + 1, c->source_b + 1);
    } else if (r->status == WAVEFORM_MATH_NO_DATA) {
        g_snprintf(text, sizeof text, "M: waiting for source data");
    } else {
        g_snprintf(text, sizeof text, "M: invalid source data");
    }

    cairo_text_extents_t extents;
    cairo_text_extents(cr, text, &extents);
    if (extents.width + 20.0 > area->width && r->status == WAVEFORM_MATH_READY) {
        g_snprintf(text, sizeof text, "M: %s/div", scale);
        cairo_text_extents(cr, text, &extents);
    }
    if (extents.width + 20.0 > area->width ||
        top + 19.0 > area->y + area->height)
        return;

    const double x = area->x + 5.0;
    cairo_set_source_rgba(cr, 0.03, 0.05, 0.07, 0.94);
    cairo_rectangle(cr, x, top, extents.width + 10.0, 19.0);
    cairo_fill(cr);
    cairo_set_source_rgb(cr, math_color[0], math_color[1], math_color[2]);
    cairo_move_to(cr, x + 5.0 - extents.x_bearing,
        top + (19.0 - extents.height) / 2.0 - extents.y_bearing);
    cairo_show_text(cr, text);
}

static void draw_cursor_readouts(
    cairo_t *cr, const plot_area_t *area,
    const waveform_view_state_t *state)
{
    const bool show_time = state->cursors.time_enabled;
    const bool show_voltage = voltage_cursors_visible(state);

    if (!show_time && !show_voltage && !state->math_config.enabled)
        return;

    waveform_cursor_measurements_t result;
    if (!measure_view_cursors(state, &result))
        return;

    cairo_save(cr);
    cairo_rectangle(cr, area->x, area->y, area->width, area->height);
    cairo_clip(cr);
    cairo_select_font_face(cr, "Monospace",
        CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
    cairo_set_font_size(cr, 12.0);

    double top = area->y + 5.0;

    if (show_time) {
        const cursor_readout_t fields[] = {
            {"T1", "T1 -999.9 µs", result.time_s[0],
                UNIT_SECONDS, result.time_valid},
            {"T2", "T2 -999.9 µs", result.time_s[1],
                UNIT_SECONDS, result.time_valid},
            {"ΔT", "ΔT -999.9 µs", result.delta_time_s,
                UNIT_SECONDS, result.time_valid},
            {"1/|ΔT|", "1/|ΔT| 999.9 MHz", result.frequency_hz,
                UNIT_HERTZ, result.frequency_valid}
        };

        top = draw_cursor_readout_row(cr, area, top,
            fields, G_N_ELEMENTS(fields), cursor_time_color);
    }

    if (show_voltage) {
        const unsigned ch = state->cursors.voltage_channel;
        char channel_label[16];
        g_snprintf(channel_label, sizeof(channel_label), "CH%u V1", ch + 1);

        const cursor_readout_t fields[] = {
            {channel_label, "CH4 V1 -999.9 mV", result.voltage_v[0],
                UNIT_VOLTS, result.voltage_valid},
            {"V2", "V2 -999.9 mV", result.voltage_v[1],
                UNIT_VOLTS, result.voltage_valid},
            {"ΔV", "ΔV -999.9 mV", result.delta_voltage_v,
                UNIT_VOLTS, result.voltage_valid}
        };

        top = draw_cursor_readout_row(cr, area, top,
            fields, G_N_ELEMENTS(fields), channel_colors[ch]);
    }

    draw_math_readout(cr, area, top, state);
    cairo_restore(cr);
}

static void draw_zoom_readout(
    cairo_t *cr, const plot_area_t *area, const waveform_view_state_t *state)
{
    if (!waveform_zoom_active(&state->zoom))
        return;

    char value[40], label[96];
    format_measurement(value, sizeof(value),
        waveform_zoom_seconds_per_div(&state->zoom,
            state->display.seconds_per_div), UNIT_SECONDS);

    g_snprintf(label, sizeof(label), "Zoom ×%.3g   %s/div",
        HORIZONTAL_DIVISIONS / state->zoom.span_div, value);

    cairo_save(cr);
    cairo_select_font_face(cr, "Monospace",
        CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
    cairo_set_font_size(cr, 12.0);

    cairo_text_extents_t extents;
    cairo_text_extents(cr, label, &extents);

    if (extents.width + 12.0 <= area->width && area->height >= 22.0) {
        double x = area->x + area->width - extents.width - 10.0;
        double y = area->y + area->height - 10.0;

        cairo_set_source_rgba(cr, 0.03, 0.05, 0.07, 0.94);
        cairo_rectangle(cr, x - 4.0, y - extents.height - 3.0,
            extents.width + 8.0, extents.height + 6.0);
        cairo_fill(cr);
        cairo_set_source_rgb(cr, 0.85, 0.9, 1.0);
        cairo_move_to(cr, x - extents.x_bearing,
            y - extents.height - extents.y_bearing);
        cairo_show_text(cr, label);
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

    draw_zoom_readout(cr, &area, state);
    draw_cursors(cr, &area, state);
    draw_cursor_readouts(cr, &area, state);

    draw_zero_markers(cr, &area, state);

    draw_trigger_marker(cr, &area, state);

    draw_trigger_level_marker(cr, &area, state);
}

GtkWidget *waveform_view_new(void)
{
    GtkWidget *widget =
        gtk_drawing_area_new();

    waveform_view_state_t *state =
        g_new0(waveform_view_state_t, 1);

    state->trigger_level_enabled = true;
    waveform_data_init(&state->data);
    waveform_math_config_init(&state->math_config);

    waveform_display_init(&state->display);
    waveform_cursors_init(&state->cursors);
    waveform_zoom_configure(&state->zoom, &state->data, &state->display);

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

    /* Trigger marker dragging. */

    GtkGesture *drag =
       gtk_gesture_drag_new();

    gtk_gesture_single_set_button(
          GTK_GESTURE_SINGLE(drag),
          GDK_BUTTON_PRIMARY);

    g_signal_connect(
          drag,
          "drag-begin",
          G_CALLBACK(on_drag_begin),
          state);

    g_signal_connect(
          drag,
          "drag-update",
          G_CALLBACK(on_drag_update),
          state);

    g_signal_connect(
          drag,
          "drag-end",
          G_CALLBACK(on_drag_end),
          state);

    gtk_widget_add_controller(
          widget,
          GTK_EVENT_CONTROLLER(drag));

    /* Independent software zoom and middle-button navigation. */
    GtkEventController *scroll = gtk_event_controller_scroll_new(
        GTK_EVENT_CONTROLLER_SCROLL_VERTICAL |
        GTK_EVENT_CONTROLLER_SCROLL_DISCRETE);
    g_signal_connect(scroll, "scroll", G_CALLBACK(on_zoom_scroll), state);
    gtk_widget_add_controller(widget, scroll);

    GtkGesture *pan = gtk_gesture_drag_new();
    gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(pan), GDK_BUTTON_MIDDLE);
    g_signal_connect(pan, "drag-begin", G_CALLBACK(on_pan_begin), state);
    g_signal_connect(pan, "drag-update", G_CALLBACK(on_pan_update), state);
    g_signal_connect(pan, "drag-end", G_CALLBACK(on_pan_end), state);
    g_signal_connect(pan, "cancel", G_CALLBACK(on_pan_cancel), state);
    gtk_widget_add_controller(widget, GTK_EVENT_CONTROLLER(pan));

    GtkGesture *reset = gtk_gesture_click_new();
    gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(reset), GDK_BUTTON_MIDDLE);
    g_signal_connect(reset, "released", G_CALLBACK(on_middle_released), state);
    gtk_widget_add_controller(widget, GTK_EVENT_CONTROLLER(reset));
    gtk_gesture_group(pan, reset);

    /* Mouse cursor management. */

    GtkEventController *motion =
       gtk_event_controller_motion_new();

    g_signal_connect(motion, "enter", G_CALLBACK(on_pointer_motion), state);

    g_signal_connect(
          motion,
          "motion",
          G_CALLBACK(on_pointer_motion),
          state);

    g_signal_connect(
          motion,
          "leave",
          G_CALLBACK(on_pointer_leave),
          state);

    g_signal_connect(
          drag,
          "cancel",
          G_CALLBACK(on_drag_cancel),
          state);

    gtk_widget_add_controller(
          widget,
          motion);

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
    update_math(state);
    if (state->panning)
        gtk_widget_set_cursor_from_name(widget, NULL);
    state->panning = false;
    waveform_zoom_configure(&state->zoom, &state->data, &state->display);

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

    bool horizontal_changed =
        state->display.seconds_per_div != display->seconds_per_div ||
        state->display.horizontal_position_div != display->horizontal_position_div;

    state->display = *display;
    update_math(state);

    if (horizontal_changed) {
        if (state->panning)
            gtk_widget_set_cursor_from_name(widget, NULL);
        state->panning = false;
        waveform_zoom_configure(&state->zoom, &state->data, &state->display);
    }

    gtk_widget_queue_draw(widget);
}

void waveform_view_set_position_callback(
    GtkWidget *widget,
    waveform_position_callback_t callback,
    void *user_data)
{
    waveform_view_state_t *state =
        g_object_get_data(
            G_OBJECT(widget),
            "waveform-view-state");

    if (!state)
        return;

    state->position_callback = callback;
    state->position_callback_data = user_data;
}

void waveform_view_set_vertical_callback(
    GtkWidget *widget,
    waveform_vertical_callback_t callback,
    void *user_data)
{
    waveform_view_state_t *state =
        g_object_get_data(
            G_OBJECT(widget),
            "waveform-view-state");

    if (!state)
        return;

    state->vertical_callback = callback;
    state->vertical_callback_data = user_data;
}

void waveform_view_set_trigger_level_enabled(GtkWidget *widget, bool enabled)
{
    waveform_view_state_t *state = get_state(widget);
    if (!state)
        return;

    state->trigger_level_enabled = enabled;
    if (!enabled && state->drag_type == DRAG_TRIGGER_LEVEL) {
        state->drag_type = DRAG_NONE;
        gtk_widget_set_cursor_from_name(widget, NULL);
    }
    gtk_widget_queue_draw(widget);
}

void waveform_view_set_trigger_level(
    GtkWidget *widget,
    unsigned channel,
    double voltage)
{
    waveform_view_state_t *state =
        get_state(widget);

    if (!state ||
        channel >= WAVEFORM_MAX_CHANNELS ||
        !isfinite(voltage))
        return;

    state->trigger_channel = channel;
    state->trigger_level_volts = voltage;

    gtk_widget_queue_draw(widget);
}

void waveform_view_set_trigger_level_callback(
    GtkWidget *widget,
    waveform_trigger_level_callback_t callback,
    void *user_data)
{
    waveform_view_state_t *state =
        get_state(widget);

    if (!state)
        return;

    state->trigger_level_callback = callback;

    state->trigger_level_callback_data =
        user_data;
}



void waveform_view_set_cursor_modes(
    GtkWidget *widget, bool time_enabled, bool voltage_enabled)
{
    waveform_view_state_t *state = get_state(widget);
    if (!state)
        return;

    state->cursors.time_enabled = time_enabled;
    state->cursors.voltage_enabled = voltage_enabled;

    if ((state->drag_type == DRAG_TIME_CURSOR && !time_enabled) ||
        (state->drag_type == DRAG_VOLTAGE_CURSOR && !voltage_enabled)) {
        state->drag_type = DRAG_NONE;
        gtk_widget_set_cursor_from_name(widget, NULL);
    }

    gtk_widget_queue_draw(widget);
}

bool waveform_view_set_cursor_channel(GtkWidget *widget, unsigned channel)
{
    waveform_view_state_t *state = get_state(widget);
    if (!state || !waveform_cursors_set_channel(&state->cursors, channel))
        return false;

    gtk_widget_queue_draw(widget);
    return true;
}

bool waveform_view_get_cursor_measurements(
    GtkWidget *widget, waveform_cursor_measurements_t *result)
{
    waveform_view_state_t *state = get_state(widget);
    return state && measure_view_cursors(state, result);
}


void waveform_view_set_zoom_allowed(GtkWidget *widget, bool allowed)
{
    waveform_view_state_t *state = get_state(widget);
    if (!state || state->zoom_allowed == allowed)
        return;

    state->zoom_allowed = allowed;

    if (!allowed) {
        state->panning = false;
        waveform_zoom_reset(&state->zoom);
        gtk_widget_set_cursor_from_name(widget, NULL);
        gtk_widget_queue_draw(widget);
    }
}


bool waveform_view_set_cursors(GtkWidget *widget, const waveform_cursors_t *cursors)
{
    waveform_view_state_t *state = get_state(widget);
    if (!state || !cursors)
        return false;

    waveform_cursors_t candidate = *cursors;
    if (!waveform_cursors_set_channel(&candidate, cursors->voltage_channel))
        return false;

    for (unsigned i = 0; i < WAVEFORM_CURSOR_COUNT; ++i)
        if (!waveform_cursors_set_time(&candidate, i, cursors->time_div[i]) ||
            !waveform_cursors_set_voltage(&candidate, i, cursors->voltage_div[i]))
            return false;

    state->cursors = candidate;
    if (state->drag_type == DRAG_TIME_CURSOR ||
        state->drag_type == DRAG_VOLTAGE_CURSOR) {
        state->drag_type = DRAG_NONE;
        gtk_widget_set_cursor_from_name(widget, NULL);
    }
    gtk_widget_queue_draw(widget);
    return true;
}

bool waveform_view_get_cursors(GtkWidget *widget, waveform_cursors_t *cursors)
{
    waveform_view_state_t *state = get_state(widget);
    if (!state || !cursors)
        return false;

    *cursors = state->cursors;
    return true;
}


bool waveform_view_set_math(GtkWidget *widget,
    const waveform_math_config_t *config)
{
    waveform_view_state_t *state = get_state(widget);
    if (!state || !waveform_math_config_valid(config))
        return false;

    state->math_config = *config;
    update_math(state);
    gtk_widget_queue_draw(widget);
    return true;
}
