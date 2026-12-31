#include "acquisition_worker.h"

#include <glib.h>

#define FRAME_PERIOD_US 20000
#define CAPTURE_TIMEOUT_MS 2000

struct acquisition_worker {

    waveform_mailbox_t *mailbox;

    acquisition_source_t source;

    GThread *thread;

    GMutex mutex;
    GCond condition;

    bool shutdown_requested;

    acquisition_mode_t mode;

    acquisition_status_t status;

    uint64_t command_sequence;

    acquisition_config_t pending_config;

    uint64_t config_sequence;

    int last_error;

    acquisition_calibration_status_t calibration;

    acquisition_zero_status_t zero_status;

    waveform_data_t frame;
};


/* Called only on the worker thread, without holding the mutex. */
static acquisition_zero_status_t read_zero_status(
    acquisition_worker_t *worker, bool opened, bool unsaved)
{
    acquisition_zero_status_t status = {0};

    if (opened && worker->source.ops->get_zero_status &&
        worker->source.ops->get_zero_status(
            worker->source.context, &status)) {

        status.available = true;
        status.unsaved = unsaved;

        return status;
    }

    return (acquisition_zero_status_t){0};
}


/* Requires worker->mutex. */
static bool calibration_active(
    const acquisition_worker_t *worker)
{
    return worker->calibration.state ==
               ACQUISITION_CALIBRATION_PENDING ||
           worker->calibration.state ==
               ACQUISITION_CALIBRATION_RUNNING;
}


/*
 * Enter and leave with the mutex locked; never hold it during I/O.
 * The normal acquisition configuration is invalidated by calibration
 * because its trigger code must be recomputed using the new scaling.
 */
static void worker_calibrate(
    acquisition_worker_t *worker,
    bool *opened,
    bool *configured,
    uint64_t *applied_config_sequence)
{
    const acquisition_source_ops_t *ops = worker->source.ops;
    void *context = worker->source.context;

    acquisition_calibration_status_t status = worker->calibration;
    status.state = ACQUISITION_CALIBRATION_RUNNING;
    worker->calibration = status;

    bool unsaved = *opened && worker->zero_status.unsaved;

    acquisition_config_t config = worker->pending_config;
    uint64_t config_sequence = worker->config_sequence;

    g_mutex_unlock(&worker->mutex);

    if (!*opened) {

        status.error = ops->open(context);
        *opened = status.error == ACQUISITION_OK;
    }

    *configured = false;

    if (*opened) {

        status.error = ops->calibrate(
            context, status.kind, &status.result);

        if (!status.result.recovery_required) {

            status.restore_attempted = true;
            status.restore_error = ops->configure(context, &config);

            if (status.restore_error == ACQUISITION_OK) {

                *configured = true;
                *applied_config_sequence = config_sequence;
            }
        }

        if (status.result.recovery_required || !*configured) {

            ops->close(context);
            *opened = false;
            *configured = false;
        }
    }

    if (status.error == ACQUISITION_OK &&
        (!status.result.committed || !status.result.saved ||
         status.result.recovery_required)) {

        status.error = ACQUISITION_ERR_IO;
    }

    status.state =
        status.error == ACQUISITION_OK &&
        status.restore_error == ACQUISITION_OK &&
        *configured
        ? ACQUISITION_CALIBRATION_SUCCEEDED
        : ACQUISITION_CALIBRATION_FAILED;

    if (status.result.committed)
        unsaved = !status.result.saved;

    acquisition_zero_status_t zero_status =
        read_zero_status(worker, *opened, unsaved);

    g_mutex_lock(&worker->mutex);

    worker->zero_status = zero_status;
    worker->calibration = status;

    worker->last_error =
        status.error != ACQUISITION_OK
        ? status.error : status.restore_error;

    worker->mode = ACQUISITION_STOPPED;
    worker->status = ACQUISITION_STATUS_STOPPED;
}


