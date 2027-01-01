#include "waveform_harmonics.h"
#include "spectrum_markers.h"

#include <math.h>

#define TWO_PI 6.283185307179586476925286766559
#define SQRT_2 1.414213562373095048801688724210
#define MIN_CYCLES 4.0
#define MAX_PARAMETERS (2u * WAVEFORM_HARMONIC_COUNT + 1u)
#define MAX_TRIG_ORDER (2u * WAVEFORM_HARMONIC_COUNT)
#define SEARCH_POINTS 9u
#define REFINE_STEPS 22u

typedef struct {
    double residual;
    double rms[WAVEFORM_HARMONIC_COUNT];
} harmonic_fit_t;

/* Work in cycles/sample to keep the trigonometric calculation well
 * conditioned, regardless of the hardware's sampling interval.
 */
static unsigned measurable_harmonics(double frequency, uint32_t count)
{
    const double upper = 0.5 - 1.0 / count;
    unsigned n = 0;
    while (n < WAVEFORM_HARMONIC_COUNT && (n + 1u) * frequency <= upper)
        ++n;
    return n;
}

static double sin_sum(const double *sums, int order)
{
    return order >= 0 ? sums[order] : -sums[-order];
}

/* Solve the small normal-equation system using partial pivoting.
 * The record-length and Nyquist restrictions keep the fitted basis
 * away from DC/Nyquist degeneracy.
 */
static bool solve(double matrix[MAX_PARAMETERS][MAX_PARAMETERS + 1u],
    unsigned n, double *solution, double pivot_min)
{
    for (unsigned k = 0; k < n; ++k) {
        unsigned pivot = k;
        for (unsigned row = k + 1; row < n; ++row)
            if (fabs(matrix[row][k]) > fabs(matrix[pivot][k]))
                pivot = row;

        if (!isfinite(matrix[pivot][k]) ||
            fabs(matrix[pivot][k]) < pivot_min)
            return false;

        if (pivot != k)
            for (unsigned col = k; col <= n; ++col) {
                double tmp = matrix[k][col];
                matrix[k][col] = matrix[pivot][col];
                matrix[pivot][col] = tmp;
            }

        for (unsigned row = k + 1; row < n; ++row) {
            const double factor = matrix[row][k] / matrix[k][k];
            matrix[row][k] = 0.0;
            for (unsigned col = k + 1; col <= n; ++col)
                matrix[row][col] -= factor * matrix[k][col];
        }
    }

    for (unsigned row = n; row > 0;) {
        --row;
        double value = matrix[row][n];
        for (unsigned col = row + 1; col < n; ++col)
            value -= matrix[row][col] * solution[col];

        solution[row] = value / matrix[row][row];

        if (!isfinite(solution[row]))
            return false;
    }
    return true;
}

/* Simultaneous least-squares fit:
 * x[i] - mean = dc + sum(a[h]*cos(h*w*i) + b[h]*sin(h*w*i)).
 *
 * Product-to-sum identities form the Gram matrix from trigonometric
 * sums up to order 2H, rather than a quadratic outer product for
 * every sample. The phase recurrence is restarted periodically to
 * limit accumulated roundoff.
 */
