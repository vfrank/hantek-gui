#include "calibration_dialog.h"

#define STATUS_POLL_MS 100u

typedef struct {

    GtkWindow *window;
    controller_t *controller;

    GtkCheckButton *quick;
    GtkCheckButton *full;
    GtkCheckButton *grounded;

    GtkWidget *start;
    GtkWidget *close;
    GtkWidget *spinner;
    GtkLabel *status;
    GtkLabel *elapsed;

    guint timer_id;
    gint64 start_us;
    bool busy;
    bool finished;

    acquisition_mode_t previous_mode;
    bool mode_restored;

    bool parent_content_sensitive;
    bool parent_header_sensitive;

} calibration_dialog_t;


static const char *error_text(int error)
{
    switch (error) {

    case ACQUISITION_OK:
        return "No error";

    case ACQUISITION_ERR_INVALID_PARAMETER:
        return "Invalid calibration request";

    case ACQUISITION_ERR_INVALID_STATE:
        return "Device or worker is not ready";

    case ACQUISITION_ERR_TIMEOUT:
        return "Acquisition timed out";

    case ACQUISITION_ERR_IO:
        return "Calibration or file I/O error";

    case ACQUISITION_ERR_DISCONNECTED:
        return "Oscilloscope disconnected";

    case ACQUISITION_ERR_UNSUPPORTED:
        return "Calibration is not supported";

    default:
        return "Unknown error";
    }
}


static void dialog_free(gpointer data)
{
    calibration_dialog_t *dialog = data;

    if (dialog->timer_id)
        g_source_remove(dialog->timer_id);

    g_free(dialog);
}


static GtkWidget *text_label(const char *text)
{
    GtkWidget *label = gtk_label_new(text);

    gtk_label_set_xalign(GTK_LABEL(label), 0.0f);
    gtk_label_set_wrap(GTK_LABEL(label), TRUE);

    return label;
}


/* The dialog is modal, but also visibly disable the acquisition
 * controls while a job is queued or running. Save previous sensitivity.
 */
static void set_parent_busy(
    calibration_dialog_t *dialog, bool busy)
{
    GtkWindow *parent =
        gtk_window_get_transient_for(dialog->window);

    if (!parent)
        return;

    GtkWidget *content = gtk_window_get_child(parent);
    GtkWidget *titlebar = gtk_window_get_titlebar(parent);

    if (busy) {

        if (content) {
            dialog->parent_content_sensitive =
                gtk_widget_get_sensitive(content);
            gtk_widget_set_sensitive(content, FALSE);
        }

        if (titlebar) {
            dialog->parent_header_sensitive =
                gtk_widget_get_sensitive(titlebar);
            gtk_widget_set_sensitive(titlebar, FALSE);
        }

    } else {

        if (content)
            gtk_widget_set_sensitive(
                content, dialog->parent_content_sensitive);

        if (titlebar)
            gtk_widget_set_sensitive(
                titlebar, dialog->parent_header_sensitive);
    }
}


static void update_start_button(calibration_dialog_t *dialog)
{
    gtk_widget_set_sensitive(
        dialog->start,
        !dialog->busy && !dialog->finished &&
        gtk_check_button_get_active(dialog->grounded));
}


static void on_grounded_toggled(
    GtkCheckButton *button, gpointer user_data)
{
    (void)button;

    update_start_button(user_data);
}


static void update_elapsed(calibration_dialog_t *dialog)
{
    gint64 seconds =
        (g_get_monotonic_time() - dialog->start_us) /
        G_TIME_SPAN_SECOND;

    gchar *text = g_strdup_printf(
        "Elapsed: %" G_GINT64_FORMAT ":%02" G_GINT64_FORMAT,
        seconds / 60, seconds % 60);

    gtk_label_set_text(dialog->elapsed, text);
    g_free(text);
}


