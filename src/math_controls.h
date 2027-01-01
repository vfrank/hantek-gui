#ifndef MATH_CONTROLS_H
#define MATH_CONTROLS_H

#include <gtk/gtk.h>

/* Compact, initially folded math controls for the right sidebar.
 * The math channel belongs to the display and never reconfigures
 * the physical acquisition channels. */
GtkWidget *math_controls_new(GtkWidget *waveform);

#endif
