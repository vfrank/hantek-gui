#include <gtk/gtk.h>

#include "waveform_view.h"
#include "waveform_data.h"
#include "waveform_simulator.h"
#include "controller.h"
#include "channel_controls.h"
#include "timebase_controls.h"

static void destroy_controller(gpointer data)
{
    controller_destroy(data);
}

static void install_css(void)
{
    static const char css[] =
        ".range-value {"
        "    font-size: 18px;"
        "    font-weight: bold;"
        "}";

    GtkCssProvider *provider =
        gtk_css_provider_new();

#if GTK_CHECK_VERSION(4, 12, 0)

    gtk_css_provider_load_from_string(
        provider, css);

#else

    gtk_css_provider_load_from_data(
        provider, css, -1);

#endif

    gtk_style_context_add_provider_for_display(
        gdk_display_get_default(),
        GTK_STYLE_PROVIDER(provider),
        GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);

    g_object_unref(provider);
}

static void on_controls_toggled(
    GtkToggleButton *button,
    gpointer user_data)
{
    GtkRevealer *revealer =
        GTK_REVEALER(user_data);

    gboolean visible =
        gtk_toggle_button_get_active(button);

    gtk_revealer_set_reveal_child(
        revealer, visible);

    gtk_button_set_icon_name(
        GTK_BUTTON(button),
        visible ?
            "pan-end-symbolic" :
            "pan-start-symbolic");

    gtk_widget_set_tooltip_text(
        GTK_WIDGET(button),
        visible ?
            "Hide controls" :
            "Show controls");
}

static void on_activate(
    GtkApplication *app,
    gpointer user_data)
{
    (void)user_data;

    GtkWindow *existing =
        gtk_application_get_active_window(app);

    if (existing) {
        gtk_window_present(existing);
        return;
    }

    /* Main application window. */

    GtkWidget *window =
        gtk_application_window_new(app);

    gtk_window_set_title(
        GTK_WINDOW(window),
        "Hantek Oscilloscope");

    gtk_window_set_default_size(
        GTK_WINDOW(window),
        1024,
        600);

    /* Apply CSS. */

    install_css();

    /* Application header bar. */

    GtkWidget *header_bar =
       gtk_header_bar_new();

    gtk_header_bar_set_show_title_buttons(
          GTK_HEADER_BAR(header_bar),
          TRUE);

    gtk_window_set_titlebar(
          GTK_WINDOW(window),
          header_bar);

    /* Main horizontal container. */

    GtkWidget *root =
        gtk_box_new(
            GTK_ORIENTATION_HORIZONTAL, 2);

    gtk_window_set_child(
        GTK_WINDOW(window), root);

    /* Waveform display. */

    GtkWidget *waveform =
        waveform_view_new();

    gtk_box_append(
        GTK_BOX(root), waveform);

    /* Application controller. */

    controller_t *controller =
        controller_create(waveform);

    g_object_set_data_full(
        G_OBJECT(window),
        "controller",
        controller,
        destroy_controller);

    /* Collapsible control panel. */

    GtkWidget *revealer =
        gtk_revealer_new();

    gtk_revealer_set_transition_type(
        GTK_REVEALER(revealer),
        GTK_REVEALER_TRANSITION_TYPE_SLIDE_LEFT);

    gtk_revealer_set_transition_duration(
        GTK_REVEALER(revealer),
        150);

    gtk_revealer_set_reveal_child(
        GTK_REVEALER(revealer),
        TRUE);

    gtk_widget_set_hexpand(revealer, FALSE);
    gtk_widget_set_vexpand(revealer, TRUE);

    gtk_box_append(
        GTK_BOX(root), revealer);

    /* Scrollable controls. */

    GtkWidget *scroll =
        gtk_scrolled_window_new();

    gtk_scrolled_window_set_policy(
        GTK_SCROLLED_WINDOW(scroll),
        GTK_POLICY_NEVER,
        GTK_POLICY_AUTOMATIC);

    gtk_scrolled_window_set_propagate_natural_width(
        GTK_SCROLLED_WINDOW(scroll),
        FALSE);

    gtk_widget_set_size_request(
        scroll, 160, -1);

    gtk_widget_set_hexpand(scroll, FALSE);
    gtk_widget_set_vexpand(scroll, TRUE);

    gtk_revealer_set_child(
        GTK_REVEALER(revealer),
        scroll);

    /* Vertical controls container. */

    GtkWidget *controls =
        gtk_box_new(
            GTK_ORIENTATION_VERTICAL, 4);

    gtk_widget_set_margin_start(controls, 2);
    gtk_widget_set_margin_end(controls, 2);
    gtk_widget_set_margin_top(controls, 4);
    gtk_widget_set_margin_bottom(controls, 4);

    gtk_scrolled_window_set_child(
        GTK_SCROLLED_WINDOW(scroll),
        controls);

    /* Create horizontal controls. */

    GtkWidget *horizontal =
       timebase_controls_new(controller);

    if (horizontal)
       gtk_box_append(
             GTK_BOX(controls),
             horizontal);

    /* Create all four channel panels. */

    for (unsigned ch = 0;
         ch < WAVEFORM_MAX_CHANNELS;
         ch++) {

        GtkWidget *panel =
            channel_controls_new(
                controller, ch);

        if (panel)
            gtk_box_append(
                GTK_BOX(controls), panel);
    }

    /* Control panel toggle button. */

    GtkWidget *toggle =
       gtk_toggle_button_new();

    gtk_button_set_icon_name(
          GTK_BUTTON(toggle),
          "pan-end-symbolic");

    gtk_toggle_button_set_active(
          GTK_TOGGLE_BUTTON(toggle),
          TRUE);

    gtk_widget_set_tooltip_text(
          toggle, "Hide controls");

    gtk_widget_add_css_class(
          toggle, "flat");

    gtk_header_bar_pack_end(
          GTK_HEADER_BAR(header_bar),
          toggle);

    g_signal_connect(
          toggle,
          "toggled",
          G_CALLBACK(on_controls_toggled),
          revealer);

    gtk_window_present(
        GTK_WINDOW(window));
}

int main(int argc, char **argv)
{
    GtkApplication *app =
        gtk_application_new(
            "org.hantek.oscilloscope",
            G_APPLICATION_DEFAULT_FLAGS);

    g_signal_connect(
        app,
        "activate",
        G_CALLBACK(on_activate),
        NULL);

    int status = g_application_run(
        G_APPLICATION(app),
        argc,
        argv);

    g_object_unref(app);

    return status;
}
