#include "app_settings.h"
#include "app_storage.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define CHECK(expr) do { \
    if (!(expr)) { \
        fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #expr); \
        exit(EXIT_FAILURE); \
    } \
} while (0)

static char *directory;
static char *path;

static void write_text(const char *text)
{
    GError *error = NULL;
    CHECK(g_file_set_contents(path, text, -1, &error));
    CHECK(!error);
}

static const char *profile(bool hantek)
{
    return hantek ? "Hantek" : "Simulator";
}

static void defaults_init(app_settings_t *s, bool hantek)
{
    app_settings_init(s, hantek ? .1 : .5, hantek ? 0x01 : 0x03);
}

static void load(bool hantek, app_settings_t *s)
{
    GError *error = NULL;
    app_settings_t defaults;
    defaults_init(&defaults, hantek);
    if (!app_settings_load(path, profile(hantek), &defaults, s, &error)) {
        fprintf(stderr, "Load: %s\n", error ? error->message : "unknown error");
        exit(EXIT_FAILURE);
    }
    CHECK(!error && app_settings_validate(s));
}

static void save(bool hantek, const app_settings_t *s)
{
    GError *error = NULL;
    if (!app_settings_save(path, profile(hantek), s, &error)) {
        fprintf(stderr, "Save: %s\n", error ? error->message : "unknown error");
        exit(EXIT_FAILURE);
    }
    CHECK(!error);
}

/* Compare fields rather than struct padding. */
static void equal(const app_settings_t *a, const app_settings_t *b)
{
    CHECK(a->display.seconds_per_div == b->display.seconds_per_div);
    CHECK(a->display.horizontal_position_div == b->display.horizontal_position_div);
    for (unsigned i = 0; i < WAVEFORM_MAX_CHANNELS; ++i) {
        const waveform_channel_display_t *x = &a->display.channels[i];
        const waveform_channel_display_t *y = &b->display.channels[i];
        CHECK(x->visible == y->visible && x->volts_per_div == y->volts_per_div &&
              x->zero_position_div == y->zero_position_div &&
              x->probe_factor == y->probe_factor);
        CHECK(a->bandwidth_limit[i] == b->bandwidth_limit[i]);
        CHECK(a->channel_expanded[i] == b->channel_expanded[i]);
    }
    CHECK(a->trigger_source == b->trigger_source &&
          a->trigger_level_volts == b->trigger_level_volts &&
          a->trigger_falling == b->trigger_falling &&
          a->trigger_normal == b->trigger_normal);
    CHECK(a->cursors.time_enabled == b->cursors.time_enabled &&
          a->cursors.voltage_enabled == b->cursors.voltage_enabled &&
          a->cursors.voltage_channel == b->cursors.voltage_channel);
    for (unsigned i = 0; i < WAVEFORM_CURSOR_COUNT; ++i) {
        CHECK(a->cursors.time_div[i] == b->cursors.time_div[i]);
        CHECK(a->cursors.voltage_div[i] == b->cursors.voltage_div[i]);
    }
    for (unsigned i = 0; i < APP_SETTINGS_MEASUREMENT_SLOTS; ++i)
        CHECK(a->measurements[i] == b->measurements[i]);
    CHECK(a->window_width == b->window_width &&
          a->window_height == b->window_height &&
          a->window_maximized == b->window_maximized &&
          a->controls_visible == b->controls_visible &&
          a->measurements_visible == b->measurements_visible);
}