static gpointer worker_thread(
    gpointer user_data)
{
    acquisition_worker_t *worker =
        user_data;

    const acquisition_source_ops_t *ops =
        worker->source.ops;

    void *context =
        worker->source.context;

    bool opened = false;
    bool configured = false;

    uint64_t applied_config_sequence = 0;

    g_mutex_lock(&worker->mutex);

    while (!worker->shutdown_requested) {

        while (!worker->shutdown_requested &&
               worker->mode == ACQUISITION_STOPPED &&
               worker->calibration.state !=
                   ACQUISITION_CALIBRATION_PENDING) {

            g_cond_wait(
                &worker->condition,
                &worker->mutex);
        }

        if (worker->shutdown_requested)
            break;

        if (worker->calibration.state ==
                ACQUISITION_CALIBRATION_PENDING) {

            worker_calibrate(
                worker, &opened, &configured,
                &applied_config_sequence);

            continue;
        }

        acquisition_mode_t mode =
            worker->mode;

        uint64_t command_sequence =
            worker->command_sequence;

        uint64_t config_sequence =
            worker->config_sequence;

        acquisition_config_t config =
            worker->pending_config;

        g_mutex_unlock(&worker->mutex);

        int result = ACQUISITION_OK;

        bool recoverable_timeout = false;

        /* Open the source. */

        if (!opened) {

            result = ops->open(context);

            if (result == ACQUISITION_OK) {

                opened = true;
                configured = false;

                acquisition_zero_status_t zero_status =
                    read_zero_status(worker, true, false);

                g_mutex_lock(&worker->mutex);
                worker->zero_status = zero_status;
                g_mutex_unlock(&worker->mutex);
            }
        }

        /* Apply configuration if necessary. */

        if (result == ACQUISITION_OK &&
            (!configured ||
             applied_config_sequence !=
                 config_sequence)) {

            result = ops->configure(
                context,
                &config);

            configured =
                result == ACQUISITION_OK;

            if (configured) {

                applied_config_sequence =
                    config_sequence;
            }
        }

        /*
         * Only check for obsolete commands
         * before capture if preparation
         * was successful.
         */

        if (result == ACQUISITION_OK) {

            g_mutex_lock(&worker->mutex);

            if (worker->shutdown_requested)
                break;

            if (command_sequence !=
                    worker->command_sequence ||
                config_sequence !=
                    worker->config_sequence)
                continue;

            g_mutex_unlock(&worker->mutex);

            result = ops->capture(
                context,
                &worker->frame,
                CAPTURE_TIMEOUT_MS);

            recoverable_timeout =
                result == ACQUISITION_ERR_TIMEOUT;
        }

        /*
         * Hardware cleanup must occur
         * regardless of command sequence.
         */

        if (result != ACQUISITION_OK &&
            !recoverable_timeout) {

            if (opened)
                ops->close(context);

            opened = false;
            configured = false;
        }

        g_mutex_lock(&worker->mutex);

        if (!opened)
            worker->zero_status = (acquisition_zero_status_t){0};

        if (worker->shutdown_requested)
            break;

        /*
         * Preserve fatal error information
         * even if the command is obsolete.
         */

        if (result != ACQUISITION_OK &&
            !recoverable_timeout) {

            worker->last_error = result;
        }

        /*
         * Do not publish obsolete frames
         * or overwrite newer commands.
         */

        if (command_sequence !=
                worker->command_sequence ||
            config_sequence !=
                worker->config_sequence)
            continue;

        worker->last_error = result;

        if (result == ACQUISITION_OK) {

           worker->status =
              worker->frame.triggered
              ? ACQUISITION_STATUS_TRIGGERED
              : ACQUISITION_STATUS_AUTO;

           waveform_mailbox_publish(
                 worker->mailbox,
                 &worker->frame);

           if (mode == ACQUISITION_SINGLE) {

              worker->mode =
                 ACQUISITION_STOPPED;

              worker->status =
                 ACQUISITION_STATUS_STOPPED;

              continue;
           }

        } else if (recoverable_timeout) {

           worker->status =
              ACQUISITION_STATUS_WAITING;

        } else {

           worker->status =
              ACQUISITION_STATUS_ERROR;

           worker->mode =
              ACQUISITION_STOPPED;

           continue;
        }

        /* Interruptible acquisition delay. */

        gint64 deadline =
            g_get_monotonic_time() +
            FRAME_PERIOD_US;

        while (!worker->shutdown_requested &&
               command_sequence ==
                   worker->command_sequence &&
               config_sequence ==
                   worker->config_sequence) {

            if (!g_cond_wait_until(
                    &worker->condition,
                    &worker->mutex,
                    deadline))
                break;
        }
    }

    g_mutex_unlock(&worker->mutex);

    if (opened)
        ops->close(context);

    g_mutex_lock(&worker->mutex);
    worker->zero_status = (acquisition_zero_status_t){0};
    g_mutex_unlock(&worker->mutex);

    return NULL;
}


