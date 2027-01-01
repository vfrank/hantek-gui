#ifndef ACQUISITION_SOURCE_H
#define ACQUISITION_SOURCE_H

#include <stdint.h>

#include "acquisition_config.h"
#include "acquisition_capabilities.h"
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


typedef enum {

    ACQUISITION_CALIBRATION_QUICK = 0,
    ACQUISITION_CALIBRATION_FULL

} acquisition_calibration_kind_t;


/* Hardware-side outcome, even if calibration or saving fails. */
typedef struct {

    bool committed;
    bool saved;
    bool recovery_required;

    /* Native error, if the backend supplies one. */
    int device_error;

} acquisition_calibration_result_t;


/* Runtime zero table snapshot, independent of libhantek.
 * Mode index: 0 = 1, 1 = 2, 2 = 4; BW index: 0 = OFF, 1 = ON.
 */
typedef struct {
    bool available;
    bool unsaved;
    unsigned valid_coefficients;
    unsigned total_coefficients;
    unsigned valid_by_mode_bw[3][2];
    int64_t timestamp;
} acquisition_zero_status_t;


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

    /*
     * Optional. Called only by the acquisition worker.
     * All inputs must already be grounded.
     * Must leave the source safe to configure again, unless
     * recovery_required is reported. No capture may be in progress.
     */
    int (*calibrate)(
        void *context,
        acquisition_calibration_kind_t kind,
        acquisition_calibration_result_t *result);

    /* Optional, read-only, worker thread only, after open/calibration.
     * Return true and fill coverage/timestamp when available.
     * The worker owns the available and unsaved flags.
     */
    bool (*get_zero_status)(
        void *context,
        acquisition_zero_status_t *status);

} acquisition_source_ops_t;


typedef struct {

    const acquisition_source_ops_t *ops;

    void *context;

    /* Optional for low-level sources and test doubles. The registry
     * requires it for user-selectable backends. The descriptor and its
     * arrays remain immutable and valid for the source context lifetime.
     */
    const acquisition_capabilities_t *capabilities;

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

static inline const acquisition_capabilities_t *
acquisition_source_get_capabilities(const acquisition_source_t *source)
{
    return acquisition_source_validate(source) ? source->capabilities : NULL;
}

#endif