static void test_defaults(void)
{
    app_settings_t hardware, simulator, loaded;
    defaults_init(&hardware, true);
    defaults_init(&simulator, false);
    CHECK(app_settings_validate(&hardware) && app_settings_validate(&simulator));
    CHECK(hardware.display.channels[0].volts_per_div == .1);
    CHECK(!hardware.display.channels[1].visible);
    CHECK(simulator.display.channels[0].volts_per_div == .5);
    CHECK(simulator.display.channels[1].visible);
    CHECK(hardware.measurements[0] == APP_MEAS_MEAN);
    CHECK(hardware.window_width == 1024 && !hardware.cursors.time_enabled);
    load(true, &loaded);
    equal(&hardware, &loaded);
    load(false, &loaded);
    equal(&simulator, &loaded);
    char *default_path = app_settings_default_path();
    char *expected = g_build_filename(g_get_user_config_dir(), "scope-gui",
        "settings.ini", NULL);
    CHECK(!strcmp(default_path, expected));
    g_free(default_path);
    g_free(expected);
    puts("test_defaults: PASS");
}

static app_settings_t customized(bool hantek)
{
    app_settings_t s;
    defaults_init(&s, hantek);
    s.display.seconds_per_div = hantek ? 20e-9 : 500e-6;
    s.display.horizontal_position_div = 7.25;
    for (unsigned i = 0; i < WAVEFORM_MAX_CHANNELS; ++i) {
        s.display.channels[i].visible = true;
        s.display.channels[i].volts_per_div = i % 2 ? .005 : 5;
        s.display.channels[i].zero_position_div = (double)i - 1.25;
        s.display.channels[i].probe_factor = i % 2 ? 100 : 10;
        s.bandwidth_limit[i] = i % 2 == 0;
        s.channel_expanded[i] = i % 2 != 0;
    }
    s.trigger_source = 3;
    s.trigger_level_volts = -.12345;
    s.trigger_falling = s.trigger_normal = true;
    s.cursors.time_enabled = s.cursors.voltage_enabled = true;
    s.cursors.voltage_channel = 2;
    s.cursors.time_div[0] = 9.25;
    s.cursors.time_div[1] = .125;
    s.cursors.voltage_div[0] = 3.5;
    s.cursors.voltage_div[1] = -2.25;
    s.measurements[0] = APP_MEAS_FALL;
    s.measurements[1] = APP_MEAS_DUTY;
    s.measurements[2] = APP_MEAS_AC_RMS;
    s.measurements[3] = APP_MEAS_POSITIVE_WIDTH;
    s.window_width = 1280;
    s.window_height = 720;
    s.window_maximized = true;
    s.controls_visible = false;
    s.measurements_visible = true;
    return s;
}

static void test_roundtrip(void)
{
    app_settings_t before = customized(true), after;
    save(true, &before);
    load(true, &after);
    equal(&before, &after);
    puts("test_roundtrip: PASS");
}

static void test_profiles(void)
{
    app_settings_t hardware = customized(true);
    app_settings_t simulator = customized(false), loaded;
    simulator.window_width = 700;
    save(false, &simulator);
    load(true, &loaded);
    equal(&hardware, &loaded);
    load(false, &loaded);
    equal(&simulator, &loaded);
    hardware.trigger_level_volts = .2;
    save(true, &hardware);
    load(false, &loaded);
    equal(&simulator, &loaded);
    load(true, &loaded);
    equal(&hardware, &loaded);
    puts("test_profiles: PASS");
}

