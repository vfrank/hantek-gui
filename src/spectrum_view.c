#include "spectrum_view.h"
#include "spectrum_model.h"
#include "spectrum_axes.h"
#include "spectrum_markers.h"
#include "harmonics_panel.h"
#include "channel_palette.h"
#include "measurement_format.h"

#include <math.h>

typedef struct {
    GtkWidget *drawing;
    GtkWidget *harmonics_panel;
    GtkDropDown *channel;
    GtkDropDown *window;
    GtkDropDown *average;
    GtkWidget *average_reset;
    GtkWidget *hold_reset;
    GtkLabel *average_progress;
    GtkCheckButton *remove_dc;
    spectrum_model_t model;
    spectrum_axis_t axis;
    bool dbv;
    bool cursors_enabled, peak_enabled;
    spectrum_cursors_t cursors;
    int cursor_drag; /* -1 while not dragging. */
    double cursor_start_fraction, cursor_drag_width;

    bool pointer_known;
    double pointer_x, pointer_y;
    bool panning, pan_moved;
    double pan_start_bin, pan_width;
} spectrum_view_state_t;

#define PLOT_LEFT 82.0
#define PLOT_TOP 44.0
#define PLOT_RIGHT 18.0
#define PLOT_BOTTOM 48.0

static double plot_top(const spectrum_view_state_t *state, int width)
{
    return PLOT_TOP + (state->cursors_enabled ? (width < 440 ? 32 : 16) : 0) +
        (state->peak_enabled ? 16 : 0);
}

static bool point_in_plot(const spectrum_view_state_t *state,
    double x, double y)
{
    const int width = gtk_widget_get_width(state->drawing);
    const int height = gtk_widget_get_height(state->drawing);

    return width >= 180 && height >= 130 &&
        isfinite(x) && isfinite(y) &&
        x >= PLOT_LEFT && x <= width - PLOT_RIGHT &&
        y >= plot_top(state, width) && y <= height - PLOT_BOTTOM;
}

static void stop_pan(spectrum_view_state_t *state)
{
    state->panning = false;
    gtk_widget_set_cursor_from_name(state->drawing, NULL);
}

static void reset_span(spectrum_view_state_t *state)
{
    state->cursor_drag = -1;
    stop_pan(state);
    if (spectrum_axis_reset(&state->axis))
        gtk_widget_queue_draw(state->drawing);
}

static void on_full_clicked(GtkButton *button, gpointer user_data)
{
    (void)button;
    reset_span(user_data);
}

static void on_dbv_toggled(GtkCheckButton *button, gpointer user_data)
{
    spectrum_view_state_t *state = user_data;
    state->dbv = gtk_check_button_get_active(button);
    gtk_widget_queue_draw(state->drawing);
}

static void on_harmonics_toggled(GtkCheckButton *button, gpointer user_data)
{
    spectrum_view_state_t *state = user_data;
    harmonics_panel_set_open(state->harmonics_panel,
        gtk_check_button_get_active(button));
}

static const unsigned average_lengths[] = {0, 4, 16, 64};

static void on_average_reset(GtkButton *button, gpointer user_data)
{
    (void)button;
    spectrum_view_state_t *state = user_data;
    spectrum_model_reset_average(&state->model);
}

static void on_hold_toggled(GtkCheckButton *button, gpointer user_data)
{
    spectrum_view_state_t *state = user_data;
    const bool enabled = gtk_check_button_get_active(button);
    spectrum_model_set_max_hold(&state->model, enabled);
    gtk_widget_set_sensitive(state->hold_reset, enabled);
    gtk_widget_queue_draw(state->drawing);
}

static void on_hold_reset(GtkButton *button, gpointer user_data)
{
    (void)button;
    spectrum_view_state_t *state = user_data;
    spectrum_model_reset_hold(&state->model);
    gtk_widget_queue_draw(state->drawing);
}

static void on_spectrum_unmap(GtkWidget *widget, gpointer user_data)
{
    (void)widget;
    spectrum_view_state_t *state = user_data;
    spectrum_model_reset_average(&state->model);
}

static void update_average_progress(spectrum_view_state_t *state)
{
    const spectrum_average_t *avg = &state->model.average;
    if (avg->length) {
        char text[32];
        g_snprintf(text, sizeof text, "%u/%u", avg->count, avg->length);
        gtk_label_set_text(state->average_progress, text);
    }
    gtk_widget_set_visible(GTK_WIDGET(state->average_progress), avg->length != 0);
    gtk_widget_set_sensitive(state->average_reset, avg->length != 0);
}

