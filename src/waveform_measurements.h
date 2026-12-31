#ifndef WAVEFORM_MEASUREMENTS_H
#define WAVEFORM_MEASUREMENTS_H

#include "waveform_data.h"

/* Voltage statistics over all valid samples of one captured channel.
 * All voltage quantities have the same units as the waveform samples.
 * AC RMS excludes the mean (DC component).
 */
typedef struct {
    uint32_t sample_count;

    double minimum;
    double maximum;
    double mean;
    double peak_to_peak;
    double rms;
    double ac_rms;

} waveform_voltage_measurements_t;


/* Returns false for invalid arguments, invalid channels, empty or
 * oversized frames, or non-finite samples. On failure, *result is
 * unchanged. Sample interval and display settings are not required
 * for voltage measurements.
 */
bool waveform_measure_voltage(
    const waveform_data_t *data,
    unsigned channel,
    waveform_voltage_measurements_t *result);

/* Timing over confirmed midpoint crossings, not display pixels.
 * A 30%-70% hysteresis band qualifies edges; timestamps are
 * interpolated at 50% of the captured peak-to-peak span.
 * All time quantities are in seconds; frequency is in Hz.
 *
 * A zero count marks the associated quantities unavailable:
 *   cycle_count           -> period, frequency, duty_cycle_percent
 *   positive_pulse_count  -> positive_width_s
 *   negative_pulse_count  -> negative_width_s
 *   rise_count            -> rise_time_s (10% to 90%)
 *   fall_count            -> fall_time_s (90% to 10%)
 *
 * Widths are means of complete pulses; duty is total high time divided
 * by total duration of complete cycles of the same edge polarity.
 * Rise/fall times are means of complete transitions between 10% and
 * 90% levels. Interpolation is an estimate, not extra ADC resolution.
 */
typedef struct {
    unsigned cycle_count;
    unsigned positive_pulse_count;
    unsigned negative_pulse_count;
    unsigned rise_count;
    unsigned fall_count;

    double period_s;
    double frequency_hz;
    double positive_width_s;
    double negative_width_s;
    double duty_cycle_percent;
    double rise_time_s;
    double fall_time_s;

    double threshold;
    double hysteresis_low;
    double hysteresis_high;
    double transition_low;  /* 10% of captured peak-to-peak span */
    double transition_high; /* 90% of captured peak-to-peak span */

} waveform_timing_measurements_t;


/* minimum_peak_to_peak is a nonnegative, finite noise floor in the
 * same units as the samples (0 disables the floor).
 *
 * DC or insufficient crossings is a successful query with unavailable
 * quantities (zero counts and values). False means invalid input,
 * non-finite samples, invalid sampling interval or unrepresentable
 * time/frequency. On failure, *result is unchanged.
 */
bool waveform_measure_timing(
    const waveform_data_t *data,
    unsigned channel,
    double minimum_peak_to_peak,
    waveform_timing_measurements_t *result);

#endif
