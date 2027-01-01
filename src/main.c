#include <gtk/gtk.h>

#include "waveform_view.h"
#include "math_controls.h"
#include "spectrum_view.h"
#include "xy_view.h"
#include "waveform_data.h"
#include "backend_registry.h"

#include <string.h>
#include "controller.h"
#include "channel_controls.h"
#include "timebase_controls.h"
#include "trigger_controls.h"
#include "calibration_dialog.h"
#include "measurement_panel.h"
#include "channel_controls_settings.h"
#include "app_settings.h"

typedef struct {
    const char *settings_profile; /* borrowed from static backend descriptor */
    backend_instance_t *backend;
    bool save_allowed;
    char *path;
    app_settings_t settings;
    controller_t *controller;
    GtkWidget *measurements;
    GtkStack *display_stack;
    GtkWidget *measurements_toggle;
    GtkWidget *cursors_toggle;
    GtkWidget *fft_toggle;
    GtkWidget *xy_toggle;
    bool switching_view;
    GtkWidget *controls;
    GtkWidget *channels[WAVEFORM_MAX_CHANNELS];
} window_settings_t;

static void window_settings_free(gpointer data)
{
    window_settings_t *session = data;
    controller_destroy(session->controller);
    backend_instance_destroy(session->backend);
    g_free(session->path);
    g_free(session);
}

static gboolean on_window_close_request(
    GtkWindow *window, gpointer user_data)
{
    window_settings_t *session = user_data;

    if (!session->save_allowed)
        return FALSE;

    app_settings_t snapshot = session->settings;

    if (!controller_get_settings(session->controller, &snapshot) ||
        !measurement_panel_get_selections(session->measurements,
                                          snapshot.measurements)) {
        g_warning("Cannot collect application settings");
        return FALSE;
    }

    snapshot.controls_visible =
        gtk_revealer_get_reveal_child(GTK_REVEALER(session->controls));
    snapshot.measurements_visible =
        gtk_revealer_get_reveal_child(GTK_REVEALER(session->measurements));

    for (unsigned ch = 0; ch < WAVEFORM_MAX_CHANNELS; ch++)
        snapshot.channel_expanded[ch] =
            snapshot.display.channels[ch].visible &&
            channel_controls_get_expanded(session->channels[ch]);

    int width, height;
    gtk_window_get_default_size(window, &width, &height);
    if (width >= 320 && width <= 16384 &&
        height >= 240 && height <= 16384) {
        snapshot.window_width = width;
        snapshot.window_height = height;
    }
    snapshot.window_maximized = gtk_window_is_maximized(window);

    GError *error = NULL;
    if (!app_settings_save(session->path, session->settings_profile,
                           &snapshot, &error)) {
        g_warning("Cannot save settings: %s",
                  error ? error->message : "unknown error");
        g_clear_error(&error);
    }

    return FALSE; /* Continue normal window closing. */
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

static void on_measurements_toggled(
    GtkToggleButton *button, gpointer user_data)
{
    gtk_revealer_set_reveal_child(GTK_REVEALER(user_data),
        gtk_toggle_button_get_active(button));
}


static void on_analysis_view_toggled(
    GtkToggleButton *button, gpointer user_data)
{
    window_settings_t *session = user_data;
    if (session->switching_view)
        return;

    session->switching_view = true;
    if (gtk_toggle_button_get_active(button)) {
        GtkWidget *other = GTK_WIDGET(button) == session->fft_toggle
            ? session->xy_toggle : session->fft_toggle;
        gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(other), FALSE);
    }

    const bool fft = gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(session->fft_toggle));
    const bool xy = gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(session->xy_toggle));
    gtk_stack_set_visible_child_name(session->display_stack,
        fft ? "spectrum" : xy ? "xy" : "waveform");

    /* Preserve toggle states and the time-domain panel arrangement. */
    gtk_widget_set_sensitive(session->measurements_toggle, !fft && !xy);
    gtk_widget_set_sensitive(session->cursors_toggle, !fft && !xy);
    session->switching_view = false;
}