static int cursor_hit_test(const spectrum_view_state_t *state,
    double x, double y)
{
    if (state->model.status != SPECTRUM_READY || !state->cursors_enabled ||
        !state->cursors.initialized || !point_in_plot(state, x, y))
        return -1;

    const double width = gtk_widget_get_width(state->drawing) -
        PLOT_LEFT - PLOT_RIGHT;
    double nearest = 8.0;
    int hit = -1;

    for (unsigned i = 0; i < SPECTRUM_CURSOR_COUNT; ++i) {
        double fraction;
        if (!spectrum_frequency_fraction(&state->axis,
                state->cursors.frequency_hz[i], &fraction))
            continue;

        const double distance = fabs(x - (PLOT_LEFT + fraction * width));
        /* Prefer F2 if the two cursors exactly overlap, so they can
         * always be separated again. */
        if (distance <= nearest) {
            nearest = distance;
            hit = (int)i;
        }
    }
    return hit;
}

static void on_cursors_toggled(GtkCheckButton *button, gpointer user_data)
{
    spectrum_view_state_t *state = user_data;
    state->cursors_enabled = gtk_check_button_get_active(button);
    state->cursor_drag = -1;
    stop_pan(state);

    if (state->cursors_enabled && state->model.status == SPECTRUM_READY)
        spectrum_cursors_ensure_visible(&state->cursors, &state->axis);

    gtk_widget_queue_draw(state->drawing);
}

static void on_peak_toggled(GtkCheckButton *button, gpointer user_data)
{
    spectrum_view_state_t *state = user_data;
    state->peak_enabled = gtk_check_button_get_active(button);
    gtk_widget_queue_draw(state->drawing);
}

static void on_cursor_begin(GtkGestureDrag *gesture,
    double x, double y, gpointer user_data)
{
    spectrum_view_state_t *state = user_data;
    const int hit = cursor_hit_test(state, x, y);
    double fraction;
    if (state->panning || hit < 0 ||
        !spectrum_frequency_fraction(&state->axis,
            state->cursors.frequency_hz[hit], &fraction)) {
        gtk_gesture_set_state(GTK_GESTURE(gesture), GTK_EVENT_SEQUENCE_DENIED);
        return;
    }

    state->cursor_drag = hit;
    state->cursor_start_fraction = fraction;
    state->cursor_drag_width = gtk_widget_get_width(state->drawing) -
        PLOT_LEFT - PLOT_RIGHT;
    gtk_gesture_set_state(GTK_GESTURE(gesture), GTK_EVENT_SEQUENCE_CLAIMED);
    gtk_widget_set_cursor_from_name(state->drawing, "ew-resize");
}

static void on_cursor_update(GtkGestureDrag *gesture,
    double dx, double dy, gpointer user_data)
{
    (void)gesture;
    (void)dy;
    spectrum_view_state_t *state = user_data;
    if (state->cursor_drag < 0 || !isfinite(dx) ||
        state->cursor_drag_width <= 0.0)
        return;

    if (spectrum_cursor_move(&state->cursors, &state->axis,
            (unsigned)state->cursor_drag,
            state->cursor_start_fraction + dx / state->cursor_drag_width))
        gtk_widget_queue_draw(state->drawing);
}

static void on_cursor_end(GtkGestureDrag *gesture,
    double dx, double dy, gpointer user_data)
{
    spectrum_view_state_t *state = user_data;
    if (state->cursor_drag >= 0)
        on_cursor_update(gesture, dx, dy, user_data);
    state->cursor_drag = -1;
    gtk_widget_set_cursor_from_name(state->drawing, NULL);
}

static void on_cursor_cancel(GtkGesture *gesture,
    GdkEventSequence *sequence, gpointer user_data)
{
    (void)gesture;
    (void)sequence;
    spectrum_view_state_t *state = user_data;
    state->cursor_drag = -1;
    gtk_widget_set_cursor_from_name(state->drawing, NULL);
}

static void on_pointer_motion(GtkEventControllerMotion *motion,
    double x, double y, gpointer user_data)
{
    (void)motion;
    spectrum_view_state_t *state = user_data;
    state->pointer_known = true;
    state->pointer_x = x;
    state->pointer_y = y;
    if (!state->panning)
        gtk_widget_set_cursor_from_name(state->drawing,
            state->cursor_drag >= 0 || cursor_hit_test(state, x, y) >= 0
                ? "ew-resize" : NULL);
}

static void on_pointer_leave(GtkEventControllerMotion *motion, gpointer user_data)
{
    (void)motion;
    spectrum_view_state_t *state = user_data;
    state->pointer_known = false;
    if (!state->panning && state->cursor_drag < 0)
        gtk_widget_set_cursor_from_name(state->drawing, NULL);
}

