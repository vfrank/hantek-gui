#ifndef CHANNEL_CONTROLS_SETTINGS_H
#define CHANNEL_CONTROLS_SETTINGS_H

#include <gtk/gtk.h>
#include <stdbool.h>

/* Channel expander preferences, independent of hardware configuration. */
void channel_controls_set_expanded(GtkWidget *panel, bool expanded);
bool channel_controls_get_expanded(GtkWidget *panel);

#endif
