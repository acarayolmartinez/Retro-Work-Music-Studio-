#include "rms/audio/time_signature_estimator.h"
#include "rms/audio/audio_analyzer.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <vector>

namespace rms {
namespace audio {
namespace {

double correlation_at_lag(const std::vector<double>& values,
                           std::size_t lag) {
    if (lag == 0 || values.size() <= lag)
        return 0.0;

    double mean_a = 0.0;
    double mean_b = 0.0;
    const std::size_t count = values.size() - lag;
    for (std::size_t i = 0; i < count; ++i) {
        mean_a += values[i];
        mean_b += values[i + lag];
    }
    mean_a /= static_cast<double>(count);
    mean_b /= static_cast<double>(count);

    double covariance = 0.0;
    double variance_a = 0.0;
    double variance_b = 0.0;
    for (std::size_t i = 0; i < count; ++i) {
        const double a = values[i] - mean_a;
        const double b = values[i + lag] - mean_b;
        covariance += a * b;
        variance_a += a * a;
        variance_b += b * b;
    }
    const double denominator = std::sqrt(variance_a * variance_b);
    return denominator > 1e-12 ? covariance / denominator : 0.0;
}

double stable_periodicity_score(const std::vector<double>& values,
                                std::size_t lag) {
    const std::size_t segment_count = 4;
    const std::size_t segment_size = values.size() / segment_count;
    if (segment_size < lag * 3)
        return 0.0;

    double positive_sum = 0.0;
    std::size_t positive_segments = 0;
    for (std::size_t segment = 0; segment < segment_count; ++segment) {
        std::vector<double> part;
        const std::size_t begin = segment * segment_size;
        const std::size_t end = segment + 1 == segment_count
            ? values.size() : begin + segment_size;
        part.insert(part.end(), values.begin() + begin, values.begin() + end);
        const double score = correlation_at_lag(part, lag);
        if (score > 0.0) {
            positive_sum += score;
            ++positive_segments;
        }
    }

    if (positive_segments == 0)
        return 0.0;
    const double mean_positive =
        positive_sum / static_cast<double>(segment_count);
    const double consistency =
        static_cast<double>(positive_segments) /
        static_cast<double>(segment_count);
    return mean_positive * consistency;
}

} // namespace

TimeSignatureEstimate TimeSignatureEstimator::estimate(
    const std::vector<Transient>& transients,
    std::uint32_t sample_rate,
    double bpm) {
    if (sample_rate == 0 || !std::isfinite(bpm) || bpm <= 0.0)
        throw std::invalid_argument("Invalid time-signature analysis input.");

    if (transients.size() < 12)
        return TimeSignatureEstimate();

    const double beat_frames =
        static_cast<double>(sample_rate) * 60.0 / bpm;
    if (!std::isfinite(beat_frames) || beat_frames <= 0.0)
        return TimeSignatureEstimate();

    // Reject event streams whose spacing is not close to the estimated beat.
    std::vector<double> pulses;
    pulses.reserve(transients.size());
    const std::size_t first_frame = transients.front().frame_index;
    std::size_t expected_index = 0;
    for (std::size_t i = 0; i < transients.size(); ++i) {
        if (transients[i].frame_index < first_frame)
            continue;
        const double relative = static_cast<double>(
            transients[i].frame_index - first_frame) / beat_frames;
        const long beat_index = static_cast<long>(std::floor(relative + 0.5));
        if (beat_index < 0)
            continue;
        const double error = std::fabs(relative - beat_index);
        if (error > 0.22)
            continue;
        if (static_cast<std::size_t>(beat_index) >= pulses.size())
            pulses.resize(static_cast<std::size_t>(beat_index) + 1, 0.0);
        pulses[static_cast<std::size_t>(beat_index)] =
            std::max(pulses[static_cast<std::size_t>(beat_index)],
                     static_cast<double>(std::max(0.0f, transients[i].strength)));
        expected_index = std::max(expected_index,
            static_cast<std::size_t>(beat_index) + 1);
    }
    if (pulses.size() < 12 || expected_index < 12)
        return TimeSignatureEstimate();

    const int candidates[] = {2, 3, 4, 6};
    double scores[4] = {-2.0, -2.0, -2.0, -2.0};
    for (std::size_t c = 0; c < 4; ++c) {
        const std::size_t lag = static_cast<std::size_t>(candidates[c]);
        if (pulses.size() >= lag * 3)
            scores[c] = correlation_at_lag(pulses, lag);
    }

    // Prefer the shorter meter when a longer candidate is merely its
    // repeated harmonic. Keep 4 or 6 only when its periodicity is clearly
    // stronger than the shorter divisor (e.g. a two-group 6/8 accent).
    for (std::size_t c = 0; c < 4; ++c) {
        for (std::size_t shorter = 0; shorter < c; ++shorter) {
            if (candidates[c] % candidates[shorter] == 0 &&
                scores[shorter] >= scores[c] - 0.05) {
                scores[c] = -2.0;
                break;
            }
        }
    }

    int best_meter = 0;
    double best_score = -2.0;
    double second_score = -2.0;
    for (std::size_t c = 0; c < 4; ++c) {
        if (scores[c] > best_score) {
            second_score = best_score;
            best_score = scores[c];
            best_meter = candidates[c];
        } else if (scores[c] > second_score) {
            second_score = scores[c];
        }
    }

    if (best_meter == 0)
        return TimeSignatureEstimate();

    const double separation = best_score - std::max(0.0, second_score);
    double confidence = std::max(0.0, std::min(1.0,
        separation * 1.5 * std::max(0.0, best_score)));

    // For 2/4, verify that the two-beat cycle persists across the whole
    // recording rather than being caused by one isolated section. This
    // stability term rewards repeatable accents in separate song sections.
    if (best_meter == 2) {
        const double stable_score = stable_periodicity_score(pulses, 2);
        confidence = std::max(confidence,
            std::min(1.0, stable_score * 0.5));
    }

    // Two-beat meters can have a less pronounced energy contrast than
    // triple or four-beat patterns in melodic material. Accept a weaker
    // 2-beat periodicity, but preserve a non-zero confidence requirement
    // so a flat or ambiguous envelope is not labelled 2/4.
    const double minimum_score = best_meter == 2 ? 0.10 : 0.25;
    const double minimum_confidence = best_meter == 2 ? 0.08 : 0.12;
    if (best_score < minimum_score || confidence < minimum_confidence)
        return TimeSignatureEstimate();

    return TimeSignatureEstimate(best_meter,
        best_meter == 6 ? 8 : 4, confidence);
}


TimeSignatureEstimate TimeSignatureEstimator::estimate(
    const AudioBuffer& buffer,
    double bpm) {
    if (buffer.sample_rate() == 0 || !std::isfinite(bpm) || bpm <= 0.0)
        throw std::invalid_argument("Invalid time-signature analysis input.");

    const double beat_frames =
        static_cast<double>(buffer.sample_rate()) * 60.0 / bpm;
    if (!std::isfinite(beat_frames) || beat_frames <= 0.0)
        return TimeSignatureEstimate();

    // A short RMS envelope captures sustained melodic energy changes that
    // the threshold-based transient detector can miss.
    const std::size_t window = std::max<std::size_t>(
        1, static_cast<std::size_t>(buffer.sample_rate() / 20));
    const std::vector<float> envelope =
        AudioAnalyzer::rms_envelope(buffer, window);
    if (envelope.empty())
        return TimeSignatureEstimate();

    const double beat_bins =
        beat_frames / static_cast<double>(window);
    if (!std::isfinite(beat_bins) || beat_bins < 1.0)
        return TimeSignatureEstimate();

    // The first downbeat is not necessarily at frame zero: recordings may
    // contain leading silence, a pickup, or a short count-in. Test plausible
    // phases within one beat and retain the strongest repeatable meter.
    const std::size_t phase_count = static_cast<std::size_t>(
        std::ceil(beat_bins));
    TimeSignatureEstimate best_estimate;
    for (std::size_t phase = 0; phase < phase_count; ++phase) {
        const std::size_t available = envelope.size() > phase
            ? envelope.size() - phase : 0;
        const std::size_t beat_count = static_cast<std::size_t>(
            static_cast<double>(available) / beat_bins);
        if (beat_count < 12)
            continue;

        std::vector<Transient> beat_energy;
        beat_energy.reserve(beat_count);
        for (std::size_t beat = 0; beat < beat_count; ++beat) {
            const std::size_t first = phase + static_cast<std::size_t>(
                static_cast<double>(beat) * beat_bins);
            const std::size_t last = std::min(envelope.size(),
                phase + static_cast<std::size_t>(
                    static_cast<double>(beat + 1) * beat_bins));
            if (first >= last || first >= envelope.size())
                break;

            double sum = 0.0;
            for (std::size_t i = first; i < last; ++i)
                sum += envelope[i];
            const float mean_energy = static_cast<float>(
                sum / static_cast<double>(last - first));
            beat_energy.push_back(Transient(
                static_cast<std::size_t>(
                    static_cast<double>(beat) * beat_frames),
                mean_energy));
        }

        const TimeSignatureEstimate candidate =
            estimate(beat_energy, buffer.sample_rate(), bpm);
        if (candidate.valid() &&
            (!best_estimate.valid() ||
             candidate.confidence > best_estimate.confidence)) {
            best_estimate = candidate;
        }
    }

    return best_estimate;
}

} // namespace audio
} // namespace rms
