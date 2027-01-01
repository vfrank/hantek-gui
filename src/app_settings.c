#include "app_settings.h"
#include "app_storage.h"

#include <errno.h>
#include <math.h>
#include <string.h>

#define SETTINGS_VERSION 1
#define WINDOW_MAX 16384
#define MAX_TRIGGER_VOLTS 1000.0

static const char * const measurement_names[] = {
    "minimum", "maximum", "vpp", "mean", "rms", "ac-rms",
    "frequency", "period", "positive-width", "negative-width",
    "duty", "rise", "fall"
};

_Static_assert(G_N_ELEMENTS(measurement_names) == APP_MEAS_COUNT,
    "Measurement table mismatch");

static bool in_range(double value, double low, double high)
{
    return isfinite(value) && value >= low && value <= high;
}

/* Range membership is backend-specific. The controller resolves the
 * stored positive SI value using the active backend before acquisition.
 */
static bool valid_range(double value)
{
    return isfinite(value) && value > 0.0;
}

void app_settings_init(app_settings_t *settings,
    double first_channel_volts_per_div, unsigned enabled_channel_mask)
{
    if (!settings)
        return;

    *settings = (app_settings_t){0};
    waveform_display_init(&settings->display);
    waveform_cursors_init(&settings->cursors);
    settings->display.channels[0].volts_per_div = first_channel_volts_per_div;
    for (unsigned ch = 0; ch < WAVEFORM_MAX_CHANNELS; ++ch)
        settings->display.channels[ch].visible =
            (enabled_channel_mask & (1u << ch)) != 0;
    settings->display.channels[1].volts_per_div = .5;
    settings->display.channels[1].zero_position_div = -2.0;
    settings->measurements[0] = APP_MEAS_MEAN;
    settings->measurements[1] = APP_MEAS_VPP;
    settings->measurements[2] = APP_MEAS_RMS;
    settings->measurements[3] = APP_MEAS_FREQUENCY;
    settings->window_width = 1024;
    settings->window_height = 600;
    settings->controls_visible = true;

    for (unsigned ch = 0; ch < WAVEFORM_MAX_CHANNELS; ++ch)
        settings->channel_expanded[ch] = settings->display.channels[ch].visible;
}

bool app_settings_validate(const app_settings_t *s)
{
    const double half = WAVEFORM_CURSOR_VERTICAL_DIVISIONS / 2.0;
    if (!s || !valid_range(s->display.seconds_per_div) ||
        !in_range(s->display.horizontal_position_div, 0,
            WAVEFORM_CURSOR_HORIZONTAL_DIVISIONS) ||
        s->trigger_source >= WAVEFORM_MAX_CHANNELS ||
        !in_range(s->trigger_level_volts, -MAX_TRIGGER_VOLTS, MAX_TRIGGER_VOLTS) ||
        s->window_width < 320 || s->window_width > WINDOW_MAX ||
        s->window_height < 240 || s->window_height > WINDOW_MAX ||
        s->cursors.voltage_channel >= WAVEFORM_MAX_CHANNELS ||
        (s->cursors.voltage_enabled &&
         !s->display.channels[s->cursors.voltage_channel].visible))
        return false;

    for (unsigned ch = 0; ch < WAVEFORM_MAX_CHANNELS; ++ch) {
        const waveform_channel_display_t *channel = &s->display.channels[ch];
        if (!valid_range(channel->volts_per_div) ||
            !in_range(channel->zero_position_div, -half, half) ||
            !waveform_probe_factor_valid(channel->probe_factor) ||
            (s->channel_expanded[ch] && !channel->visible))
            return false;
    }

    for (unsigned i = 0; i < WAVEFORM_CURSOR_COUNT; ++i) {
        if (!in_range(s->cursors.time_div[i], 0,
                WAVEFORM_CURSOR_HORIZONTAL_DIVISIONS) ||
            !in_range(s->cursors.voltage_div[i], -half, half))
            return false;
    }

    for (unsigned i = 0; i < APP_SETTINGS_MEASUREMENT_SLOTS; ++i)
        if ((unsigned)s->measurements[i] >= APP_MEAS_COUNT)
            return false;

    return true;
}

char *app_settings_default_path(void)
{
    return g_build_filename(g_get_user_config_dir(), SCOPE_APP_DIRECTORY,
        "settings.ini", NULL);
}