acquisition_worker_t *acquisition_worker_create(
    waveform_mailbox_t *mailbox,
    const acquisition_source_t *source)
{
    if (!mailbox ||
        !acquisition_source_validate(source))
        return NULL;

    acquisition_worker_t *worker =
        g_try_new0(acquisition_worker_t, 1);

    if (!worker)
        return NULL;

    worker->mailbox = mailbox;

    worker->source = *source;

    g_mutex_init(&worker->mutex);
    g_cond_init(&worker->condition);

    worker->mode =
        ACQUISITION_STOPPED;

    worker->status =
       ACQUISITION_STATUS_STOPPED;

    worker->last_error =
        ACQUISITION_OK;

    acquisition_config_init(
        &worker->pending_config);

    waveform_data_init(
        &worker->frame);

    return worker;
}

bool acquisition_worker_set_config(
    acquisition_worker_t *worker,
    const acquisition_config_t *config)
{
    if (!worker ||
        !acquisition_config_validate(config))
        return false;

    g_mutex_lock(&worker->mutex);

    if (calibration_active(worker)) {

        g_mutex_unlock(&worker->mutex);
        return false;
    }

    worker->pending_config = *config;

    worker->config_sequence++;

    if (worker->mode != ACQUISITION_STOPPED) {

       worker->status =
          ACQUISITION_STATUS_WAITING;
    }

    g_cond_signal(&worker->condition);

    g_mutex_unlock(&worker->mutex);

    return true;
}

int acquisition_worker_get_last_error(
    acquisition_worker_t *worker)
{
    if (!worker)
        return ACQUISITION_ERR_INVALID_PARAMETER;

    g_mutex_lock(&worker->mutex);

    int result = worker->last_error;

    g_mutex_unlock(&worker->mutex);

    return result;
}


bool acquisition_worker_get_config(
    acquisition_worker_t *worker,
    acquisition_config_t *config)
{
    if (!worker || !config)
        return false;

    g_mutex_lock(&worker->mutex);

    *config = worker->pending_config;

    g_mutex_unlock(&worker->mutex);

    return true;
}

bool acquisition_worker_start(
    acquisition_worker_t *worker)
{
    if (!worker)
        return false;

    if (worker->thread)
        return true;

    g_mutex_lock(&worker->mutex);

    worker->shutdown_requested = false;

    g_mutex_unlock(&worker->mutex);

    GError *error = NULL;

    worker->thread =
        g_thread_try_new(
            "acquisition",
            worker_thread,
            worker,
            &error);

    if (!worker->thread) {

        if (error) {
            g_warning(
                "Cannot start acquisition: %s",
                error->message);

            g_error_free(error);
        }

        return false;
    }

    return true;
}


void acquisition_worker_stop(
    acquisition_worker_t *worker)
{
    if (!worker || !worker->thread)
        return;

    g_mutex_lock(&worker->mutex);

    worker->shutdown_requested = true;

    if (worker->calibration.state ==
            ACQUISITION_CALIBRATION_PENDING) {

        worker->calibration.state =
            ACQUISITION_CALIBRATION_CANCELLED;
    }

    worker->mode = ACQUISITION_STOPPED;

    worker->status = ACQUISITION_STATUS_STOPPED;

    worker->command_sequence++;

    g_cond_signal(&worker->condition);

    g_mutex_unlock(&worker->mutex);

    g_thread_join(worker->thread);

    worker->thread = NULL;
}


