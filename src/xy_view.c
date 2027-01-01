#include "xy_view.h"
#include "waveform_xy.h"
#include "channel_palette.h"
#include "measurement_format.h"

#include <math.h>

typedef struct {
    GtkWidget *drawing;
    GtkDropDown *channel_x;
    GtkDropDown *channel_y;
    GtkCheckButton *auto_scale;
    waveform_xy_model_t model;
} xy_view_state_t;

#define XY_DIVISIONS 8.0
#define XY_SIDE_MARGIN 54.0
#define XY_VERTICAL_MARGIN 36.0

static void draw_text(cairo_t *cr, double x, double y,
    const char *text, double alignment)
{
    cairo_text_extents_t extents;
    cairo_text_extents(cr, text, &extents);
    cairo_move_to(cr, x - alignment * extents.width - extents.x_bearing, y);
    cairo_show_text(cr, text);
}

static const char *status_text(waveform_xy_status_t status)
{
    switch (status) {
    case WAVEFORM_XY_SOURCE_DISABLED: return "Enable both selected channels";
    case WAVEFORM_XY_NO_DATA: return "No simultaneous data for these channels";
    case WAVEFORM_XY_INVALID_INPUT: return "Invalid XY data or scale";
    default: return "Waiting for acquisition";
    }
}