static void finish_dialog(
    calibration_dialog_t *dialog,
    const acquisition_calibration_status_t *status)
{
    GString *message = g_string_new(NULL);

    switch (status->state) {

    case ACQUISITION_CALIBRATION_SUCCEEDED:

        g_string_append(message,
            "Calibration completed and saved.");

        gtk_widget_add_css_class(
            GTK_WIDGET(dialog->status), "success");

        break;

    case ACQUISITION_CALIBRATION_CANCELLED:

        g_string_append(message, "Calibration cancelled.");
        break;

    default:

        g_string_append(message, "Calibration did not complete normally.");

        if (status->error != ACQUISITION_OK)
            g_string_append_printf(message, "\n%s (%d).",
                error_text(status->error), status->error);

        if (status->result.device_error != 0)
            g_string_append_printf(message, "\nDevice error: %d.",
                status->result.device_error);

        if (status->result.saved) {

            g_string_append(message,
                "\nNew calibration was saved.");

        } else if (status->result.committed) {

            g_string_append(message,
                "\nNew corrections were applied in memory, "
                "but not saved. The old file was retained.");

        } else {

            g_string_append(message,
                "\nNo new corrections were committed or saved.");
        }

        if (status->restore_attempted &&
            status->restore_error != ACQUISITION_OK)
            g_string_append_printf(message,
                "\nConfiguration restore failed (%d).",
                status->restore_error);

        if (status->result.recovery_required ||
            (status->restore_attempted &&
             status->restore_error != ACQUISITION_OK))
            g_string_append(message,
                "\nThe device will be reopened on the next acquisition.");

        gtk_widget_add_css_class(
            GTK_WIDGET(dialog->status), "error");

        break;
    }

    if (dialog->previous_mode == ACQUISITION_RUNNING) {

        g_string_append(message,
            "\nReconnect the signals before closing. "
            "Continuous acquisition will resume.");

    } else if (dialog->previous_mode == ACQUISITION_SINGLE) {

        g_string_append(message,
            "\nReconnect the signals before closing. "
            "Single acquisition will resume.");

    } else {

        g_string_append(message,
            "\nReconnect the signals when ready. "
            "Acquisition will remain stopped.");
    }

    gtk_label_set_text(dialog->status, message->str);
    g_string_free(message, TRUE);

    gtk_spinner_stop(GTK_SPINNER(dialog->spinner));
    gtk_widget_set_visible(dialog->spinner, FALSE);

    dialog->busy = false;
    dialog->finished = true;

    set_parent_busy(dialog, false);

    gtk_widget_set_sensitive(dialog->close, TRUE);
    gtk_button_set_label(GTK_BUTTON(dialog->close), "Close");
    update_start_button(dialog);
}


static gboolean poll_status(gpointer user_data)
{
    calibration_dialog_t *dialog = user_data;
    acquisition_calibration_status_t status;

    update_elapsed(dialog);

    if (!controller_get_calibration_status(
            dialog->controller, &status)) {

        /* A live controller always supplies a status. Keep the close
         * guard until a definitive terminal state can be observed. */
        gtk_label_set_text(dialog->status,
            "Unable to read status; waiting for the worker.");
        return G_SOURCE_CONTINUE;
    }

    if (status.state == ACQUISITION_CALIBRATION_PENDING) {

        gtk_label_set_text(dialog->status,
            "Waiting for the current acquisition to finish…");
        return G_SOURCE_CONTINUE;
    }

    if (status.state == ACQUISITION_CALIBRATION_RUNNING) {

        gtk_label_set_text(dialog->status, "Calibrating…");
        return G_SOURCE_CONTINUE;
    }

    if (status.state == ACQUISITION_CALIBRATION_IDLE)
        return G_SOURCE_CONTINUE;

    /* The timer stops before the user can dismiss the result. */
    dialog->timer_id = 0;
    finish_dialog(dialog, &status);

    return G_SOURCE_REMOVE;
}


static void on_start_clicked(
    GtkButton *button, gpointer user_data)
{
    (void)button;

    calibration_dialog_t *dialog = user_data;

    if (dialog->busy || dialog->finished ||
        !gtk_check_button_get_active(dialog->grounded))
        return;

    acquisition_calibration_kind_t kind =
        gtk_check_button_get_active(dialog->full)
        ? ACQUISITION_CALIBRATION_FULL
        : ACQUISITION_CALIBRATION_QUICK;

    int rc = controller_request_calibration(
        dialog->controller, kind);

    if (rc != ACQUISITION_OK) {

        gchar *text = g_strdup_printf(
            "Cannot start: %s (%d).", error_text(rc), rc);

        gtk_label_set_text(dialog->status, text);
        g_free(text);

        return;
    }

    dialog->busy = true;
    dialog->start_us = g_get_monotonic_time();

    gtk_widget_set_sensitive(GTK_WIDGET(dialog->quick), FALSE);
    gtk_widget_set_sensitive(GTK_WIDGET(dialog->full), FALSE);
    gtk_widget_set_sensitive(GTK_WIDGET(dialog->grounded), FALSE);
    gtk_widget_set_sensitive(dialog->close, FALSE);

    update_start_button(dialog);
    set_parent_busy(dialog, true);

    gtk_label_set_text(dialog->status, "Calibration requested…");
    gtk_widget_set_visible(dialog->spinner, TRUE);
    gtk_spinner_start(GTK_SPINNER(dialog->spinner));

    update_elapsed(dialog);
    dialog->timer_id = g_timeout_add(
        STATUS_POLL_MS, poll_status, dialog);
}


