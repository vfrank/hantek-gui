#ifndef MEASUREMENT_FORMAT_H
#define MEASUREMENT_FORMAT_H

#include <stddef.h>

typedef enum {
    UNIT_VOLTS, UNIT_SECONDS, UNIT_HERTZ, UNIT_PERCENT
} measurement_unit_t;

/* Format an SI quantity using four significant digits and engineering
 * units. Non-finite and unsupported quantities are displayed as an em dash.
 * A null or zero-sized buffer is ignored.
 */
void format_measurement(
    char *buffer, size_t size, double value, measurement_unit_t unit);

#endif
