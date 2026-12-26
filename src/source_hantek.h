#ifndef SOURCE_HANTEK_H
#define SOURCE_HANTEK_H

#include <stdbool.h>

#include "acquisition_source.h"
#include "hantek.h"


typedef struct {

    hantek_device_t *device;

    bool configured;
    bool channels_enabled;
    uint32_t capture_timeout_ms;

    uint8_t raw_buffer[HANTEK_MAX_FRAME_BYTES];

} source_hantek_t;


void source_hantek_init(
    source_hantek_t *source);

acquisition_source_t source_hantek_get_source(
    source_hantek_t *source);

#endif
