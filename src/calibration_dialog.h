#ifndef CALIBRATION_DIALOG_H
#define CALIBRATION_DIALOG_H

#include <gtk/gtk.h>

#include "controller.h"

/* Installs the header button and main-window close guard.
 * The controller is owned by the main window.
 */
void calibration_dialog_install(
    GtkWindow *parent,
    GtkHeaderBar *header,
    controller_t *controller);

#endif