static bool fit(const float *samples, uint32_t count,
    double mean, double energy, double frequency, unsigned harmonics,
    harmonic_fit_t *result)
{
    if (harmonics == 0 || harmonics > WAVEFORM_HARMONIC_COUNT)
        return false;

    double cs[MAX_TRIG_ORDER + 1u] = {0};
    double ss[MAX_TRIG_ORDER + 1u] = {0};
    double rhs[MAX_PARAMETERS] = {0};
    double matrix[MAX_PARAMETERS][MAX_PARAMETERS + 1u] = {{0}};
    double solution[MAX_PARAMETERS] = {0};

    const unsigned p = 2u * harmonics + 1u;
    const double step = TWO_PI * frequency;
    const double center = ((double)count - 1.0) / 2.0;
    const double step_c = cos(step), step_s = sin(step);

    double c = 1.0, s = 0.0;
    cs[0] = count;

    for (uint32_t i = 0; i < count; ++i) {
        if ((i & 255u) == 0) {
            const double phase = step * ((double)i - center);
            c = cos(phase);
            s = sin(phase);
        }

        const double x = samples[i] - mean;
        rhs[0] += x;
        double hc = 1.0, hs = 0.0;

        for (unsigned h = 1; h <= 2u * harmonics; ++h) {
            const double next_c = hc * c - hs * s;
            hs = hc * s + hs * c;
            hc = next_c;

            cs[h] += hc;
            ss[h] += hs;

            if (h <= harmonics) {
                rhs[2u * h - 1u] += x * hc;
                rhs[2u * h] += x * hs;
            }
        }

        const double next_c = c * step_c - s * step_s;
        s = c * step_s + s * step_c;
        c = next_c;
    }

    matrix[0][0] = cs[0];

    for (unsigned h = 1; h <= harmonics; ++h) {
        const unsigned a = 2u * h - 1u, b = 2u * h;
        matrix[0][a] = matrix[a][0] = cs[h];
        matrix[0][b] = matrix[b][0] = ss[h];

        for (unsigned k = 1; k <= harmonics; ++k) {
            const unsigned ka = 2u * k - 1u, kb = 2u * k;
            const unsigned sum = h + k;
            const unsigned diff = h > k ? h - k : k - h;

            matrix[a][ka] = 0.5 * (cs[diff] + cs[sum]);
            matrix[b][kb] = 0.5 * (cs[diff] - cs[sum]);
            matrix[a][kb] = 0.5 * (ss[sum] + sin_sum(ss, (int)k - (int)h));
            matrix[b][ka] = 0.5 * (ss[sum] + sin_sum(ss, (int)h - (int)k));
        }
    }

    for (unsigned i = 0; i < p; ++i)
        matrix[i][p] = rhs[i];

    if (!solve(matrix, p, solution, count * 1e-12))
        return false;

    double explained = 0.0;
    for (unsigned i = 0; i < p; ++i)
        explained += solution[i] * rhs[i];

    if (!isfinite(explained))
        return false;

    result->residual = fmax(0.0, energy - explained);
    for (unsigned h = 1; h <= harmonics; ++h)
        result->rms[h - 1u] = hypot(solution[2u * h - 1u],
                                     solution[2u * h]) / SQRT_2;
    return true;
}

static double error_at(const float *samples, uint32_t count,
    double mean, double energy, double frequency, unsigned harmonics)
{
    harmonic_fit_t trial;
    return fit(samples, count, mean, energy, frequency, harmonics, &trial)
        ? trial.residual : INFINITY;
}

/* First inspect a short grid, then minimize the residual locally.
 * Keep the number of fitted harmonics constant throughout the search,
 * so crossing a harmonic/Nyquist boundary cannot bias the objective.
 */
static bool refine(const float *samples, uint32_t count, double mean,
    double energy, double low, double high, double *frequency)
{
    const unsigned harmonics = measurable_harmonics(high, count);
    if (harmonics == 0 || high < low)
        return false;

    const double step = (high - low) / (SEARCH_POINTS - 1u);
    double best = low, best_error = INFINITY;
    unsigned best_index = 0;

    for (unsigned i = 0; i < SEARCH_POINTS; ++i) {
        const double f = i == SEARCH_POINTS - 1u ? high : low + i * step;
        const double error = error_at(samples, count, mean, energy, f, harmonics);
        if (error < best_error) {
            best_error = error;
            best = f;
            best_index = i;
        }
    }

    if (!isfinite(best_error))
        return false;

    double a = best_index ? low + (best_index - 1u) * step : low;
    double b = best_index < SEARCH_POINTS - 1u
        ? low + (best_index + 1u) * step : high;

    const double ratio = 0.6180339887498948482;
    double c = b - ratio * (b - a);
    double d = a + ratio * (b - a);
    double ec = error_at(samples, count, mean, energy, c, harmonics);
    double ed = error_at(samples, count, mean, energy, d, harmonics);

    for (unsigned i = 0; i < REFINE_STEPS; ++i) {
        if (ec < best_error) {
            best = c; best_error = ec;
        }
        if (ed < best_error) {
            best = d; best_error = ed;
        }
        if (ec < ed) {
            b = d; d = c; ed = ec;
            c = b - ratio * (b - a);
            ec = error_at(samples, count, mean, energy, c, harmonics);
        } else {
            a = c; c = d; ec = ed;
            d = a + ratio * (b - a);
            ed = error_at(samples, count, mean, energy, d, harmonics);
        }
    }

    if (ec < best_error) {
        best = c; best_error = ec;
    }
    if (ed < best_error)
        best = d;

    *frequency = best;
    return true;
}