static void test_partial_invalid(void)
{
    write_text("[File]\nversion=1\n"
        "[Hantek]\nseconds-per-div=0.00050000000000001\n"
        "horizontal-position=99\ntrigger-source=9\ntrigger-level-volts=nan\n"
        "trigger-normal=true\n"
        "[Hantek.Channel1]\nenabled=false\nexpanded=true\nprobe=20\n"
        "volts-per-div=0.3\nzero-position=99\nbandwidth-limit=maybe\n"
        "[Hantek.Cursors]\ntime-enabled=true\nvoltage-enabled=true\n"
        "voltage-channel=1\ntime-1=-5\ntime-2=9.5\nvoltage-2=inf\n"
        "[Hantek.Measurements]\nslot-1=bogus\nslot-2=rise\n"
        "[Hantek.Window]\nwidth=-5\nheight=800\ncontrols-visible=false\n");
    app_settings_t s;
    load(true, &s);
    CHECK(s.display.seconds_per_div == 0.00050000000000001);
    CHECK(s.display.horizontal_position_div == 5);
    CHECK(s.trigger_source == 0 && s.trigger_level_volts == 0 && s.trigger_normal);
    CHECK(!s.display.channels[0].visible && !s.channel_expanded[0]);
    CHECK(s.display.channels[0].probe_factor == 1);
    CHECK(s.display.channels[0].volts_per_div == .3);
    CHECK(s.display.channels[0].zero_position_div == 0);
    CHECK(!s.bandwidth_limit[0]);
    CHECK(s.cursors.time_enabled && !s.cursors.voltage_enabled);
    CHECK(s.cursors.time_div[0] == 2.5 && s.cursors.time_div[1] == 9.5);
    CHECK(s.cursors.voltage_div[1] == 2);
    CHECK(s.measurements[0] == APP_MEAS_MEAN && s.measurements[1] == APP_MEAS_RISE);
    CHECK(s.window_width == 1024 && s.window_height == 800 && !s.controls_visible);
    puts("test_partial_invalid: PASS");
}

static void test_backend_independent_ranges(void)
{
    app_settings_t before = customized(true), after;
    before.display.seconds_per_div = 7e-6;
    before.display.channels[0].volts_per_div = .075;
    before.display.channels[1].volts_per_div = .3;
    CHECK(app_settings_validate(&before));
    save(true, &before);
    load(true, &after);
    equal(&before, &after);

    write_text("[File]\nversion=1\n"
        "[Hantek]\nseconds-per-div=0\n"
        "[Hantek.Channel1]\nvolts-per-div=-1\n");
    load(true, &after);
    defaults_init(&before, true);
    CHECK(after.display.seconds_per_div == before.display.seconds_per_div);
    CHECK(after.display.channels[0].volts_per_div ==
          before.display.channels[0].volts_per_div);
    puts("test_backend_independent_ranges: PASS");
}

static void test_all_disabled(void)
{
    app_settings_t s = customized(true), loaded;
    for (unsigned ch = 0; ch < WAVEFORM_MAX_CHANNELS; ++ch) {
        s.display.channels[ch].visible = false;
        s.channel_expanded[ch] = false;
    }
    s.cursors.voltage_enabled = false;
    save(true, &s);
    load(true, &loaded);
    equal(&s, &loaded);
    puts("test_all_disabled: PASS");
}

static void test_unknown_keys(void)
{
    write_text("# retain comment\n[File]\nversion=1\n"
        "[Extra]\nmy-key=preserved\n"
        "[Hantek]\nother-setting=keep-me\n");
    app_settings_t s = customized(true);
    save(true, &s);
    char *contents = NULL;
    CHECK(g_file_get_contents(path, &contents, NULL, NULL));
    CHECK(strstr(contents, "retain comment"));
    CHECK(strstr(contents, "my-key=preserved"));
    CHECK(strstr(contents, "other-setting=keep-me"));
    g_free(contents);
    puts("test_unknown_keys: PASS");
}

static void test_transactional_errors(void)
{
    static const char * const bad[] = {
        "not an ini file\n",
        "[File]\nversion=100\n",
        "[Hantek]\nseconds-per-div=0.1\n"
    };
    app_settings_t expected = customized(true), s;
    for (unsigned i = 0; i < G_N_ELEMENTS(bad); ++i) {
        write_text(bad[i]);
        s = expected;
        GError *error = NULL;
        CHECK(!app_settings_load(path, "Hantek", &expected, &s, &error) && error);
        g_clear_error(&error);
        equal(&s, &expected);
        CHECK(!app_settings_save(path, "Hantek", &s, &error) && error);
        g_clear_error(&error);
        char *contents = NULL;
        CHECK(g_file_get_contents(path, &contents, NULL, NULL));
        CHECK(!strcmp(contents, bad[i]));
        g_free(contents);
    }
    puts("test_transactional_errors: PASS");
}