/* Restore on a normal dialog close (Cancel, Close or the window
 * manager's close button). Never resume from the destructor, since
 * it may run during application shutdown.
 */
static void restore_previous_mode(calibration_dialog_t *dialog)
{
    if (dialog->mode_restored)
        return;

    dialog->mode_restored = true;

    switch (dialog->previous_mode) {

    case ACQUISITION_RUNNING:
        controller_run(dialog->controller);
        break;

    case ACQUISITION_SINGLE:
        controller_single(dialog->controller);
        break;

    case ACQUISITION_STOPPED:
        controller_stop(dialog->controller);
        break;
    }
}


static gboolean on_dialog_close(
    GtkWindow *window, gpointer user_data)
{
    (void)window;

    calibration_dialog_t *dialog = user_data;

    /* The library cannot cancel a running calibration. */
    if (dialog->busy)
        return TRUE;

    restore_previous_mode(dialog);

    return FALSE;
}


static void on_close_clicked(
    GtkButton *button, gpointer user_data)
{
    (void)button;

    calibration_dialog_t *dialog = user_data;

    if (!dialog->busy)
        gtk_window_close(dialog->window);
}


static gboolean on_parent_close(
    GtkWindow *window, gpointer user_data)
{
    (void)window;

    return controller_calibration_active(user_data) ? TRUE : FALSE;
}