bool app_settings_migrate_legacy(GError **error)
{
    char *legacy = g_build_filename(g_get_user_config_dir(),
        SCOPE_LEGACY_DIRECTORY, "settings.ini", NULL);
    char *destination = app_settings_default_path();
    bool ok = app_storage_migrate_file(legacy, destination, error);
    g_free(destination);
    g_free(legacy);
    return ok;
}

static bool invalid(GError **error, const char *message)
{
    g_set_error_literal(error, G_KEY_FILE_ERROR, G_KEY_FILE_ERROR_INVALID_VALUE,
        message);
    return false;
}

/* For both read and write, reject unsupported or malformed existing files.
 * Missing files are normal on first startup.
 */
static bool read_file(GKeyFile *file, const char *path, GError **error)
{
    GError *local = NULL;

    if (!g_key_file_load_from_file(file, path,
            G_KEY_FILE_KEEP_COMMENTS | G_KEY_FILE_KEEP_TRANSLATIONS, &local)) {
        if (g_error_matches(local, G_FILE_ERROR, G_FILE_ERROR_NOENT)) {
            g_clear_error(&local);
            return true;
        }

        g_propagate_error(error, local);
        return false;
    }

    int version = g_key_file_get_integer(file, "File", "version", &local);

    if (local || version != SETTINGS_VERSION) {
        g_clear_error(&local);
        return invalid(error, "Unsupported or missing settings file version");
    }

    return true;
}

static bool get_bool(GKeyFile *file, const char *group, const char *key, bool fallback)
{
    GError *error = NULL;
    gboolean value = g_key_file_get_boolean(file, group, key, &error);
    if (!error)
        return value != FALSE;
    g_clear_error(&error);
    return fallback;
}

static int get_int(GKeyFile *file, const char *group, const char *key,
    int fallback, int low, int high)
{
    GError *error = NULL;
    int value = g_key_file_get_integer(file, group, key, &error);
    if (!error && value >= low && value <= high)
        return value;
    g_clear_error(&error);
    return fallback;
}

static double get_double(GKeyFile *file, const char *group, const char *key,
    double fallback, double low, double high)
{
    GError *error = NULL;
    double value = g_key_file_get_double(file, group, key, &error);
    if (!error && in_range(value, low, high))
        return value;
    g_clear_error(&error);
    return fallback;
}

static double get_range(GKeyFile *file, const char *group, const char *key,
    double fallback)
{
    GError *error = NULL;
    double value = g_key_file_get_double(file, group, key, &error);
    bool valid = !error && valid_range(value);
    g_clear_error(&error);
    return valid ? value : fallback;
}

static app_measurement_t get_measurement(GKeyFile *file, const char *group,
    const char *key, app_measurement_t fallback)
{
    char *name = g_key_file_get_string(file, group, key, NULL);
    if (!name)
        return fallback;

    for (unsigned i = 0; i < APP_MEAS_COUNT; ++i)
        if (!strcmp(name, measurement_names[i])) {
            g_free(name);
            return (app_measurement_t)i;
        }

    g_free(name);
    return fallback;
}

static bool profile_valid(const char *name)
{
    if (!name || !*name || strlen(name) > 32 || !strcmp(name, "File"))
        return false;

    for (const char *p = name; *p; ++p) {
        if (!((*p >= 'A' && *p <= 'Z') ||
              (*p >= 'a' && *p <= 'z') ||
              (*p >= '0' && *p <= '9') || *p == '_' || *p == '-'))
            return false;
    }
    return true;
}