static gboolean on_zoom_scroll(GtkEventControllerScroll *scroll,
    double dx, double dy, gpointer user_data)
{
    (void)scroll;
    (void)dx;
    spectrum_view_state_t *state = user_data;

    if (state->model.status != SPECTRUM_READY || state->panning ||
        state->cursor_drag >= 0 || !state->pointer_known || !isfinite(dy) || dy == 0.0 ||
        !point_in_plot(state, state->pointer_x, state->pointer_y))
        return FALSE;

    const double width = gtk_widget_get_width(state->drawing) -
        PLOT_LEFT - PLOT_RIGHT;
    const double anchor = (state->pointer_x - PLOT_LEFT) / width;
    const double magnification = pow(1.5, -CLAMP(dy, -8.0, 8.0));

    if (spectrum_axis_zoom(&state->axis, anchor, magnification))
        gtk_widget_queue_draw(state->drawing);

    return TRUE;
}

static void on_pan_begin(GtkGestureDrag *gesture,
    double x, double y, gpointer user_data)
{
    spectrum_view_state_t *state = user_data;
    if (state->cursor_drag >= 0) {
        gtk_gesture_set_state(GTK_GESTURE(gesture), GTK_EVENT_SEQUENCE_DENIED);
        return;
    }
    stop_pan(state);

    if (state->model.status != SPECTRUM_READY ||
        !point_in_plot(state, x, y)) {
        gtk_gesture_set_state(GTK_GESTURE(gesture), GTK_EVENT_SEQUENCE_DENIED);
        return;
    }

    state->panning = true;
    state->pan_moved = false;
    state->pan_start_bin = state->axis.first_bin;
    state->pan_width = gtk_widget_get_width(state->drawing) -
        PLOT_LEFT - PLOT_RIGHT;
}

static void on_pan_update(GtkGestureDrag *gesture,
    double dx, double dy, gpointer user_data)
{
    (void)dy;
    spectrum_view_state_t *state = user_data;

    if (!state->panning || !spectrum_axis_zoomed(&state->axis) ||
        !isfinite(dx) || state->pan_width <= 0.0)
        return;

    if (!state->pan_moved) {
        if (fabs(dx) < 2.0)
            return;
        state->pan_moved = true;
        gtk_gesture_set_state(GTK_GESTURE(gesture), GTK_EVENT_SEQUENCE_CLAIMED);
        gtk_widget_set_cursor_from_name(state->drawing, "grabbing");
    }

    if (spectrum_axis_pan(&state->axis, state->pan_start_bin,
            dx / state->pan_width))
        gtk_widget_queue_draw(state->drawing);
}

static void on_pan_end(GtkGestureDrag *gesture,
    double dx, double dy, gpointer user_data)
{
    spectrum_view_state_t *state = user_data;
    if (state->panning)
        on_pan_update(gesture, dx, dy, user_data);
    stop_pan(state);
}

static void on_pan_cancel(GtkGesture *gesture,
    GdkEventSequence *sequence, gpointer user_data)
{
    (void)gesture;
    (void)sequence;
    stop_pan(user_data);
}

static void on_middle_released(GtkGestureClick *gesture,
    int n_press, double x, double y, gpointer user_data)
{
    (void)gesture;
    spectrum_view_state_t *state = user_data;
    if (n_press == 2 && state->model.status == SPECTRUM_READY &&
        state->cursor_drag < 0 && point_in_plot(state, x, y))
        reset_span(state);
}

typedef enum {
    TEXT_LEFT, TEXT_CENTER, TEXT_RIGHT
} text_alignment_t;

static void draw_text(cairo_t *cr, double x, double y,
    const char *text, text_alignment_t align)
{
    cairo_text_extents_t extents;
    cairo_text_extents(cr, text, &extents);

    if (align == TEXT_CENTER)
        x -= extents.width / 2.0 + extents.x_bearing;
    else if (align == TEXT_RIGHT)
        x -= extents.width + extents.x_bearing;
    else
        x -= extents.x_bearing;

    cairo_move_to(cr, x, y);
    cairo_show_text(cr, text);
}

/* Marker readouts need more digits than the four-digit grid labels:
 * high-frequency FFT bins can otherwise round to the same text.
 */
static void format_marker_frequency(char *buffer, size_t size, double hz)
{
    const char *unit = "Hz";
    double scale = 1.0;

    if (hz >= 1e9) {
        unit = "GHz"; scale = 1e9;
    } else if (hz >= 1e6) {
        unit = "MHz"; scale = 1e6;
    } else if (hz >= 1e3) {
        unit = "kHz"; scale = 1e3;
    }

    g_snprintf(buffer, size, "%.6g %s", hz / scale, unit);
}

