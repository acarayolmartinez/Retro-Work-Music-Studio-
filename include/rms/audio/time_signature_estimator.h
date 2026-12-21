#ifndef RMS_AUDIO_TIME_SIGNATURE_ESTIMATOR_H
#define RMS_AUDIO_TIME_SIGNATURE_ESTIMATOR_H

#include "rms/audio/transient_detector.h"
#include "rms/audio/audio_buffer.h"

#include <cstdint>
#include <vector>

namespace rms {
namespace audio {

struct TimeSignatureEstimate {
    int numerator;
    int denominator;
    double confidence;

    TimeSignatureEstimate(int beats = 0, int unit = 0,
                           double certainty = 0.0)
        : numerator(beats), denominator(unit), confidence(certainty) {}

    bool valid() const { return numerator > 0 && denominator > 0; }
};

class TimeSignatureEstimator {
public:
    // Heuristic estimate from the periodicity of transient strengths.
    // Requires at least three candidate bars; confidence is in [0, 1].
    // The pulse sequence is assumed to contain approximately one transient
    // per beat/subdivision, so ambiguous material returns an invalid estimate.
    static TimeSignatureEstimate estimate(
        const std::vector<Transient>& transients,
        std::uint32_t sample_rate,
        double bpm);

    // Estimates meter from beat-aligned RMS energy over the complete signal.
    static TimeSignatureEstimate estimate(
        const AudioBuffer& buffer,
        double bpm);
};

} // namespace audio
} // namespace rms

#endif