static void read_profile(GKeyFile *f, const char *root, app_settings_t *s)
{
    char group[48], key[24];
    const double half = WAVEFORM_CURSOR_VERTICAL_DIVISIONS / 2.0;

    s->display.seconds_per_div = get_range(f, root, "seconds-per-div",
        s->display.seconds_per_div);
    s->display.horizontal_position_div = get_double(f, root, "horizontal-position",
        s->display.horizontal_position_div, 0, WAVEFORM_CURSOR_HORIZONTAL_DIVISIONS);
    s->trigger_source = (unsigned)get_int(f, root, "trigger-source",
        (int)s->trigger_source + 1, 1, WAVEFORM_MAX_CHANNELS) - 1;
    s->trigger_level_volts = get_double(f, root, "trigger-level-volts",
        s->trigger_level_volts, -MAX_TRIGGER_VOLTS, MAX_TRIGGER_VOLTS);
    s->trigger_falling = get_bool(f, root, "trigger-falling", s->trigger_falling);
    s->trigger_normal = get_bool(f, root, "trigger-normal", s->trigger_normal);

    for (unsigned ch = 0; ch < WAVEFORM_MAX_CHANNELS; ++ch) {
        waveform_channel_display_t *c = &s->display.channels[ch];
        g_snprintf(group, sizeof(group), "%s.Channel%u", root, ch + 1);
        const bool default_visible = c->visible;
        c->visible = get_bool(f, group, "enabled", c->visible);
        c->volts_per_div = get_range(f, group, "volts-per-div",
            c->volts_per_div);
        c->zero_position_div = get_double(f, group, "zero-position",
            c->zero_position_div, -half, half);
        unsigned factor = (unsigned)get_int(f, group, "probe",
            (int)c->probe_factor, 1, 100);
        if (waveform_probe_factor_valid(factor))
            c->probe_factor = factor;
        s->bandwidth_limit[ch] = get_bool(f, group, "bandwidth-limit",
            s->bandwidth_limit[ch]);
        s->channel_expanded[ch] = c->visible &&
            get_bool(f, group, "expanded",
                default_visible == c->visible ? s->channel_expanded[ch] : c->visible);
    }

    g_snprintf(group, sizeof(group), "%s.Cursors", root);
    s->cursors.time_enabled = get_bool(f, group, "time-enabled", s->cursors.time_enabled);
    s->cursors.voltage_channel = (unsigned)get_int(f, group, "voltage-channel",
        (int)s->cursors.voltage_channel + 1, 1, WAVEFORM_MAX_CHANNELS) - 1;
    s->cursors.voltage_enabled =
        s->display.channels[s->cursors.voltage_channel].visible &&
        get_bool(f, group, "voltage-enabled", s->cursors.voltage_enabled);

    for (unsigned i = 0; i < WAVEFORM_CURSOR_COUNT; ++i) {
        g_snprintf(key, sizeof(key), "time-%u", i + 1);
        s->cursors.time_div[i] = get_double(f, group, key, s->cursors.time_div[i],
            0, WAVEFORM_CURSOR_HORIZONTAL_DIVISIONS);
        g_snprintf(key, sizeof(key), "voltage-%u", i + 1);
        s->cursors.voltage_div[i] = get_double(f, group, key, s->cursors.voltage_div[i],
            -half, half);
    }

    g_snprintf(group, sizeof(group), "%s.Measurements", root);
    s->measurements_visible = get_bool(f, group, "visible", s->measurements_visible);
    for (unsigned i = 0; i < APP_SETTINGS_MEASUREMENT_SLOTS; ++i) {
        g_snprintf(key, sizeof(key), "slot-%u", i + 1);
        s->measurements[i] = get_measurement(f, group, key, s->measurements[i]);
    }

    g_snprintf(group, sizeof(group), "%s.Window", root);
    s->window_width = get_int(f, group, "width", s->window_width, 320, WINDOW_MAX);
    s->window_height = get_int(f, group, "height", s->window_height, 240, WINDOW_MAX);
    s->window_maximized = get_bool(f, group, "maximized", s->window_maximized);
    s->controls_visible = get_bool(f, group, "controls-visible", s->controls_visible);
}

bool app_settings_load(const char *path, const char *profile,
    const app_settings_t *defaults, app_settings_t *settings, GError **error)
{
    if (!path || !*path || !settings || !profile_valid(profile) ||
        !app_settings_validate(defaults))
        return invalid(error, "Invalid settings load arguments");

    GKeyFile *file = g_key_file_new();
    app_settings_t candidate = *defaults;
    bool ok = read_file(file, path, error);

    if (ok) {
        read_profile(file, profile, &candidate);
        if (!app_settings_validate(&candidate))
            ok = invalid(error, "Invalid normalized settings");
        else
            *settings = candidate;
    }

    g_key_file_unref(file);
    return ok;
}

