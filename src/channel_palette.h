#ifndef CHANNEL_PALETTE_H
#define CHANNEL_PALETTE_H

#include "waveform_data.h"

/* Shared immutable RGB palette (normalized to 0..1).
 * Keep Cairo traces, channel markers and measurement rows in sync.
 */
static const double channel_colors
    [WAVEFORM_MAX_CHANNELS][3] = {

    {1.0, 0.8, 0.1},  /* CH1: Yellow  */
    {0.1, 0.8, 0.9},  /* CH2: Cyan    */
    {0.9, 0.3, 0.7},  /* CH3: Magenta */
    {0.3, 0.9, 0.4}   /* CH4: Green   */
};

#endif
