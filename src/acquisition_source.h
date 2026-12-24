#ifndef ACQUISITION_SOURCE_H
#define ACQUISITION_SOURCE_H

#include <stdint.h>

#include "acquisition_config.h"
#include "waveform_data.h"


typedef enum {
    ACQUISITION_OK = 0,

    ACQUISITION_ERR_INVALID_PARAMETER = -1,
    ACQUISITION_ERR_INVALID_STATE = -2,
    ACQUISITION_ERR_TIMEOUT = -3,
    ACQUISITION_ERR_IO = -4,
    ACQUISITION_ERR_DISCONNECTED = -5,
    ACQUISITION_ERR_UNSUPPORTED = -6

} acquisition_result_t;


typedef struct {

    int (*open)(
        void *context);

    void (*close)(
        void *context);

    int (*configure)(
        void *context,
        const acquisition_config_t *config);

    int (*capture)(
        void *context,
        waveform_data_t *frame,
        uint32_t timeout_ms);

} acquisition_source_ops_t;


typedef struct {

    const acquisition_source_ops_t *ops;

    void *context;

} acquisition_source_t;


static inline bool acquisition_source_validate(
    const acquisition_source_t *source)
{
    return source &&
           source->context &&
           source->ops &&
           source->ops->open &&
           source->ops->close &&
           source->ops->configure &&
           source->ops->capture;
}

#endif