static void test_validation(void)
{
    app_settings_t s = customized(true), loaded;
    CHECK(!app_settings_validate(NULL));
    write_text("[File]\nversion=1\n");
    s.display.seconds_per_div = NAN;
    CHECK(!app_settings_validate(&s));
    CHECK(!app_settings_save(path, "Hantek", &s, NULL));
    s = customized(true);
    s.cursors.voltage_channel = WAVEFORM_MAX_CHANNELS;
    CHECK(!app_settings_validate(&s));
    s = customized(true);
    s.measurements[0] = APP_MEAS_COUNT;
    CHECK(!app_settings_validate(&s));
    s = customized(true);
    CHECK(!app_settings_load(NULL, "Hantek", &s, &loaded, NULL));
    CHECK(!app_settings_load(path, "Hantek", &s, NULL, NULL));
    CHECK(!app_settings_save(path, "Hantek", NULL, NULL));
    puts("test_validation: PASS");
}

static void test_named_profiles(void)
{
    /* Third backend, no special-case code in the settings parser. */
    const char *name = "atlas-v2";
    app_settings_t defaults, loaded, hardware, simulator;
    app_settings_init(&defaults, .075, 0x01);
    defaults.channel_expanded[0] = false;
    CHECK(app_settings_validate(&defaults));
    hardware = customized(true);
    simulator = customized(false);
    save(true, &hardware);
    save(false, &simulator);

    CHECK(app_settings_load(path, name, &defaults, &loaded, NULL));
    equal(&defaults, &loaded);

    loaded.window_width = 853;
    loaded.display.channels[0].volts_per_div = .125;
    CHECK(app_settings_save(path, name, &loaded, NULL));
    app_settings_t expected = loaded;
    CHECK(app_settings_load(path, name, &defaults, &loaded, NULL));
    equal(&expected, &loaded);
    load(true, &loaded);
    equal(&hardware, &loaded);
    load(false, &loaded);
    equal(&simulator, &loaded);

    /* The maximum name length must not truncate derived group names. */
    const char *long_name = "abcdefghijklmnopqrstuvwxyz012345";
    CHECK(strlen(long_name) == 32);
    CHECK(app_settings_save(path, long_name, &expected, NULL));
    CHECK(app_settings_load(path, long_name, &defaults, &loaded, NULL));
    equal(&expected, &loaded);

    /* Alias defaults/output as in the application startup. */
    loaded = defaults;
    CHECK(app_settings_load(path, name, &loaded, &loaded, NULL));
    equal(&expected, &loaded);
    puts("test_named_profiles: PASS");
}

static void test_invalid_profiles(void)
{
    static const char *const bad[] = {
        NULL, "", "File", "a.b", "a b", "a[b]", "a\nb",
        "abcdefghijklmnopqrstuvwxyz0123456"
    };
    app_settings_t defaults = customized(true), loaded = defaults;
    char *before = NULL;
    CHECK(g_file_get_contents(path, &before, NULL, NULL));

    for (unsigned i = 0; i < G_N_ELEMENTS(bad); ++i) {
        GError *error = NULL;
        CHECK(!app_settings_load(path, bad[i], &defaults, &loaded, &error));
        CHECK(error);
        g_clear_error(&error);
        equal(&defaults, &loaded);
        CHECK(!app_settings_save(path, bad[i], &defaults, &error));
        CHECK(error);
        g_clear_error(&error);
    }
    CHECK(!app_settings_load(path, "Atlas", NULL, &loaded, NULL));
    app_settings_t invalid_defaults = defaults;
    invalid_defaults.window_width = 0;
    CHECK(!app_settings_load(path, "Atlas", &invalid_defaults, &loaded, NULL));
    equal(&defaults, &loaded);
    char *after = NULL;
    CHECK(g_file_get_contents(path, &after, NULL, NULL));
    CHECK(!strcmp(before, after));
    g_free(before);
    g_free(after);
    puts("test_invalid_profiles: PASS");
}

