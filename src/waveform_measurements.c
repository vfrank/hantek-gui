#include "waveform_measurements.h"

#include <math.h>


bool waveform_measure_voltage(
    const waveform_data_t *data,
    unsigned channel,
    waveform_voltage_measurements_t *result)
{
    if (!data || !result ||
        channel >= WAVEFORM_MAX_CHANNELS ||
        data->sample_count == 0 ||
        data->sample_count > WAVEFORM_MAX_SAMPLES ||
        !data->channels[channel].valid)
        return false;

    const float *samples = data->channels[channel].samples;

    waveform_voltage_measurements_t measured = {
        .sample_count = data->sample_count,
        .minimum = samples[0],
        .maximum = samples[0]
    };

    double mean = 0.0;
    double m2 = 0.0;
    double sum_squares = 0.0;

    for (uint32_t i = 0; i < data->sample_count; i++) {

        double value = samples[i];

        if (!isfinite(value))
            return false;

        if (value < measured.minimum)
            measured.minimum = value;

        if (value > measured.maximum)
            measured.maximum = value;

        sum_squares += value * value;

        /* Welford's online variance: avoid cancellation when
         * a small AC signal rides on a large DC component.
         */
        double delta = value - mean;

        mean += delta / (double)(i + 1u);
        m2 += delta * (value - mean);
    }

    double n = measured.sample_count;

    measured.mean = mean;
    measured.peak_to_peak = measured.maximum - measured.minimum;
    measured.rms = sqrt(sum_squares / n);

    /* Population RMS of the AC component, not sample stddev. */
    measured.ac_rms = sqrt(fmax(0.0, m2 / n));

    *result = measured;

    return true;
}


typedef enum {
    EDGE_UNKNOWN = 0,
    EDGE_LOW,
    EDGE_HIGH
} edge_state_t;


/* Track periods in sample units, avoiding accumulation of large
 * absolute times. Index 0 is rising-to-rising; 1 falling-to-falling.
 */
typedef struct {
    unsigned count;
    double period_sum;
    double high_sum;
} cycle_statistics_t;


typedef struct {
    bool have_last;
    bool have_previous;
    double last;
    double previous;

    unsigned positive_count;
    unsigned negative_count;
    double positive_sum;
    double negative_sum;

    cycle_statistics_t cycles[2];
} edge_statistics_t;


static void record_edge(
    edge_statistics_t *stats,
    double crossing,
    bool rising)
{
    if (stats->have_last) {

        double width = crossing - stats->last;

        if (rising) {
            stats->negative_count++;
            stats->negative_sum += width;
        } else {
            stats->positive_count++;
            stats->positive_sum += width;
        }

        if (stats->have_previous) {

            cycle_statistics_t *cycle =
                &stats->cycles[rising ? 0 : 1];

            cycle->count++;
            cycle->period_sum += crossing - stats->previous;
            cycle->high_sum += rising ? stats->last - stats->previous
                                      : width;
        }

        stats->previous = stats->last;
        stats->have_previous = true;
    }

    stats->last = crossing;
    stats->have_last = true;
}


/* Linear threshold crossing in fractional sample coordinates.
 * The caller supplies a pair that brackets the threshold.
 */
static double interpolate_crossing(
    uint32_t i, double previous, double value, double threshold)
{
    return (double)(i - 1u) +
        (threshold - previous) / (value - previous);
}


/* Return a stable endpoint only when the sample reaches one of the
 * transition thresholds. Initial samples between them are incomplete.
 */
static edge_state_t transition_endpoint(
    double value, double low, double high)
{
    if (value <= low)
        return EDGE_LOW;

    if (value >= high)
        return EDGE_HIGH;

    return EDGE_UNKNOWN;
}


static bool measure_transitions(
    const float *samples,
    uint32_t count,
    double dt,
    waveform_timing_measurements_t *result)
{
    const double low = result->transition_low;
    const double high = result->transition_high;

    edge_state_t state = transition_endpoint(samples[0], low, high);

    double start = 0.0;
    bool started = false;

    double rise_sum = 0.0;
    double fall_sum = 0.0;

    for (uint32_t i = 1; i < count; i++) {

        double previous = samples[i - 1u];
        double value = samples[i];

        if (state == EDGE_UNKNOWN) {

            state = transition_endpoint(value, low, high);
            continue;
        }

        bool rising = state == EDGE_LOW;
        double first = rising ? low : high;
        double last = rising ? high : low;

        /* Remember the first threshold crossing, including an exact
         * threshold sample or plateau. Abort if the signal retreats
         * beyond the starting threshold before reaching the other.
         */
        if ((rising && previous < first && value >= first) ||
            (!rising && previous > first && value <= first)) {

            start = interpolate_crossing(i, previous, value, first);
            started = true;

        } else if (!started && previous == first &&
                   ((rising && value > first) ||
                    (!rising && value < first))) {

            start = (double)(i - 1u);
            started = true;

        } else if ((rising && value < first) ||
                   (!rising && value > first)) {

            started = false;
        }

        if (started &&
            ((rising && value >= last) ||
             (!rising && value <= last))) {

            double end = interpolate_crossing(i, previous, value, last);
            double width = end - start;

            if (rising) {
                result->rise_count++;
                rise_sum += width;
            } else {
                result->fall_count++;
                fall_sum += width;
            }

            state = rising ? EDGE_HIGH : EDGE_LOW;
            started = false;
        }
    }

    if (result->rise_count) {

        result->rise_time_s = (rise_sum / result->rise_count) * dt;

        if (!isfinite(result->rise_time_s) || result->rise_time_s <= 0.0)
            return false;
    }

    if (result->fall_count) {

        result->fall_time_s = (fall_sum / result->fall_count) * dt;

        if (!isfinite(result->fall_time_s) || result->fall_time_s <= 0.0)
            return false;
    }

    return true;
}


