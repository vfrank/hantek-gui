#ifndef SOURCE_MOCK_H
#define SOURCE_MOCK_H

#include <glib.h>

#include "acquisition_source.h"


typedef struct {

    gint open_calls;
    gint close_calls;
    gint configure_calls;
    gint capture_calls;
    gint capture_blocked;
    gint calibration_calls;
    gint calibration_kind;
    gint calibration_blocked;

    gint next_open_error;
    gint next_configure_error;
    gint next_capture_error;
    gint next_calibration_error;
    gint next_save_error;
    gint next_calibration_recovery;

    /* Worker-owned runtime/persisted mock calibration coverage. */
    unsigned zero_count;
    unsigned saved_zero_count;

    bool opened;
    bool configured;

    acquisition_config_t config;

} source_mock_t;


void source_mock_init(
    source_mock_t *mock);

acquisition_source_t source_mock_get_source(
    source_mock_t *mock);

#endif
