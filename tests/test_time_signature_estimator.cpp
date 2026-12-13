#include "rms/audio/time_signature_estimator.h"

#include <cmath>
#include <cstdlib>
#include <iostream>
#include <vector>

int main() {
    const std::uint32_t sample_rate = 44100;
    const double beat_frames = 22050.0; // 120 BPM
    std::vector<rms::audio::Transient> four_four;
    const float pattern[] = {1.0f, 0.25f, 0.45f, 0.25f};
    for (int i = 0; i < 32; ++i) {
        four_four.push_back(rms::audio::Transient(
            static_cast<std::size_t>(i * beat_frames), pattern[i % 4]));
    }
    const rms::audio::TimeSignatureEstimate estimate =
        rms::audio::TimeSignatureEstimator::estimate(
            four_four, sample_rate, 120.0);
    if (!estimate.valid() || estimate.numerator != 4 ||
        estimate.denominator != 4 || estimate.confidence <= 0.0) {
        std::cerr << "Expected a confident 4/4 estimate." << std::endl;
        return EXIT_FAILURE;
    }

    std::vector<rms::audio::Transient> three_four;
    const float waltz_pattern[] = {1.0f, 0.2f, 0.2f};
    for (int i = 0; i < 30; ++i) {
        three_four.push_back(rms::audio::Transient(
            static_cast<std::size_t>(i * beat_frames), waltz_pattern[i % 3]));
    }
    const rms::audio::TimeSignatureEstimate waltz =
        rms::audio::TimeSignatureEstimator::estimate(
            three_four, sample_rate, 120.0);
    if (!waltz.valid() || waltz.numerator != 3 ||
        waltz.denominator != 4) {
        std::cerr << "Expected a 3/4 estimate." << std::endl;
        return EXIT_FAILURE;
    }

    const std::vector<rms::audio::Transient> insufficient = {
        rms::audio::Transient(0, 1.0f),
        rms::audio::Transient(22050, 0.2f)
    };
    const rms::audio::TimeSignatureEstimate unknown =
        rms::audio::TimeSignatureEstimator::estimate(
            insufficient, sample_rate, 120.0);
    if (unknown.valid()) {
        std::cerr << "Insufficient events should not estimate a meter."
                  << std::endl;
        return EXIT_FAILURE;
    }

    bool invalid_input_rejected = false;
    try {
        rms::audio::TimeSignatureEstimator::estimate(four_four, 0, 120.0);
    } catch (const std::invalid_argument&) {
        invalid_input_rejected = true;
    }
    if (!invalid_input_rejected) {
        std::cerr << "Invalid sample rate was not rejected." << std::endl;
        return EXIT_FAILURE;
    }

    std::cout << "TimeSignatureEstimator tests passed." << std::endl;
    return EXIT_SUCCESS;
}