/* Eight square divisions regardless of window aspect ratio. */
static void on_draw(GtkDrawingArea *drawing, cairo_t *cr, int width,
    int height, gpointer user_data)
{
    (void)drawing;
    const xy_view_state_t *state = user_data;
    const waveform_xy_model_t *m = &state->model;

    cairo_set_source_rgb(cr, .03, .05, .07);
    cairo_paint(cr);
    cairo_select_font_face(cr, "Sans",
        CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
    cairo_set_font_size(cr, 12);

    const double side = fmin(width - 2*XY_SIDE_MARGIN,
        height - 2*XY_VERTICAL_MARGIN);
    if (side < 80)
        return;

    const double cx = width / 2.0, cy = height / 2.0;
    const double left = cx - side/2, right = cx + side/2;
    const double top = cy - side/2, bottom = cy + side/2;
    const double div = side / XY_DIVISIONS;

    cairo_set_line_width(cr, 1);
    for (unsigned i = 0; i <= 8; ++i) {
        const double shade = i == 4 ? .34 : .19;
        cairo_set_source_rgb(cr, shade, shade+.03, shade+.05);
        const double x = left + i * div;
        const double y = top + i * div;
        cairo_move_to(cr, x, top);
        cairo_line_to(cr, x, bottom);
        cairo_move_to(cr, left, y);
        cairo_line_to(cr, right, y);
        cairo_stroke(cr);
    }

    if (m->status != WAVEFORM_XY_READY) {
        cairo_set_source_rgb(cr, .75, .79, .83);
        draw_text(cr, cx, cy, status_text(m->status), .5);
        return;
    }

    const double *xcolor = channel_colors[m->channel_x];
    const double *ycolor = channel_colors[m->channel_y];
    char scale[40], text[80];

    cairo_set_source_rgb(cr, xcolor[0], xcolor[1], xcolor[2]);
    format_measurement(scale, sizeof scale, m->volts_per_div_x, UNIT_VOLTS);
    g_snprintf(text, sizeof text, "X: CH%u  %s/div", m->channel_x+1, scale);
    draw_text(cr, cx, bottom + 30, text, .5);
    cairo_set_source_rgb(cr, ycolor[0], ycolor[1], ycolor[2]);
    format_measurement(scale, sizeof scale, m->volts_per_div_y, UNIT_VOLTS);
    g_snprintf(text, sizeof text, "Y: CH%u  %s/div", m->channel_y+1, scale);
    draw_text(cr, cx, top - 10, text, .5);

    /* Numeric ticks at the endpoints and the origin. */
    cairo_set_source_rgb(cr, .75, .79, .83);
    for (int d = -4; d <= 4; d += 4) {
        format_measurement(scale, sizeof scale, d * m->volts_per_div_x, UNIT_VOLTS);
        draw_text(cr, cx + d * div, bottom + 14, scale, .5);
        format_measurement(scale, sizeof scale, d * m->volts_per_div_y, UNIT_VOLTS);
        draw_text(cr, left - 6, cy - d * div + 4, scale, 1);
    }

    cairo_save(cr);
    cairo_rectangle(cr, left, top, side, side);
    cairo_clip(cr);
    cairo_set_source_rgb(cr, ycolor[0], ycolor[1], ycolor[2]);
    cairo_set_line_width(cr, 1.4);
    bool started = false, moved = false;
    double last_x = NAN, last_y = NAN;
    for (uint32_t i = 0; i < m->sample_count; ++i) {
        const double x = cx + m->x[i] / m->volts_per_div_x * div;
        const double y = cy - m->y[i] / m->volts_per_div_y * div;
        if (!isfinite(x) || !isfinite(y)) {
            started = false;
            continue;
        }
        if (!started) {
            cairo_move_to(cr, x, y);
            started = true;
        } else {
            cairo_line_to(cr, x, y);
            moved |= x != last_x || y != last_y;
        }
        last_x = x;
        last_y = y;
    }
    cairo_stroke(cr);
    /* A constant DC pair is a point, not an invisible zero-length line. */
    if (!moved && isfinite(last_x) && isfinite(last_y)) {
        cairo_arc(cr, last_x, last_y, 2.5, 0, 6.283185307179586);
        cairo_fill(cr);
    }
    cairo_restore(cr);
}

GtkWidget *xy_view_new(void)
{
    static const char *const channels[] = {"CH1", "CH2", "CH3", "CH4", NULL};
    GtkWidget *root = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    xy_view_state_t *state = g_new0(xy_view_state_t, 1);
    g_object_set_data_full(G_OBJECT(root), "xy-view-state", state, g_free);

    GtkWidget *toolbar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_widget_set_margin_start(toolbar, 6);
    gtk_widget_set_margin_end(toolbar, 6);
    gtk_widget_set_margin_top(toolbar, 4);
    gtk_widget_set_margin_bottom(toolbar, 4);
    gtk_box_append(GTK_BOX(root), toolbar);

    state->channel_x = GTK_DROP_DOWN(gtk_drop_down_new_from_strings(channels));
    state->channel_y = GTK_DROP_DOWN(gtk_drop_down_new_from_strings(channels));
    gtk_drop_down_set_selected(state->channel_x, 0);
    gtk_drop_down_set_selected(state->channel_y, 1);
    state->auto_scale = GTK_CHECK_BUTTON(gtk_check_button_new_with_label("Auto scale"));
    gtk_check_button_set_active(state->auto_scale, TRUE);
    gtk_widget_set_tooltip_text(GTK_WIDGET(state->auto_scale),
        "Fit both axes independently; uncheck to use channel volts/div");

    gtk_box_append(GTK_BOX(toolbar), gtk_label_new("X"));
    gtk_box_append(GTK_BOX(toolbar), GTK_WIDGET(state->channel_x));
    gtk_box_append(GTK_BOX(toolbar), gtk_label_new("Y"));
    gtk_box_append(GTK_BOX(toolbar), GTK_WIDGET(state->channel_y));
    gtk_box_append(GTK_BOX(toolbar), GTK_WIDGET(state->auto_scale));

    state->drawing = gtk_drawing_area_new();
    gtk_widget_set_hexpand(state->drawing, TRUE);
    gtk_widget_set_vexpand(state->drawing, TRUE);
    gtk_drawing_area_set_content_width(GTK_DRAWING_AREA(state->drawing), 240);
    gtk_drawing_area_set_content_height(GTK_DRAWING_AREA(state->drawing), 200);
    gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(state->drawing),
        on_draw, state, NULL);
    gtk_box_append(GTK_BOX(root), state->drawing);
    return root;
}

void xy_view_update(GtkWidget *widget, const waveform_data_t *data,
    const waveform_display_t *display, uint64_t sequence)
{
    if (!widget || !gtk_widget_get_mapped(widget))
        return;
    xy_view_state_t *state = g_object_get_data(G_OBJECT(widget), "xy-view-state");
    if (!state)
        return;

    if (waveform_xy_update(&state->model, data, display, sequence,
            gtk_drop_down_get_selected(state->channel_x),
            gtk_drop_down_get_selected(state->channel_y),
            gtk_check_button_get_active(state->auto_scale)))
        gtk_widget_queue_draw(state->drawing);
}