static void on_cursors_toggled(
    GtkToggleButton *button, gpointer user_data)
{
    controller_set_time_cursors_enabled(
        user_data, gtk_toggle_button_get_active(button));
}

static void on_run_clicked(
    GtkButton *button,
    gpointer user_data)
{
    (void)button;

    controller_run(user_data);
}


static void on_stop_clicked(
    GtkButton *button,
    gpointer user_data)
{
    (void)button;

    controller_stop(user_data);
}


static void on_single_clicked(
    GtkButton *button,
    gpointer user_data)
{
    (void)button;

    controller_single(user_data);
}

static void add_acquisition_controls(
    GtkHeaderBar *header,
    controller_t *controller)
{
    GtkWidget *box =
        gtk_box_new(
            GTK_ORIENTATION_HORIZONTAL,
            4);

    GtkWidget *run =
        gtk_button_new_with_label("RUN");

    GtkWidget *stop =
        gtk_button_new_with_label("STOP");

    GtkWidget *single =
        gtk_button_new_with_label("SINGLE");

    gtk_widget_set_tooltip_text(
        run, "Continuous acquisition");

    gtk_widget_set_tooltip_text(
        stop, "Stop acquisition");

    gtk_widget_set_tooltip_text(
        single, "Acquire one frame");

    gtk_box_append(GTK_BOX(box), run);
    gtk_box_append(GTK_BOX(box), stop);
    gtk_box_append(GTK_BOX(box), single);

    /* Acquisition status indicator. */

    GtkWidget *status =
       gtk_label_new("STOPPED");

    gtk_label_set_width_chars(
          GTK_LABEL(status), 10);

    gtk_widget_set_margin_start(
          status, 12);

    gtk_widget_set_margin_end(
          status, 4);

    gtk_widget_set_tooltip_text(
          status,
          "Acquisition status");

    gtk_box_append(
          GTK_BOX(box),
          status);

    controller_set_status_label(
          controller,
          GTK_LABEL(status));

    /* Connect signals. */

    g_signal_connect(
        run,
        "clicked",
        G_CALLBACK(on_run_clicked),
        controller);

    g_signal_connect(
        stop,
        "clicked",
        G_CALLBACK(on_stop_clicked),
        controller);

    g_signal_connect(
        single,
        "clicked",
        G_CALLBACK(on_single_clicked),
        controller);

    gtk_header_bar_pack_start(
        header, box);
}

static gint on_handle_local_options(
    GApplication *app,
    GVariantDict *options,
    gpointer user_data)
{
    (void)app;

    const backend_descriptor_t **selected = user_data;

    if (g_variant_dict_contains(options, "list-backends")) {
        for (size_t i = 0; i < backend_count(); ++i) {
            const backend_descriptor_t *backend = backend_at(i);
            g_print("%s - %s%s\n", backend_id(backend),
                    backend_label(backend), i == 0 ? " (default)" : "");
        }
        return 0;
    }

    gchar *requested = NULL;
    g_variant_dict_lookup(options, "backend", "s", &requested);

    bool legacy_hantek = g_variant_dict_contains(options, "hantek");
    backend_selection_result_t result =
        backend_select(requested, legacy_hantek, selected);

    if (result == BACKEND_SELECTION_CONFLICT) {
        g_printerr("--hantek conflicts with --backend=%s\n", requested);
    } else if (result != BACKEND_SELECTION_OK) {
        g_printerr("Backend '%s' is not available in this build. "
                   "Use --list-backends.\n",
                   legacy_hantek ? "hantek" :
                   requested ? requested : "(default)");
    }

    g_free(requested);
    if (result != BACKEND_SELECTION_OK)
        return 1;

    return -1;
}

