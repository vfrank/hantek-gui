#ifndef APP_SETTINGS_H
#define APP_SETTINGS_H

#include <glib.h>

#include "waveform_data.h"
#include "waveform_cursors.h"

#define APP_SETTINGS_MEASUREMENT_SLOTS 4u

/* Stable logical IDs; the file stores names rather than numeric indexes. */
typedef enum {
    APP_MEAS_MINIMUM,
    APP_MEAS_MAXIMUM,
    APP_MEAS_VPP,
    APP_MEAS_MEAN,
    APP_MEAS_RMS,
    APP_MEAS_AC_RMS,
    APP_MEAS_FREQUENCY,
    APP_MEAS_PERIOD,
    APP_MEAS_POSITIVE_WIDTH,
    APP_MEAS_NEGATIVE_WIDTH,
    APP_MEAS_DUTY,
    APP_MEAS_RISE,
    APP_MEAS_FALL,
    APP_MEAS_COUNT
} app_measurement_t;

typedef struct {
    waveform_display_t display;
    bool bandwidth_limit[WAVEFORM_MAX_CHANNELS];

    unsigned trigger_source;
    double trigger_level_volts; /* connector voltage, not probe-tip voltage */
    bool trigger_falling;
    bool trigger_normal;

    waveform_cursors_t cursors;
    app_measurement_t measurements[APP_SETTINGS_MEASUREMENT_SLOTS];

    int window_width;
    int window_height;
    bool window_maximized;
    bool controls_visible;
    bool measurements_visible;
    bool channel_expanded[WAVEFORM_MAX_CHANNELS];
} app_settings_t;

/* Default preferences match the existing controller and UI. */
void app_settings_init(app_settings_t *settings,
    double first_channel_volts_per_div, unsigned enabled_channel_mask);
/* Range values must be positive and finite. Membership in a backend's
 * range table is resolved by the controller, not the settings file.
 */
bool app_settings_validate(const app_settings_t *settings);

/* Newly allocated path; caller frees with g_free. Honors XDG_CONFIG_HOME. */
char *app_settings_default_path(void);

/* Import the old configuration once, keeping the original intact. */
bool app_settings_migrate_legacy(GError **error);

/* Profile names are 1..32 ASCII letters, digits, underscores or hyphens;
 * "File" is reserved. Missing file/profile or invalid individual keys use
 * the supplied defaults. Defaults must be valid; may alias settings.
 * Parse, I/O or schema-version errors return false; output is unchanged.
 * The caller may pass NULL for error, otherwise follows GError convention.
 */
bool app_settings_load(
    const char *path, const char *profile, const app_settings_t *defaults,
    app_settings_t *settings, GError **error);

/* Validate first, then replace only the selected profile.
 * Preserve other profile and unknown keys. Create parent directory as
 * required. Existing malformed/unsupported files are not overwritten.
 */
bool app_settings_save(
    const char *path, const char *profile, const app_settings_t *settings,
    GError **error);

#endif
