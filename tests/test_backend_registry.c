#include "backend_registry.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "%s:%d: CHECK failed: %s\n", \
                __FILE__, __LINE__, #condition); \
        exit(EXIT_FAILURE); \
    } \
} while (0)

static void test_registry(void)
{
    CHECK(backend_count() ==
          (size_t)(SCOPE_BACKEND_SIMULATOR + SCOPE_BACKEND_HANTEK));
    CHECK(backend_at(backend_count()) == NULL);
    CHECK(backend_find(NULL) == NULL);
    CHECK(backend_preferences(NULL) == NULL);
    CHECK(backend_find("") == NULL);
    CHECK(backend_find("unknown") == NULL);
    CHECK((backend_find("simulator") != NULL) ==
          (SCOPE_BACKEND_SIMULATOR != 0));
    CHECK((backend_find("hantek") != NULL) ==
          (SCOPE_BACKEND_HANTEK != 0));

    for (size_t i = 0; i < backend_count(); ++i) {
        const backend_descriptor_t *backend = backend_at(i);
        CHECK(backend != NULL);
        CHECK(backend_id(backend) && *backend_id(backend));
        CHECK(backend_label(backend) && *backend_label(backend));
        CHECK(backend_find(backend_id(backend)) == backend);
        const backend_preferences_t *prefs = backend_preferences(backend);
        CHECK(prefs && prefs->profile && *prefs->profile);
        if (!strcmp(backend_id(backend), "hantek")) {
            CHECK(!strcmp(prefs->profile, "Hantek"));
            CHECK(prefs->first_channel_volts_per_div == .1);
            CHECK(prefs->enabled_channel_mask == 0x01);
        } else if (!strcmp(backend_id(backend), "simulator")) {
            CHECK(!strcmp(prefs->profile, "Simulator"));
            CHECK(prefs->first_channel_volts_per_div == .5);
            CHECK(prefs->enabled_channel_mask == 0x03);
        }
        for (size_t j = 0; j < i; ++j)
            CHECK(strcmp(prefs->profile,
                  backend_preferences(backend_at(j))->profile) != 0);
        for (size_t j = 0; j < i; ++j)
            CHECK(strcmp(backend_id(backend), backend_id(backend_at(j))) != 0);
    }
    puts("test_registry: PASS");
}

static void test_selection(void)
{
    const backend_descriptor_t *selected = NULL;
    CHECK(backend_select(NULL, false, &selected) == BACKEND_SELECTION_OK);
    CHECK(selected == backend_at(0));
    CHECK(strcmp(backend_id(selected),
          SCOPE_BACKEND_SIMULATOR ? "simulator" : "hantek") == 0);

    CHECK(backend_select("unknown", false, &selected) ==
          BACKEND_SELECTION_UNAVAILABLE);
    CHECK(selected == NULL);
    CHECK(backend_select("simulator", true, &selected) ==
          BACKEND_SELECTION_CONFLICT);
    CHECK(selected == NULL);

    for (size_t i = 0; i < backend_count(); ++i) {
        CHECK(backend_select(backend_id(backend_at(i)), false, &selected)
              == BACKEND_SELECTION_OK);
        CHECK(selected == backend_at(i));
    }
    CHECK(backend_select("simulator", false, &selected) ==
          (SCOPE_BACKEND_SIMULATOR ? BACKEND_SELECTION_OK :
                                    BACKEND_SELECTION_UNAVAILABLE));
    CHECK(selected == backend_find("simulator"));
    CHECK(backend_select("hantek", false, &selected) ==
          (SCOPE_BACKEND_HANTEK ? BACKEND_SELECTION_OK :
                                 BACKEND_SELECTION_UNAVAILABLE));
    CHECK(selected == backend_find("hantek"));
    CHECK(backend_select(NULL, true, &selected) ==
          (SCOPE_BACKEND_HANTEK ? BACKEND_SELECTION_OK :
                                 BACKEND_SELECTION_UNAVAILABLE));
    CHECK(selected == backend_find("hantek"));
    CHECK(backend_select("hantek", true, &selected) ==
          (SCOPE_BACKEND_HANTEK ? BACKEND_SELECTION_OK :
                                 BACKEND_SELECTION_UNAVAILABLE));
    CHECK(selected == backend_find("hantek"));
    puts("test_selection: PASS");
}

