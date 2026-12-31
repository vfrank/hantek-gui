#ifndef ACQUISITION_WORKER_H
#define ACQUISITION_WORKER_H

#include <stdbool.h>

#include "waveform_mailbox.h"
#include "acquisition_config.h"
#include "acquisition_source.h"

typedef struct acquisition_worker
    acquisition_worker_t;


typedef enum {
    ACQUISITION_STOPPED = 0,
    ACQUISITION_RUNNING,
    ACQUISITION_SINGLE

} acquisition_mode_t;

typedef enum {
    ACQUISITION_STATUS_STOPPED = 0,
    ACQUISITION_STATUS_WAITING,
    ACQUISITION_STATUS_TRIGGERED,
    ACQUISITION_STATUS_AUTO,
    ACQUISITION_STATUS_ERROR

} acquisition_status_t;


typedef enum {

    ACQUISITION_CALIBRATION_IDLE = 0,
    ACQUISITION_CALIBRATION_PENDING,
    ACQUISITION_CALIBRATION_RUNNING,
    ACQUISITION_CALIBRATION_SUCCEEDED,
    ACQUISITION_CALIBRATION_FAILED,
    ACQUISITION_CALIBRATION_CANCELLED

} acquisition_calibration_state_t;


typedef struct {

    acquisition_calibration_state_t state;
    acquisition_calibration_kind_t kind;

    /* Calibration/save error and separate configuration restore error. */
    int error;
    int restore_error;
    bool restore_attempted;
    acquisition_calibration_result_t result;

} acquisition_calibration_status_t;


/*
 * Lifecycle calls are owned by the application thread.
 * Request is asynchronous. Stop acquisition and ground the inputs
 * before requesting calibration. No cancellation of a running job.
 */
bool acquisition_worker_supports_calibration(
    acquisition_worker_t *worker);

int acquisition_worker_request_calibration(
    acquisition_worker_t *worker,
    acquisition_calibration_kind_t kind);

bool acquisition_worker_get_calibration_status(
    acquisition_worker_t *worker,
    acquisition_calibration_status_t *status);

/* Thread-safe cached snapshot; never performs device I/O.
 * Returns true for a valid query, even if status->available is false.
 */
bool acquisition_worker_get_zero_status(
    acquisition_worker_t *worker,
    acquisition_zero_status_t *status);

acquisition_worker_t *acquisition_worker_create(
    waveform_mailbox_t *mailbox,
    const acquisition_source_t *source);

int acquisition_worker_get_last_error(
    acquisition_worker_t *worker);

void acquisition_worker_destroy(
    acquisition_worker_t *worker);

/* Thread lifecycle. */

bool acquisition_worker_start(
    acquisition_worker_t *worker);

void acquisition_worker_stop(
    acquisition_worker_t *worker);

/* Acquisition control. */

void acquisition_worker_set_mode(
    acquisition_worker_t *worker,
    acquisition_mode_t mode);

acquisition_mode_t acquisition_worker_get_mode(
    acquisition_worker_t *worker);

acquisition_status_t acquisition_worker_get_status(
    acquisition_worker_t *worker);

bool acquisition_worker_set_config(
    acquisition_worker_t *worker,
    const acquisition_config_t *config);

bool acquisition_worker_get_config(
    acquisition_worker_t *worker,
    acquisition_config_t *config);

#endif