void acquisition_worker_destroy(
    acquisition_worker_t *worker)
{
    if (!worker)
        return;

    acquisition_worker_stop(worker);

    g_cond_clear(&worker->condition);
    g_mutex_clear(&worker->mutex);

    g_free(worker);
}


void acquisition_worker_set_mode(
    acquisition_worker_t *worker,
    acquisition_mode_t mode)
{
    if (!worker)
        return;

    switch (mode) {

    case ACQUISITION_STOPPED:
    case ACQUISITION_RUNNING:
    case ACQUISITION_SINGLE:
        break;

    default:
        return;
    }

    g_mutex_lock(&worker->mutex);

    if (calibration_active(worker)) {

        g_mutex_unlock(&worker->mutex);
        return;
    }

    worker->mode = mode;

    worker->status =
       mode == ACQUISITION_STOPPED
       ? ACQUISITION_STATUS_STOPPED
       : ACQUISITION_STATUS_WAITING;

    worker->command_sequence++;

    g_cond_signal(&worker->condition);

    g_mutex_unlock(&worker->mutex);
}


acquisition_mode_t acquisition_worker_get_mode(
    acquisition_worker_t *worker)
{
    if (!worker)
        return ACQUISITION_STOPPED;

    g_mutex_lock(&worker->mutex);

    acquisition_mode_t mode =
        worker->mode;

    g_mutex_unlock(&worker->mutex);

    return mode;
}

acquisition_status_t acquisition_worker_get_status(
    acquisition_worker_t *worker)
{
    if (!worker)
        return ACQUISITION_STATUS_ERROR;

    g_mutex_lock(&worker->mutex);

    acquisition_status_t status =
        worker->status;

    g_mutex_unlock(&worker->mutex);

    return status;
}


bool acquisition_worker_supports_calibration(
    acquisition_worker_t *worker)
{
    return worker && worker->source.ops->calibrate != NULL;
}


int acquisition_worker_request_calibration(
    acquisition_worker_t *worker,
    acquisition_calibration_kind_t kind)
{
    if (!worker ||
        (kind != ACQUISITION_CALIBRATION_QUICK &&
         kind != ACQUISITION_CALIBRATION_FULL))
        return ACQUISITION_ERR_INVALID_PARAMETER;

    if (!acquisition_worker_supports_calibration(worker))
        return ACQUISITION_ERR_UNSUPPORTED;

    g_mutex_lock(&worker->mutex);

    if (!worker->thread || worker->shutdown_requested ||
        calibration_active(worker)) {

        g_mutex_unlock(&worker->mutex);
        return ACQUISITION_ERR_INVALID_STATE;
    }

    worker->calibration = (acquisition_calibration_status_t){

        .state = ACQUISITION_CALIBRATION_PENDING,
        .kind = kind
    };

    /* Invalidate any in-flight normal capture. */
    worker->command_sequence++;
    worker->mode = ACQUISITION_STOPPED;
    worker->status = ACQUISITION_STATUS_STOPPED;

    g_cond_signal(&worker->condition);
    g_mutex_unlock(&worker->mutex);

    return ACQUISITION_OK;
}


bool acquisition_worker_get_calibration_status(
    acquisition_worker_t *worker,
    acquisition_calibration_status_t *status)
{
    if (!worker || !status)
        return false;

    g_mutex_lock(&worker->mutex);
    *status = worker->calibration;
    g_mutex_unlock(&worker->mutex);

    return true;
}


bool acquisition_worker_get_zero_status(
    acquisition_worker_t *worker,
    acquisition_zero_status_t *status)
{
    if (!worker || !status)
        return false;

    g_mutex_lock(&worker->mutex);
    *status = worker->zero_status;
    g_mutex_unlock(&worker->mutex);

    return true;
}