static void on_activate(
    GtkApplication *app,
    gpointer user_data)
{
    const backend_descriptor_t *backend =
        *(const backend_descriptor_t * const *)user_data;

    if (!backend)
        return;

    const backend_preferences_t *preferences = backend_preferences(backend);

    GtkWindow *existing =
        gtk_application_get_active_window(app);

    if (existing) {
        gtk_window_present(existing);
        return;
    }

    /* Application window. */

    GtkWidget *window =
        gtk_application_window_new(app);

    gchar *title = g_strdup_printf("Oscilloscope - %s",
                                   backend_label(backend));
    gtk_window_set_title(GTK_WINDOW(window), title);
    g_free(title);

    window_settings_t *session = g_new0(window_settings_t, 1);
    session->settings_profile = preferences->profile;
    session->backend = backend_instance_create(backend);
    if (!session->backend) {
        g_warning("Cannot create backend '%s'", backend_id(backend));
        window_settings_free(session);
        gtk_window_destroy(GTK_WINDOW(window));
        return;
    }
    session->path = app_settings_default_path();
    app_settings_init(&session->settings,
        preferences->first_channel_volts_per_div,
        preferences->enabled_channel_mask);

    GError *error = NULL;
    session->save_allowed = app_settings_load(
        session->path, session->settings_profile, &session->settings,
        &session->settings, &error);
    if (!session->save_allowed) {
        g_warning("Cannot load settings: %s; using defaults (saving disabled)",
                  error ? error->message : "unknown error");
        g_clear_error(&error);
    }

    g_object_set_data_full(G_OBJECT(window), "window-settings",
                           session, window_settings_free);

    gtk_window_set_default_size(
        GTK_WINDOW(window),
        session->settings.window_width, session->settings.window_height);

    install_css();

    /* Header bar. */

    GtkWidget *headerbar =
        gtk_header_bar_new();

    gtk_header_bar_set_show_title_buttons(
        GTK_HEADER_BAR(headerbar),
        TRUE);

    gtk_window_set_titlebar(
        GTK_WINDOW(window),
        headerbar);

    /* Main horizontal layout. */

    GtkWidget *root =
        gtk_box_new(
            GTK_ORIENTATION_HORIZONTAL,
            0);

    gtk_window_set_child(
        GTK_WINDOW(window),
        root);

    /* Waveform and spectrum use the same plotting space. */
    GtkWidget *display_stack = gtk_stack_new();
    session->display_stack = GTK_STACK(display_stack);
    gtk_stack_set_hhomogeneous(session->display_stack, FALSE);
    gtk_stack_set_vhomogeneous(session->display_stack, FALSE);
    gtk_widget_set_hexpand(display_stack, TRUE);
    gtk_widget_set_vexpand(display_stack, TRUE);
    gtk_box_append(GTK_BOX(root), display_stack);

    /* Waveform and measurement panel share one page. */
    GtkWidget *display_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_set_hexpand(display_box, TRUE);
    gtk_widget_set_vexpand(display_box, TRUE);
    gtk_stack_add_named(session->display_stack, display_box, "waveform");

    /* Waveform view. */

    GtkWidget *waveform =
        waveform_view_new();

    gtk_widget_set_hexpand(waveform, TRUE);
    gtk_widget_set_vexpand(waveform, TRUE);

    gtk_box_append(GTK_BOX(display_box), waveform);

    /* Controller. */

    controller_t *controller =
       controller_create(
             waveform,
             backend_instance_source(session->backend),
             &session->settings);

    if (!controller) {

        g_warning("Cannot create controller");

        gtk_window_destroy(
            GTK_WINDOW(window));

        return;
    }

    session->controller = controller;

    /* RUN, STOP and SINGLE buttons. */

    add_acquisition_controls(
        GTK_HEADER_BAR(headerbar),
        controller);

    /* Collapsible measurement panel. */
    GtkWidget *measurements = measurement_panel_new();
    gtk_box_append(GTK_BOX(display_box), measurements);
    session->measurements = measurements;
    measurement_panel_set_selections(measurements, session->settings.measurements);
    gtk_revealer_set_reveal_child(GTK_REVEALER(measurements),
                                  session->settings.measurements_visible);
    controller_set_measurement_panel(controller, measurements);

    GtkWidget *measurements_toggle =
        gtk_toggle_button_new_with_label("Meas");
    session->measurements_toggle = measurements_toggle;

    gtk_widget_set_tooltip_text(measurements_toggle,
        "Show or hide waveform measurements");

    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(measurements_toggle),
                                 session->settings.measurements_visible);
    gtk_header_bar_pack_end(GTK_HEADER_BAR(headerbar), measurements_toggle);

    g_signal_connect_object(measurements_toggle, "toggled",
        G_CALLBACK(on_measurements_toggled), measurements, 0);

    /* Time cursors are independent of channel voltage cursors. */
    GtkWidget *cursors_toggle =
        gtk_toggle_button_new_with_label("Time cursors");
    session->cursors_toggle = cursors_toggle;

    gtk_widget_set_tooltip_text(cursors_toggle,
        "Show or hide time cursors T1 and T2");

    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(cursors_toggle),
                                 session->settings.cursors.time_enabled);
    gtk_header_bar_pack_end(GTK_HEADER_BAR(headerbar), cursors_toggle);
    g_signal_connect(cursors_toggle, "toggled",
        G_CALLBACK(on_cursors_toggled), controller);

    /* Spectrum page. Both views consume the same acquired frame. */
    GtkWidget *spectrum = spectrum_view_new();
    gtk_stack_add_named(session->display_stack, spectrum, "spectrum");
    gtk_stack_set_visible_child_name(session->display_stack, "waveform");
    controller_set_spectrum_view(controller, spectrum);

    GtkWidget *xy = xy_view_new();
    gtk_stack_add_named(session->display_stack, xy, "xy");
    controller_set_xy_view(controller, xy);

    GtkWidget *fft_toggle = gtk_toggle_button_new_with_label("FFT");
    GtkWidget *xy_toggle = gtk_toggle_button_new_with_label("XY");
    session->fft_toggle = fft_toggle;
    session->xy_toggle = xy_toggle;
    gtk_widget_set_tooltip_text(fft_toggle,
        "Switch between waveform and spectrum");
    gtk_header_bar_pack_end(GTK_HEADER_BAR(headerbar), fft_toggle);
    gtk_widget_set_tooltip_text(xy_toggle, "Show simultaneous X/Y channel voltages");
    gtk_header_bar_pack_end(GTK_HEADER_BAR(headerbar), xy_toggle);
    g_signal_connect(fft_toggle, "toggled",
        G_CALLBACK(on_analysis_view_toggled), session);
    g_signal_connect(xy_toggle, "toggled",
        G_CALLBACK(on_analysis_view_toggled), session);

    /* Collapsible sidebar. */

    GtkWidget *revealer =
        gtk_revealer_new();

    gtk_revealer_set_transition_type(
        GTK_REVEALER(revealer),
        GTK_REVEALER_TRANSITION_TYPE_SLIDE_LEFT);

    gtk_revealer_set_transition_duration(
        GTK_REVEALER(revealer),
        150);

    session->controls = revealer;
    gtk_revealer_set_reveal_child(
        GTK_REVEALER(revealer),
        session->settings.controls_visible);

    gtk_widget_set_hexpand(revealer, FALSE);
    gtk_widget_set_vexpand(revealer, TRUE);

    gtk_box_append(
        GTK_BOX(root),
        revealer);

    /* Scrollable control panel. */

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

    /* Controls container. */

    GtkWidget *controls =
        gtk_box_new(
            GTK_ORIENTATION_VERTICAL,
            4);

    gtk_widget_set_margin_start(controls, 2);
    gtk_widget_set_margin_end(controls, 2);
    gtk_widget_set_margin_top(controls, 4);
    gtk_widget_set_margin_bottom(controls, 4);

    gtk_scrolled_window_set_child(
        GTK_SCROLLED_WINDOW(scroll),
        controls);

    /* Horizontal controls. */

    GtkWidget *timebase =
        timebase_controls_new(controller);

    if (timebase) {

        gtk_box_append(
            GTK_BOX(controls),
            timebase);
    }

    /* Trigger controls. */

    GtkWidget *trigger =
        trigger_controls_new(controller);

    if (trigger) {

        gtk_box_append(
            GTK_BOX(controls),
            trigger);
    }
    /* Channel controls for physical inputs reported by the backend. */
    const acquisition_capabilities_t *caps =
        controller_get_capabilities(controller);

    for (unsigned ch = 0;
         ch < (caps ? caps->channel_count : 0);
         ch++) {

        GtkWidget *panel =
            channel_controls_new(
                controller, ch);

        if (panel) {
            session->channels[ch] = panel;
            channel_controls_set_expanded(panel, session->settings.channel_expanded[ch]);

            gtk_box_append(
                GTK_BOX(controls),
                panel);
        }
    }

    /* Virtual math trace: no acquisition reconfiguration. */
    GtkWidget *math = math_controls_new(waveform);
    if (math)
        gtk_box_append(GTK_BOX(controls), math);

    /* Calibration is available only for sources that support it. */

    calibration_dialog_install(
        GTK_WINDOW(window),
        GTK_HEADER_BAR(headerbar),
        controller);

    /* Sidebar visibility button. */

    GtkWidget *toggle =
        gtk_toggle_button_new();

    gtk_button_set_icon_name(
        GTK_BUTTON(toggle),
        session->settings.controls_visible
            ? "pan-end-symbolic" : "pan-start-symbolic");

    gtk_toggle_button_set_active(
        GTK_TOGGLE_BUTTON(toggle),
        session->settings.controls_visible);

    gtk_widget_set_tooltip_text(
        toggle,
        session->settings.controls_visible ? "Hide controls" : "Show controls");

    gtk_widget_add_css_class(
        toggle, "flat");

    gtk_header_bar_pack_end(
        GTK_HEADER_BAR(headerbar),
        toggle);

    g_signal_connect(
        toggle,
        "toggled",
        G_CALLBACK(on_controls_toggled),
        revealer);

    g_signal_connect(window, "close-request",
                     G_CALLBACK(on_window_close_request), session);

    if (session->settings.window_maximized)
        gtk_window_maximize(GTK_WINDOW(window));

    /* Show application window. */

    gtk_window_present(
        GTK_WINDOW(window));
}