static void draw_cursor_readout(cairo_t *cr, const spectrum_view_state_t *state,
    int width, double *line)
{
    if (!state->cursors_enabled || !state->cursors.initialized)
        return;

    char first[40], second[40], delta[40], text[160];
    format_marker_frequency(first, sizeof first, state->cursors.frequency_hz[0]);
    format_marker_frequency(second, sizeof second, state->cursors.frequency_hz[1]);
    format_marker_frequency(delta, sizeof delta, spectrum_cursor_delta_hz(&state->cursors));
    cairo_set_source_rgb(cr, 0.85, 0.88, 0.92);

    if (width < 440) {
        g_snprintf(text, sizeof text, "F1: %s    F2: %s", first, second);
        draw_text(cr, 12.0, *line, text, TEXT_LEFT);
        *line += 16.0;
        g_snprintf(text, sizeof text, "Δf: %s", delta);
    } else {
        g_snprintf(text, sizeof text, "F1: %s    F2: %s    Δf: %s",
            first, second, delta);
    }

    draw_text(cr, 12.0, *line, text, TEXT_LEFT);
    *line += 16.0;
}

static void draw_peak_readout(cairo_t *cr, const spectrum_view_state_t *state,
    const spectrum_peak_t *peak, bool found, double amplitude, double line)
{
    if (!state->peak_enabled)
        return;

    const double *color = channel_colors[state->model.channel];
    cairo_set_source_rgb(cr, color[0], color[1], color[2]);

    if (!found) {
        draw_text(cr, 12.0, line, "Peak: —", TEXT_LEFT);
        return;
    }

    char frequency[40], value[40], text[128];
    format_marker_frequency(frequency, sizeof frequency, peak->frequency_hz);
    if (state->dbv)
        g_snprintf(value, sizeof value, "%.2f dBV", amplitude);
    else
        format_measurement(value, sizeof value, amplitude, UNIT_VOLTS);

    g_snprintf(text, sizeof text, "Peak: %s%s    %s%s",
        peak->interpolated ? "≈ " : "", frequency,
        value, state->dbv ? "" : " pk");
    draw_text(cr, 12.0, line, text, TEXT_LEFT);
}

static void draw_frequency_cursors(cairo_t *cr, const spectrum_view_state_t *state,
    double left, double top, double width, double bottom)
{
    if (!state->cursors_enabled || !state->cursors.initialized)
        return;

    for (unsigned i = 0; i < SPECTRUM_CURSOR_COUNT; ++i) {
        double fraction;
        if (!spectrum_frequency_fraction(&state->axis,
                state->cursors.frequency_hz[i], &fraction))
            continue;

        const double x = left + width * fraction;
        cairo_set_source_rgb(cr, 0.85, 0.88, 0.92);
        cairo_set_line_width(cr, 1.0);
        const double dash[] = {4.0, 4.0};
        cairo_set_dash(cr, dash, 2, 0.0);
        cairo_move_to(cr, x, top);
        cairo_line_to(cr, x, bottom);
        cairo_stroke(cr);
        cairo_set_dash(cr, NULL, 0, 0.0);
        /* Offset labels in opposite directions at coincident positions. */
        const bool right_label = (i == 0 && fraction < 0.93) ||
            (i == 1 && fraction < 0.07);
        draw_text(cr, x + (right_label ? 4.0 : -4.0),
            top + 13.0, i == 0 ? "F1" : "F2",
            right_label ? TEXT_LEFT : TEXT_RIGHT);
    }
}

static const char *status_text(spectrum_status_t status)
{
    switch (status) {
    case SPECTRUM_CHANNEL_DISABLED:
        return "Enable the selected channel";
    case SPECTRUM_NO_CHANNEL_DATA:
        return "No captured data for this channel";
    case SPECTRUM_INVALID_DATA:
        return "Invalid spectrum input";
    case SPECTRUM_WAITING:
    default:
        return "Waiting for acquisition";
    }
}

static void draw_spectrum_trace(cairo_t *cr,
    const spectrum_view_state_t *state, const waveform_spectrum_t *spectrum,
    uint32_t first, uint32_t last, double left, double bottom,
    double w, double h, double ymin, double ymax)
{
    for (uint32_t k = first; k <= last; ++k) {
        const double x = left + w *
            ((double)k - state->axis.first_bin) / state->axis.span_bins;
        const double value = spectrum_bin_value(spectrum, k,
            state->model.probe_factor, state->dbv);
        const double y = bottom - h * (fmax(ymin, value) - ymin) /
            (ymax - ymin);
        if (k == first)
            cairo_move_to(cr, x, y);
        else
            cairo_line_to(cr, x, y);
    }
    cairo_stroke(cr);
}