static void test_legacy_migration(void)
{
    const char *contents = "[File]\nversion=1\n"
        "[Hantek.Window]\nwidth=1200\n"
        "[Simulator.Window]\nwidth=800\n"
        "[Unknown]\nvalue=keep\n";
    char *old_dir = g_build_filename(directory, "hantek-gui", NULL);
    char *legacy = g_build_filename(old_dir, "settings.ini", NULL);
    char *destination = app_settings_default_path();
    char *new_dir = g_path_get_dirname(destination);

    /* Missing old and new paths must not create anything. */
    CHECK(app_settings_migrate_legacy(NULL));
    char *readback = NULL;
    CHECK(!g_file_get_contents(destination, &readback, NULL, NULL));
    CHECK(g_mkdir_with_parents(old_dir, 0700) == 0);
    CHECK(g_file_set_contents(legacy, contents, -1, NULL));

    CHECK(app_settings_migrate_legacy(NULL));
    CHECK(g_file_get_contents(destination, &readback, NULL, NULL));
    CHECK(!strcmp(contents, readback));
    g_free(readback);

    app_settings_t defaults, loaded;
    defaults_init(&defaults, true);
    CHECK(app_settings_load(destination, "Hantek", &defaults, &loaded, NULL));
    CHECK(loaded.window_width == 1200);
    defaults_init(&defaults, false);
    CHECK(app_settings_load(destination, "Simulator", &defaults, &loaded, NULL));
    CHECK(loaded.window_width == 800);
    loaded.window_width = 900;
    CHECK(app_settings_save(destination, "Simulator", &loaded, NULL));
    CHECK(app_settings_migrate_legacy(NULL));
    CHECK(app_settings_load(destination, "Simulator", &defaults, &loaded, NULL));
    CHECK(loaded.window_width == 900);

    /* Original must remain unchanged, including both profiles. */
    CHECK(g_file_get_contents(legacy, &readback, NULL, NULL));
    CHECK(!strcmp(contents, readback));
    g_free(readback);

    CHECK(unlink(destination) == 0);
    /* Invalid legacy inputs fail without creating a destination. */
    GError *error = NULL;
    CHECK(!app_storage_migrate_file(old_dir, destination, &error));
    CHECK(error);
    g_clear_error(&error);
    CHECK(!g_file_get_contents(destination, &readback, NULL, NULL));

    CHECK(unlink(legacy) == 0);
    CHECK(rmdir(old_dir) == 0);
    CHECK(rmdir(new_dir) == 0);
    g_free(old_dir);
    g_free(legacy);
    g_free(destination);
    g_free(new_dir);
    puts("test_legacy_migration: PASS");
}

int main(void)
{
    GError *error = NULL;
    directory = g_dir_make_tmp("scope-settings-XXXXXX", &error);
    CHECK(directory && !error);
    CHECK(g_setenv("XDG_CONFIG_HOME", directory, TRUE));
    char *parent = g_build_filename(directory, "nested", NULL);
    path = g_build_filename(parent, "settings.ini", NULL);
    test_defaults();
    test_roundtrip();
    test_profiles();
    test_partial_invalid();
    test_backend_independent_ranges();
    test_all_disabled();
    test_unknown_keys();
    test_transactional_errors();
    test_validation();
    test_named_profiles();
    test_invalid_profiles();
    test_legacy_migration();
    CHECK(unlink(path) == 0);
    CHECK(rmdir(parent) == 0);
    CHECK(rmdir(directory) == 0);
    g_free(path);
    g_free(parent);
    g_free(directory);
    puts("\nAll application settings tests passed.");
    return EXIT_SUCCESS;
}