static void present_dialog(
    GtkWindow *parent, controller_t *controller)
{
    if (!controller_supports_calibration(controller) ||
        controller_calibration_active(controller))
        return;

    /* Stop before asking the user to disconnect and ground inputs.
     * An in-flight USB capture may still finish in the background. */
    acquisition_mode_t previous_mode =
        controller_get_acquisition_mode(controller);

    controller_stop(controller);

    calibration_dialog_t *dialog =
        g_new0(calibration_dialog_t, 1);

    dialog->controller = controller;
    dialog->previous_mode = previous_mode;
    dialog->window = GTK_WINDOW(gtk_window_new());

    gtk_window_set_title(dialog->window, "Zero calibration");
    gtk_window_set_application(
        dialog->window, gtk_window_get_application(parent));
    gtk_window_set_transient_for(dialog->window, parent);
    gtk_window_set_destroy_with_parent(dialog->window, TRUE);
    gtk_window_set_modal(dialog->window, TRUE);
    gtk_window_set_default_size(dialog->window, 420, -1);
    gtk_window_set_resizable(dialog->window, FALSE);

    g_object_set_data_full(G_OBJECT(dialog->window),
        "calibration-dialog", dialog, dialog_free);

    GtkWidget *content = gtk_box_new(
        GTK_ORIENTATION_VERTICAL, 12);

    gtk_widget_set_margin_start(content, 18);
    gtk_widget_set_margin_end(content, 18);
    gtk_widget_set_margin_top(content, 18);
    gtk_widget_set_margin_bottom(content, 18);

    gtk_window_set_child(dialog->window, content);

    GtkWidget *title = text_label("Calibration type");
    gtk_widget_add_css_class(title, "heading");
    gtk_box_append(GTK_BOX(content), title);

    dialog->quick = GTK_CHECK_BUTTON(
        gtk_check_button_new_with_label("Quick calibration"));

    dialog->full = GTK_CHECK_BUTTON(
        gtk_check_button_new_with_label("Full calibration"));

    gtk_check_button_set_group(dialog->full, dialog->quick);
    gtk_check_button_set_active(dialog->quick, TRUE);

    gtk_box_append(GTK_BOX(content), GTK_WIDGET(dialog->quick));
    GtkWidget *quick_note = text_label(
        "48 coefficients · ADC mode 4, bandwidth limit off\n"
        "Approximately 5 seconds");
    gtk_widget_set_margin_start(quick_note, 24);
    gtk_widget_add_css_class(quick_note, "dim-label");
    gtk_box_append(GTK_BOX(content), quick_note);

    gtk_box_append(GTK_BOX(content), GTK_WIDGET(dialog->full));
    GtkWidget *full_note = text_label(
        "288 coefficients · all ADC modes and bandwidth settings\n"
        "Approximately 90 seconds");
    gtk_widget_set_margin_start(full_note, 24);
    gtk_widget_add_css_class(full_note, "dim-label");
    gtk_box_append(GTK_BOX(content), full_note);

    gtk_box_append(GTK_BOX(content),
        gtk_separator_new(GTK_ORIENTATION_HORIZONTAL));

    GtkWidget *preparation = text_label(
        "Warm up the oscilloscope for 15–20 minutes.\n"
        "Disconnect external signals and ground all four inputs.");

    if (previous_mode != ACQUISITION_STOPPED) {

        gtk_label_set_text(GTK_LABEL(preparation),
            "Warm up the oscilloscope for 15–20 minutes.\n"
            "Disconnect external signals and ground all four inputs.\n"
            "Acquisition resumes when this window is closed.");
    }

    gtk_box_append(GTK_BOX(content), preparation);

    dialog->grounded = GTK_CHECK_BUTTON(
        gtk_check_button_new_with_label("All four inputs are grounded"));

    gtk_box_append(GTK_BOX(content), GTK_WIDGET(dialog->grounded));

    GtkWidget *status_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);

    dialog->spinner = gtk_spinner_new();
    gtk_widget_set_visible(dialog->spinner, FALSE);
    gtk_widget_set_valign(dialog->spinner, GTK_ALIGN_START);
    gtk_box_append(GTK_BOX(status_box), dialog->spinner);

    dialog->status = GTK_LABEL(text_label("Ready for calibration."));
    gtk_widget_set_hexpand(GTK_WIDGET(dialog->status), TRUE);
    gtk_box_append(GTK_BOX(status_box), GTK_WIDGET(dialog->status));
    gtk_box_append(GTK_BOX(content), status_box);

    dialog->elapsed = GTK_LABEL(text_label(""));
    gtk_box_append(GTK_BOX(content), GTK_WIDGET(dialog->elapsed));

    GtkWidget *buttons = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_set_halign(buttons, GTK_ALIGN_END);

    dialog->close = gtk_button_new_with_label("Cancel");
    dialog->start = gtk_button_new_with_label("Start calibration");
    gtk_widget_add_css_class(dialog->start, "suggested-action");

    gtk_box_append(GTK_BOX(buttons), dialog->close);
    gtk_box_append(GTK_BOX(buttons), dialog->start);
    gtk_box_append(GTK_BOX(content), buttons);

    g_signal_connect(dialog->grounded, "toggled",
        G_CALLBACK(on_grounded_toggled), dialog);
    g_signal_connect(dialog->start, "clicked",
        G_CALLBACK(on_start_clicked), dialog);
    g_signal_connect(dialog->close, "clicked",
        G_CALLBACK(on_close_clicked), dialog);
    g_signal_connect(dialog->window, "close-request",
        G_CALLBACK(on_dialog_close), dialog);

    update_start_button(dialog);

    gtk_window_present(dialog->window);
}


static void on_calibration_clicked(
    GtkButton *button, gpointer user_data)
{
    GtkRoot *root = gtk_widget_get_root(GTK_WIDGET(button));

    if (GTK_IS_WINDOW(root))
        present_dialog(GTK_WINDOW(root), user_data);
}


void calibration_dialog_install(
    GtkWindow *parent,
    GtkHeaderBar *header,
    controller_t *controller)
{
    if (!controller_supports_calibration(controller))
        return;

    GtkWidget *button = gtk_button_new_with_label("Calibration…");

    gtk_widget_set_tooltip_text(button,
        "Quick or full zero-offset calibration");

    gtk_header_bar_pack_end(header, button);

    g_signal_connect(button, "clicked",
        G_CALLBACK(on_calibration_clicked), controller);

    g_signal_connect(parent, "close-request",
        G_CALLBACK(on_parent_close), controller);
}