static void on_draw(
    GtkDrawingArea *drawing, cairo_t *cr, int width, int height,
    gpointer user_data)
{
    (void)drawing;
    const spectrum_view_state_t *state = user_data;
    const spectrum_model_t *model = &state->model;

    cairo_set_source_rgb(cr, 0.03, 0.05, 0.07);
    cairo_paint(cr);
    cairo_select_font_face(cr, "Sans",
        CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
    cairo_set_font_size(cr, 12.0);
    cairo_set_source_rgb(cr, 0.75, 0.79, 0.83);

    if (width < 180 || height < 130)
        return;

    if (model->status != SPECTRUM_READY) {
        draw_text(cr, width / 2.0, height / 2.0,
            status_text(model->status), TEXT_CENTER);
        return;
    }

    const waveform_spectrum_t *spectrum = &model->spectrum;
    double ymin, ymax;
    uint32_t first, last;
    if (!spectrum_amplitude_bounds(&state->axis, spectrum,
            model->probe_factor, state->dbv, &ymin, &ymax) ||
        !spectrum_axis_bins(&state->axis, &first, &last))
        return;

    /* Both traces share the grid and units. Include held peaks in the
     * automatic vertical scale so transient peaks remain visible. */
    bool show_hold = model->max_hold_enabled && model->hold.valid;
    if (show_hold) {
        double hold_min, hold_max;
        show_hold = spectrum_amplitude_bounds(&state->axis,
            &model->hold.spectrum, model->probe_factor, state->dbv,
            &hold_min, &hold_max);
        if (show_hold && hold_max > ymax) {
            ymin = hold_min;
            ymax = hold_max;
        }
    }

    const double left = PLOT_LEFT, top = plot_top(state, width);
    const double right = width - PLOT_RIGHT, bottom = height - PLOT_BOTTOM;
    const double w = right - left, h = bottom - top;
    if (h < 28.0)
        return;

    spectrum_peak_t peak = {0};
    bool found_peak = state->peak_enabled &&
        spectrum_find_peak(spectrum, &state->axis, &peak);
    double peak_value = found_peak ? spectrum_peak_value(spectrum, &peak,
        model->probe_factor, state->dbv) : NAN;
    if (!isfinite(peak_value))
        found_peak = false;

    /* A fitted peak may be above its discrete center bin. */
    if (found_peak && peak_value > ymax) {
        if (state->dbv) {
            const double span = ymax - ymin;
            ymax = 10.0 * ceil((peak_value + 1.0) / 10.0);
            ymin = ymax - span;
        } else {
            ymax = spectrum_voltage_max(peak_value);
        }
    }
    const unsigned xdiv = w >= 800 ? 8u : w >= 500 ? 5u :
        w >= 330 ? 3u : w >= 220 ? 2u : 1u;
    const unsigned ydiv = state->dbv ? 5u : 4u;
    char label[64], spacing[48];

    draw_text(cr, left, 17.0, state->dbv
        ? "Amplitude (dBV RMS)" : "Amplitude (V peak)", TEXT_LEFT);
    format_measurement(spacing, sizeof spacing, spectrum->bin_width_hz, UNIT_HERTZ);
    g_snprintf(label, sizeof label, "Bin spacing: %s", spacing);
    draw_text(cr, left, 34.0, label, TEXT_LEFT);

    if (w >= 350) {
        if (spectrum_axis_zoomed(&state->axis)) {
            format_measurement(spacing, sizeof spacing,
                state->axis.span_bins * spectrum->bin_width_hz, UNIT_HERTZ);
            g_snprintf(label, sizeof label, "Span: %s", spacing);
        } else {
            g_snprintf(label, sizeof label, "%u samples / %u FFT",
                (unsigned)spectrum->sample_count, (unsigned)spectrum->fft_size);
        }
        draw_text(cr, right, 34.0, label, TEXT_RIGHT);
    }

    double line = 50.0;
    draw_cursor_readout(cr, state, width, &line);
    draw_peak_readout(cr, state, &peak, found_peak, peak_value, line);

    cairo_set_line_width(cr, 1.0);

    for (unsigned i = 0; i <= ydiv; ++i) {
        const double fraction = (double)i / ydiv;
        const double y = bottom - fraction * h;
        cairo_set_source_rgb(cr, 0.17, 0.21, 0.25);
        cairo_move_to(cr, left, y);
        cairo_line_to(cr, right, y);
        cairo_stroke(cr);

        cairo_set_source_rgb(cr, 0.75, 0.79, 0.83);
        const double value = ymin + fraction * (ymax - ymin);
        if (state->dbv)
            g_snprintf(label, sizeof label, "%.0f dBV", value);
        else
            format_measurement(label, sizeof label, value, UNIT_VOLTS);
        draw_text(cr, left - 7.0, y + 4.0, label, TEXT_RIGHT);
    }

    for (unsigned i = 0; i <= xdiv; ++i) {
        const double fraction = (double)i / xdiv;
        const double x = left + fraction * w;
        cairo_set_source_rgb(cr, 0.17, 0.21, 0.25);
        cairo_move_to(cr, x, top);
        cairo_line_to(cr, x, bottom);
        cairo_stroke(cr);

        cairo_set_source_rgb(cr, 0.75, 0.79, 0.83);
        const double frequency =
            (state->axis.first_bin + fraction * state->axis.span_bins) *
            spectrum->bin_width_hz;
        format_measurement(label, sizeof label, frequency, UNIT_HERTZ);
        draw_text(cr, x, bottom + 17.0, label,
            i == 0 ? TEXT_LEFT : i == xdiv ? TEXT_RIGHT : TEXT_CENTER);
    }

    draw_text(cr, (left + right) / 2.0, height - 8.0,
        "Frequency", TEXT_CENTER);

    cairo_save(cr);
    cairo_rectangle(cr, left, top, w, h);
    cairo_clip(cr);
    const double *color = channel_colors[model->channel];
    if (show_hold) {
        /* Draw history behind the brighter live/averaged trace. */
        cairo_set_source_rgb(cr, 0.48 * color[0], 0.48 * color[1],
            0.48 * color[2]);
        cairo_set_line_width(cr, 1.0);
        draw_spectrum_trace(cr, state, &model->hold.spectrum,
            first, last, left, bottom, w, h, ymin, ymax);
    }
    cairo_set_source_rgb(cr, color[0], color[1], color[2]);
    cairo_set_line_width(cr, 1.3);
    draw_spectrum_trace(cr, state, spectrum,
        first, last, left, bottom, w, h, ymin, ymax);

    if (found_peak) {
        double fraction;
        if (spectrum_frequency_fraction(&state->axis, peak.frequency_hz, &fraction)) {
            const double x = left + w * fraction;
            const double y = bottom - h * (fmax(ymin, peak_value) - ymin) /
                (ymax - ymin);
            /* Diamond centered at the fitted peak. */
            cairo_set_line_width(cr, 1.5);
            cairo_move_to(cr, x, y - 5.0);
            cairo_line_to(cr, x + 5.0, y);
            cairo_line_to(cr, x, y + 5.0);
            cairo_line_to(cr, x - 5.0, y);
            cairo_close_path(cr);
            cairo_stroke(cr);
        }
    }

    draw_frequency_cursors(cr, state, left, top, w, bottom);
    cairo_restore(cr);
}

GtkWidget *spectrum_view_new(void)
{
    static const char * const channels[] = {
        "CH1", "CH2", "CH3", "CH4", NULL
    };
    static const char * const windows[] = {
        "Rectangular", "Hann", "Blackman", NULL
    };

    static const char *const average_modes[] = {
        "Avg off", "Avg 4", "Avg 16", "Avg 64", NULL
    };
    _Static_assert(G_N_ELEMENTS(average_modes) == G_N_ELEMENTS(average_lengths) + 1,
        "Incorrect averaging mode labels");

    _Static_assert(G_N_ELEMENTS(channels) == WAVEFORM_MAX_CHANNELS + 1,
        "Incorrect spectrum channel labels");
    _Static_assert(G_N_ELEMENTS(windows) == WAVEFORM_WINDOW_COUNT + 1,
        "Incorrect spectrum window labels");

    GtkWidget *root = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    spectrum_view_state_t *state = g_new0(spectrum_view_state_t, 1);
    state->cursor_drag = -1;
    g_object_set_data_full(G_OBJECT(root), "spectrum-view-state", state, g_free);

    GtkWidget *toolbar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_widget_set_margin_start(toolbar, 6);
    gtk_widget_set_margin_end(toolbar, 6);
    gtk_widget_set_margin_top(toolbar, 4);
    gtk_widget_set_margin_bottom(toolbar, 4);
    gtk_box_append(GTK_BOX(root), toolbar);

    GtkWidget *navigation = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_widget_set_margin_start(navigation, 6);
    gtk_widget_set_margin_end(navigation, 6);
    gtk_widget_set_margin_bottom(navigation, 4);
    gtk_box_append(GTK_BOX(root), navigation);

    GtkWidget *channel = gtk_drop_down_new_from_strings(channels);
    GtkWidget *window = gtk_drop_down_new_from_strings(windows);
    GtkWidget *dc = gtk_check_button_new_with_label("Remove DC");
    GtkWidget *dbv = gtk_check_button_new_with_label("dBV");
    GtkWidget *full = gtk_button_new_with_label("Full");
    GtkWidget *cursors = gtk_check_button_new_with_label("Cursors");
    GtkWidget *peak = gtk_check_button_new_with_label("Peak");
    GtkWidget *harmonics = gtk_check_button_new_with_label("Harmonics");
    GtkWidget *max_hold = gtk_check_button_new_with_label("Max Hold");
    state->hold_reset = gtk_button_new_with_label("Reset hold");
    gtk_widget_set_sensitive(state->hold_reset, FALSE);
    gtk_widget_set_tooltip_text(max_hold,
        "Show maximum unaveraged FFT amplitudes since reset");
    gtk_widget_set_tooltip_text(state->hold_reset,
        "Restart Max Hold from the latest FFT; averaging is unchanged");

    GtkWidget *average = gtk_drop_down_new_from_strings(average_modes);
    state->average = GTK_DROP_DOWN(average);
    state->average_reset = gtk_button_new_with_label("Reset avg");
    state->average_progress = GTK_LABEL(gtk_label_new(""));
    gtk_label_set_width_chars(state->average_progress, 5);
    gtk_drop_down_set_selected(state->average, 0);
    gtk_widget_set_tooltip_text(average,
        "Rolling power average of the last N displayed FFT captures");
    gtk_widget_set_tooltip_text(state->average_reset,
        "Clear the average after changing the signal or input settings");
    gtk_widget_set_tooltip_text(GTK_WIDGET(state->average_progress),
        "Number of captures included in the rolling average");
    update_average_progress(state);
    g_signal_connect(state->average_reset, "clicked",
        G_CALLBACK(on_average_reset), state);
    g_signal_connect(root, "unmap", G_CALLBACK(on_spectrum_unmap), state);

    state->channel = GTK_DROP_DOWN(channel);
    state->window = GTK_DROP_DOWN(window);
    state->remove_dc = GTK_CHECK_BUTTON(dc);

    gtk_drop_down_set_selected(state->channel, 0);
    gtk_drop_down_set_selected(state->window, WAVEFORM_WINDOW_HANN);
    gtk_check_button_set_active(state->remove_dc, TRUE);

    gtk_widget_set_tooltip_text(channel, "Spectrum source channel");
    gtk_widget_set_tooltip_text(window, "FFT window function");
    gtk_widget_set_tooltip_text(dc, "Subtract DC offset before windowing");
    gtk_box_append(GTK_BOX(toolbar), channel);
    gtk_box_append(GTK_BOX(toolbar), window);
    gtk_box_append(GTK_BOX(toolbar), dc);
    gtk_widget_set_tooltip_text(dbv, "Log amplitude: dBV, referenced to 1 V RMS");
    gtk_widget_set_tooltip_text(full, "Reset frequency span to DC–Nyquist");
    gtk_box_append(GTK_BOX(toolbar), dbv);
    gtk_box_append(GTK_BOX(toolbar), average);
    gtk_box_append(GTK_BOX(toolbar), state->average_reset);
    gtk_box_append(GTK_BOX(toolbar), GTK_WIDGET(state->average_progress));
    gtk_box_append(GTK_BOX(navigation), full);
    gtk_widget_set_tooltip_text(cursors, "Show F1/F2; drag with the left mouse button");
    gtk_widget_set_tooltip_text(peak, "Find the strongest non-DC peak in the visible band");
    gtk_box_append(GTK_BOX(navigation), cursors);
    gtk_box_append(GTK_BOX(navigation), peak);
    gtk_widget_set_tooltip_text(harmonics, "Show harmonic amplitudes and THD");
    gtk_box_append(GTK_BOX(navigation), harmonics);
    gtk_box_append(GTK_BOX(navigation), max_hold);
    gtk_box_append(GTK_BOX(navigation), state->hold_reset);

    GtkWidget *content = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_set_vexpand(content, TRUE);
    gtk_box_append(GTK_BOX(root), content);

    state->drawing = gtk_drawing_area_new();
    gtk_widget_set_hexpand(state->drawing, TRUE);
    gtk_widget_set_vexpand(state->drawing, TRUE);
    gtk_drawing_area_set_content_width(GTK_DRAWING_AREA(state->drawing), 240);
    gtk_drawing_area_set_content_height(GTK_DRAWING_AREA(state->drawing), 200);
    gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(state->drawing),
        on_draw, state, NULL);
    gtk_box_append(GTK_BOX(content), state->drawing);
    state->harmonics_panel = harmonics_panel_new();
    gtk_box_append(GTK_BOX(content), state->harmonics_panel);
    g_signal_connect(harmonics, "toggled", G_CALLBACK(on_harmonics_toggled), state);
    g_signal_connect(max_hold, "toggled", G_CALLBACK(on_hold_toggled), state);
    g_signal_connect(state->hold_reset, "clicked", G_CALLBACK(on_hold_reset), state);

    g_signal_connect(dbv, "toggled", G_CALLBACK(on_dbv_toggled), state);
    g_signal_connect(full, "clicked", G_CALLBACK(on_full_clicked), state);
    g_signal_connect(cursors, "toggled", G_CALLBACK(on_cursors_toggled), state);
    g_signal_connect(peak, "toggled", G_CALLBACK(on_peak_toggled), state);

    gtk_widget_set_tooltip_text(state->drawing,
        "Wheel: frequency zoom; middle drag: pan; middle double click: full span");

    GtkEventController *scroll = gtk_event_controller_scroll_new(
        GTK_EVENT_CONTROLLER_SCROLL_VERTICAL |
        GTK_EVENT_CONTROLLER_SCROLL_DISCRETE);
    g_signal_connect(scroll, "scroll", G_CALLBACK(on_zoom_scroll), state);
    gtk_widget_add_controller(state->drawing, scroll);

    GtkGesture *cursor_drag = gtk_gesture_drag_new();
    gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(cursor_drag), GDK_BUTTON_PRIMARY);
    g_signal_connect(cursor_drag, "drag-begin", G_CALLBACK(on_cursor_begin), state);
    g_signal_connect(cursor_drag, "drag-update", G_CALLBACK(on_cursor_update), state);
    g_signal_connect(cursor_drag, "drag-end", G_CALLBACK(on_cursor_end), state);
    g_signal_connect(cursor_drag, "cancel", G_CALLBACK(on_cursor_cancel), state);
    gtk_widget_add_controller(state->drawing, GTK_EVENT_CONTROLLER(cursor_drag));

    GtkGesture *pan = gtk_gesture_drag_new();
    gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(pan), GDK_BUTTON_MIDDLE);
    g_signal_connect(pan, "drag-begin", G_CALLBACK(on_pan_begin), state);
    g_signal_connect(pan, "drag-update", G_CALLBACK(on_pan_update), state);
    g_signal_connect(pan, "drag-end", G_CALLBACK(on_pan_end), state);
    g_signal_connect(pan, "cancel", G_CALLBACK(on_pan_cancel), state);
    gtk_widget_add_controller(state->drawing, GTK_EVENT_CONTROLLER(pan));

    GtkGesture *reset = gtk_gesture_click_new();
    gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(reset), GDK_BUTTON_MIDDLE);
    g_signal_connect(reset, "released", G_CALLBACK(on_middle_released), state);
    gtk_widget_add_controller(state->drawing, GTK_EVENT_CONTROLLER(reset));
    gtk_gesture_group(pan, reset);

    GtkEventController *motion = gtk_event_controller_motion_new();
    g_signal_connect(motion, "enter", G_CALLBACK(on_pointer_motion), state);
    g_signal_connect(motion, "motion", G_CALLBACK(on_pointer_motion), state);
    g_signal_connect(motion, "leave", G_CALLBACK(on_pointer_leave), state);
    gtk_widget_add_controller(state->drawing, motion);

    return root;
}