static void write_profile(GKeyFile *f, const char *root, const app_settings_t *s)
{
    char group[48], key[24];

    g_key_file_set_integer(f, "File", "version", SETTINGS_VERSION);
    g_key_file_set_double(f, root, "seconds-per-div", s->display.seconds_per_div);
    g_key_file_set_double(f, root, "horizontal-position",
        s->display.horizontal_position_div);
    g_key_file_set_integer(f, root, "trigger-source", (int)s->trigger_source + 1);
    g_key_file_set_double(f, root, "trigger-level-volts", s->trigger_level_volts);
    g_key_file_set_boolean(f, root, "trigger-falling", s->trigger_falling);
    g_key_file_set_boolean(f, root, "trigger-normal", s->trigger_normal);

    for (unsigned ch = 0; ch < WAVEFORM_MAX_CHANNELS; ++ch) {
        const waveform_channel_display_t *c = &s->display.channels[ch];
        g_snprintf(group, sizeof(group), "%s.Channel%u", root, ch + 1);
        g_key_file_set_boolean(f, group, "enabled", c->visible);
        g_key_file_set_double(f, group, "volts-per-div", c->volts_per_div);
        g_key_file_set_double(f, group, "zero-position", c->zero_position_div);
        g_key_file_set_integer(f, group, "probe", (int)c->probe_factor);
        g_key_file_set_boolean(f, group, "bandwidth-limit", s->bandwidth_limit[ch]);
        g_key_file_set_boolean(f, group, "expanded", s->channel_expanded[ch]);
    }

    g_snprintf(group, sizeof(group), "%s.Cursors", root);
    g_key_file_set_boolean(f, group, "time-enabled", s->cursors.time_enabled);
    g_key_file_set_integer(f, group, "voltage-channel", (int)s->cursors.voltage_channel + 1);
    g_key_file_set_boolean(f, group, "voltage-enabled", s->cursors.voltage_enabled);
    for (unsigned i = 0; i < WAVEFORM_CURSOR_COUNT; ++i) {
        g_snprintf(key, sizeof(key), "time-%u", i + 1);
        g_key_file_set_double(f, group, key, s->cursors.time_div[i]);
        g_snprintf(key, sizeof(key), "voltage-%u", i + 1);
        g_key_file_set_double(f, group, key, s->cursors.voltage_div[i]);
    }

    g_snprintf(group, sizeof(group), "%s.Measurements", root);
    g_key_file_set_boolean(f, group, "visible", s->measurements_visible);
    for (unsigned i = 0; i < APP_SETTINGS_MEASUREMENT_SLOTS; ++i) {
        g_snprintf(key, sizeof(key), "slot-%u", i + 1);
        g_key_file_set_string(f, group, key, measurement_names[s->measurements[i]]);
    }

    g_snprintf(group, sizeof(group), "%s.Window", root);
    g_key_file_set_integer(f, group, "width", s->window_width);
    g_key_file_set_integer(f, group, "height", s->window_height);
    g_key_file_set_boolean(f, group, "maximized", s->window_maximized);
    g_key_file_set_boolean(f, group, "controls-visible", s->controls_visible);
}

bool app_settings_save(const char *path, const char *profile,
    const app_settings_t *settings, GError **error)
{
    if (!path || !*path || !profile_valid(profile) ||
        !app_settings_validate(settings))
        return invalid(error, "Invalid settings save arguments");

    GKeyFile *file = g_key_file_new();
    bool ok = read_file(file, path, error);

    if (ok) {
        write_profile(file, profile, settings);
        gsize length = 0;
        char *contents = g_key_file_to_data(file, &length, error);
        ok = contents != NULL;

        if (ok) {
            char *directory = g_path_get_dirname(path);
            if (g_mkdir_with_parents(directory, 0700) != 0) {
                int saved_errno = errno;
                g_set_error(error, G_FILE_ERROR, g_file_error_from_errno(saved_errno),
                    "Cannot create settings directory '%s': %s",
                    directory, g_strerror(saved_errno));
                ok = false;
            }
            g_free(directory);
        }

        if (ok) {
#if GLIB_CHECK_VERSION(2, 66, 0)
            ok = g_file_set_contents_full(path, contents, (gssize)length,
                G_FILE_SET_CONTENTS_CONSISTENT | G_FILE_SET_CONTENTS_DURABLE,
                0600, error);
#else
            ok = g_file_set_contents(path, contents, (gssize)length, error);
#endif
        }
        g_free(contents);
    }

    g_key_file_unref(file);
    return ok;
}