waveform_harmonics_status_t waveform_harmonics_analyze(
    const float *samples, uint32_t sample_count, double sample_interval_s,
    double fundamental_hz, waveform_harmonics_workspace_t *workspace,
    waveform_harmonics_t *result)
{
    if (!samples || !workspace || !result ||
        sample_count < 16 || sample_count > WAVEFORM_MAX_SAMPLES ||
        !isfinite(sample_interval_s) || sample_interval_s <= 0.0 ||
        !isfinite(fundamental_hz) || fundamental_hz < 0.0)
        return WAVEFORM_HARMONICS_INVALID_INPUT;

    const double rate = 1.0 / sample_interval_s;
    const double duration = sample_count * sample_interval_s;
    if (!isfinite(rate) || rate <= 0.0 || !isfinite(duration) || duration <= 0.0)
        return WAVEFORM_HARMONICS_INVALID_INPUT;

    double mean = 0.0;
    for (uint32_t i = 0; i < sample_count; ++i) {
        if (!isfinite(samples[i]))
            return WAVEFORM_HARMONICS_INVALID_INPUT;
        mean += samples[i];
    }
    mean /= sample_count;

    double energy = 0.0;
    for (uint32_t i = 0; i < sample_count; ++i) {
        const double x = samples[i] - mean;
        energy += x * x;
    }
    if (energy <= 0.0)
        return WAVEFORM_HARMONICS_NO_FUNDAMENTAL;

    const double min_frequency = MIN_CYCLES / sample_count;
    const double max_frequency = 0.5 - 1.0 / sample_count;
    const bool automatic = fundamental_hz == 0.0;
    double frequency = fundamental_hz / rate;

    if (automatic) {
        if (!waveform_spectrum_compute(samples, sample_count, sample_interval_s,
                WAVEFORM_WINDOW_BLACKMAN, true, &workspace->fft_workspace,
                &workspace->spectrum))
            return WAVEFORM_HARMONICS_INVALID_INPUT;

        spectrum_axis_t axis = {0};
        spectrum_peak_t peak;
        if (!spectrum_axis_configure(&axis, &workspace->spectrum) ||
            !spectrum_find_peak(&workspace->spectrum, &axis, &peak))
            return WAVEFORM_HARMONICS_NO_FUNDAMENTAL;

        frequency = peak.frequency_hz / rate;
        if (frequency < min_frequency || frequency > max_frequency)
            return WAVEFORM_HARMONICS_INSUFFICIENT_RESOLUTION;

        const double half_bin = 0.5 / workspace->spectrum.fft_size;
        const double low = fmax(min_frequency, frequency - half_bin);
        const double high = fmin(max_frequency, frequency + half_bin);

        if (!refine(samples, sample_count, mean, energy, low, high, &frequency))
            return WAVEFORM_HARMONICS_FIT_FAILED;
    }

    if (!isfinite(frequency) || frequency < min_frequency ||
        frequency > max_frequency)
        return WAVEFORM_HARMONICS_INSUFFICIENT_RESOLUTION;

    const unsigned n = measurable_harmonics(frequency, sample_count);
    harmonic_fit_t final;
    if (!fit(samples, sample_count, mean, energy, frequency, n, &final))
        return WAVEFORM_HARMONICS_FIT_FAILED;

    const double h1 = final.rms[0];
    /* Numerical residuals from a missing manual fundamental do not
     * define a meaningful dBc reference. This is not a noise threshold.
     */
    if (!isfinite(h1) || h1 <= 1e-8 * sqrt(energy / sample_count))
        return WAVEFORM_HARMONICS_NO_FUNDAMENTAL;

    waveform_harmonics_t candidate = {
        .automatic = automatic,
        .fundamental_hz = frequency * rate,
        .measured_harmonics = n,
        .thd_valid = n >= 2,
        .thd_ratio = NAN
    };

    double thd = 0.0;
    for (unsigned h = 1; h <= WAVEFORM_HARMONIC_COUNT; ++h) {
        waveform_harmonic_t *entry = &candidate.harmonics[h - 1u];
        entry->frequency_hz = h * candidate.fundamental_hz;
        entry->rms_v = NAN;
        entry->dbc = NAN;

        if (h > n)
            continue;
        entry->measured = true;
        entry->rms_v = final.rms[h - 1u];
        entry->dbc = entry->rms_v == 0.0 ? -INFINITY :
            20.0 * (log10(entry->rms_v) - log10(h1));
        if (h > 1)
            thd = hypot(thd, entry->rms_v / h1);
    }
    if (candidate.thd_valid)
        candidate.thd_ratio = thd;

    *result = candidate;
    return WAVEFORM_HARMONICS_OK;
}

waveform_harmonics_status_t waveform_harmonics_analyze_channel(
    const waveform_data_t *data, unsigned channel, double fundamental_hz,
    waveform_harmonics_workspace_t *workspace, waveform_harmonics_t *result)
{
    if (!data || channel >= WAVEFORM_MAX_CHANNELS ||
        !data->channels[channel].valid)
        return WAVEFORM_HARMONICS_INVALID_INPUT;

    return waveform_harmonics_analyze(data->channels[channel].samples,
        data->sample_count, data->sample_interval_s, fundamental_hz,
        workspace, result);
}