void spectrum_view_update(
    GtkWidget *widget,
    const waveform_data_t *data,
    const waveform_display_t *display,
    uint64_t sequence)
{
    if (!widget || !gtk_widget_get_mapped(widget))
        return;

    spectrum_view_state_t *state =
        g_object_get_data(G_OBJECT(widget), "spectrum-view-state");

    if (!state)
        return;

    const unsigned mode = gtk_drop_down_get_selected(state->average);
    spectrum_model_set_average(&state->model,
        mode < G_N_ELEMENTS(average_lengths) ? average_lengths[mode] : 0);

    if (spectrum_model_update(&state->model, data, display, sequence,
            gtk_drop_down_get_selected(state->channel),
            (waveform_window_t)gtk_drop_down_get_selected(state->window),
            gtk_check_button_get_active(state->remove_dc))) {
        const bool ready = state->model.status == SPECTRUM_READY;
        const bool new_grid = ready &&
            spectrum_axis_configure(&state->axis, &state->model.spectrum);
        if (!ready || new_grid) {
            state->cursor_drag = -1;
            stop_pan(state);
        }
        if (new_grid && state->cursors.initialized)
            spectrum_cursors_limit(&state->cursors, &state->axis);
        if (ready && state->cursors_enabled && !state->cursors.initialized)
            spectrum_cursors_ensure_visible(&state->cursors, &state->axis);

        update_average_progress(state);
        gtk_widget_queue_draw(state->drawing);
    }

    harmonics_panel_update(state->harmonics_panel, data, &state->model);
}