bool waveform_measure_timing(
    const waveform_data_t *data,
    unsigned channel,
    double minimum_peak_to_peak,
    waveform_timing_measurements_t *result)
{
    if (!data || !result ||
        !isfinite(minimum_peak_to_peak) ||
        minimum_peak_to_peak < 0.0 ||
        !isfinite(data->sample_interval_s) ||
        data->sample_interval_s <= 0.0)
        return false;

    waveform_voltage_measurements_t voltage;

    if (!waveform_measure_voltage(data, channel, &voltage))
        return false;

    double span = voltage.peak_to_peak;
    double threshold = voltage.minimum + 0.5 * span;

    waveform_timing_measurements_t measured = {
        .threshold = threshold,
        /* Require a substantial transition (30% to 70%) before
         * accepting a midpoint crossing. This rejects front ringing
         * that would cross a narrower Schmitt band repeatedly.
         */
        .hysteresis_low = threshold - 0.20 * span,
        .hysteresis_high = threshold + 0.20 * span,
        .transition_low = voltage.minimum + 0.1 * span,
        .transition_high = voltage.minimum + 0.9 * span
    };

    if (span == 0.0 || span < minimum_peak_to_peak) {
        *result = measured;
        return true;
    }

    const float *samples = data->channels[channel].samples;
    const double low = measured.hysteresis_low;
    const double high = measured.hysteresis_high;

    edge_state_t state = EDGE_UNKNOWN;
    edge_statistics_t stats = {0};

    double candidate = 0.0;
    bool candidate_valid = false;

    /* Wait until we observe a stable low or high level. Do not invent
     * an edge from the partial pulse at the beginning of the frame.
     */
    for (uint32_t i = 0; i < data->sample_count; i++) {

        double value = samples[i];

        if (state == EDGE_UNKNOWN) {

            if (value <= low)
                state = EDGE_LOW;
            else if (value >= high)
                state = EDGE_HIGH;

            continue;
        }

        double previous = samples[i - 1u];
        bool rising = state == EDGE_LOW;

        /* Remember the interpolated midpoint crossing; confirm only
         * when the opposite hysteresis boundary is reached.
         * If the signal recrosses the midpoint first, discard it.
         */
        if ((rising && previous < threshold && value >= threshold) ||
            (!rising && previous > threshold && value <= threshold)) {

            candidate = interpolate_crossing(i, previous, value, threshold);
            candidate_valid = true;

        } else if ((rising && value < threshold) ||
                   (!rising && value > threshold)) {

            candidate_valid = false;
        }

        if (candidate_valid &&
            ((rising && value >= high) || (!rising && value <= low))) {

            record_edge(&stats, candidate, rising);

            state = rising ? EDGE_HIGH : EDGE_LOW;
            candidate_valid = false;
        }
    }

    double dt = data->sample_interval_s;

    measured.positive_pulse_count = stats.positive_count;
    measured.negative_pulse_count = stats.negative_count;

    if (stats.positive_count) {

        measured.positive_width_s =
            (stats.positive_sum / stats.positive_count) * dt;

        if (!isfinite(measured.positive_width_s) ||
            measured.positive_width_s <= 0.0)
            return false;
    }

    if (stats.negative_count) {

        measured.negative_width_s =
            (stats.negative_sum / stats.negative_count) * dt;

        if (!isfinite(measured.negative_width_s) ||
            measured.negative_width_s <= 0.0)
            return false;
    }

    /* Use whichever polarity provides more complete cycles; prefer
     * rising-to-rising on a tie. Do not double-count overlapping cycles.
     */
    const cycle_statistics_t *cycle =
        stats.cycles[1].count > stats.cycles[0].count
        ? &stats.cycles[1] : &stats.cycles[0];

    measured.cycle_count = cycle->count;

    if (cycle->count) {

        measured.period_s =
            (cycle->period_sum / cycle->count) * dt;

        if (!isfinite(measured.period_s) || measured.period_s <= 0.0)
            return false;

        measured.frequency_hz = 1.0 / measured.period_s;

        if (!isfinite(measured.frequency_hz) ||
            measured.frequency_hz <= 0.0)
            return false;

        measured.duty_cycle_percent =
            100.0 * (cycle->high_sum / cycle->period_sum);
    }

    if (!measure_transitions(samples, data->sample_count, dt, &measured))
        return false;

    *result = measured;

    return true;
}
