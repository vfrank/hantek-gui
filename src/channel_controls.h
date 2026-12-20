#ifndef CHANNEL_CONTROLS_H
#define CHANNEL_CONTROLS_H

#include <gtk/gtk.h>

#include "controller.h"

GtkWidget *channel_controls_new(
    controller_t *controller,
    unsigned channel);

#endif
