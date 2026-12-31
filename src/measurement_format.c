#include "measurement_format.h"

#include <math.h>
#include <stdio.h>

void format_measurement(
    char *buffer, size_t size, double value, measurement_unit_t unit)
{
    if (!buffer || size == 0)
        return;

    if (value == 0.0)
        value = 0.0;

    const char *suffix;
    double scale = 1.0;
    double magnitude = fabs(value);

    if (!isfinite(value)) {
        snprintf(buffer, size, "—");
        return;
    }

    switch (unit) {

    case UNIT_VOLTS:
        suffix = "V";
        if (magnitude != 0.0 && magnitude < 1e-3) {
            scale = 1e-6; suffix = "µV";
        } else if (magnitude != 0.0 && magnitude < 1.0) {
            scale = 1e-3; suffix = "mV";
        } else if (magnitude >= 1e3) {
            scale = 1e3; suffix = "kV";
        }
        break;

    case UNIT_SECONDS:
        suffix = "s";
        if (magnitude == 0.0) {
            break;
        } else if (magnitude < 1e-9) {
            scale = 1e-12; suffix = "ps";
        } else if (magnitude < 1e-6) {
            scale = 1e-9; suffix = "ns";
        } else if (magnitude < 1e-3) {
            scale = 1e-6; suffix = "µs";
        } else if (magnitude < 1.0) {
            scale = 1e-3; suffix = "ms";
        }
        break;

    case UNIT_HERTZ:
        suffix = "Hz";
        if (magnitude >= 1e9) {
            scale = 1e9; suffix = "GHz";
        } else if (magnitude >= 1e6) {
            scale = 1e6; suffix = "MHz";
        } else if (magnitude >= 1e3) {
            scale = 1e3; suffix = "kHz";
        }
        break;

    case UNIT_PERCENT:
        snprintf(buffer, size, "%.4g %%", value);
        return;

    default:
        snprintf(buffer, size, "—");
        return;
    }

    snprintf(buffer, size, "%.4g %s", value / scale, suffix);
}