static void test_instances(void)
{
    CHECK(backend_instance_create(NULL) == NULL);
    CHECK(backend_instance_source(NULL) == NULL);
    CHECK(acquisition_source_get_capabilities(NULL) == NULL);
    backend_instance_destroy(NULL);

    for (size_t i = 0; i < backend_count(); ++i) {
        const backend_descriptor_t *backend = backend_at(i);
        backend_instance_t *a = backend_instance_create(backend);
        backend_instance_t *b = backend_instance_create(backend);
        CHECK(a && b);
        const acquisition_source_t *sa = backend_instance_source(a);
        const acquisition_source_t *sb = backend_instance_source(b);
        CHECK(acquisition_source_validate(sa));
        CHECK(acquisition_source_validate(sb));
        CHECK(sa->context != sb->context);
        CHECK(sa->ops == sb->ops);

        const acquisition_capabilities_t *caps =
            acquisition_source_get_capabilities(sa);
        CHECK(acquisition_capabilities_validate(caps));
        CHECK(caps == acquisition_source_get_capabilities(sb));
        CHECK(caps->channel_count == 4);
        CHECK(caps->volts_per_div.count == 12);
        CHECK(caps->volts_per_div.values[0] == 0.002);
        CHECK(caps->volts_per_div.values[11] == 10.0);
        CHECK(caps->seconds_per_div.count == 36);
        CHECK(caps->seconds_per_div.values[0] == 2e-9);
        CHECK(caps->seconds_per_div.values[35] == 1000.0);

        /* Worker-level mocks and non-registered sources still work
         * without capability metadata. */
        acquisition_source_t bare = *sa;
        bare.capabilities = NULL;
        CHECK(acquisition_source_validate(&bare));
        CHECK(acquisition_source_get_capabilities(&bare) == NULL);

        /* No device is opened by creating an instance.
         * Calibration is optional, not a requirement of the registry. */
        if (strcmp(backend_id(backend), "simulator") == 0) {
            CHECK(sa->ops->calibrate == NULL);
            CHECK(sa->ops->get_zero_status == NULL);
            CHECK(caps->adc_bits == 0);
            CHECK(!caps->bandwidth_limit);
            CHECK(caps->coupling_mask == ACQUISITION_CAP_COUPLING_DC);
            CHECK(!caps->trigger_source_selectable && !caps->trigger_level_adjustable);
            CHECK(caps->trigger_slope_mask == 0 && caps->trigger_sweep_mask == 0);
        } else if (strcmp(backend_id(backend), "hantek") == 0) {
            CHECK(caps->adc_bits == 8);
            CHECK(caps->bandwidth_limit);
            CHECK(caps->trigger_source_selectable && caps->trigger_level_adjustable);
            CHECK(caps->coupling_mask ==
                  (ACQUISITION_CAP_COUPLING_DC | ACQUISITION_CAP_COUPLING_AC));
            CHECK(caps->trigger_slope_mask ==
                  (ACQUISITION_CAP_SLOPE_RISING | ACQUISITION_CAP_SLOPE_FALLING));
            CHECK(caps->trigger_sweep_mask ==
                  (ACQUISITION_CAP_SWEEP_AUTO | ACQUISITION_CAP_SWEEP_NORMAL));
        }

        backend_instance_destroy(a);
        backend_instance_destroy(b);
    }
    puts("test_instances: PASS");
}

int main(void)
{
    test_registry();
    test_selection();
    test_instances();
    return EXIT_SUCCESS;
}