int main(int argc, char **argv)
{
    const backend_descriptor_t *selected = backend_at(0);

    GtkApplication *app =
        gtk_application_new(
            "org.hantek.oscilloscope",
            G_APPLICATION_NON_UNIQUE);

    g_application_add_main_option(
        G_APPLICATION(app),
        "backend",
        '\0',
        G_OPTION_FLAG_NONE,
        G_OPTION_ARG_STRING,
        "Select acquisition backend",
        "ID");

    g_application_add_main_option(
        G_APPLICATION(app),
        "list-backends",
        '\0',
        G_OPTION_FLAG_NONE,
        G_OPTION_ARG_NONE,
        "List compiled-in acquisition backends and exit",
        NULL);

    g_application_add_main_option(
        G_APPLICATION(app),
        "hantek",
        '\0',
        G_OPTION_FLAG_NONE,
        G_OPTION_ARG_NONE,
        "Alias for --backend=hantek",
        NULL);

    g_signal_connect(
        app,
        "handle-local-options",
        G_CALLBACK(on_handle_local_options),
        &selected);

    g_signal_connect(
        app,
        "activate",
        G_CALLBACK(on_activate),
        &selected);

    int status = g_application_run(
        G_APPLICATION(app),
        argc,
        argv);

    g_object_unref(app);

    return status;
}
