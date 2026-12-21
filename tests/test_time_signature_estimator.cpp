#include "rms/audio/time_signature_estimator.h"
#include "rms/audio/audio_buffer.h"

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

    // A clear two-beat accent cycle must be identified as 2/4.
    std::vector<rms::audio::Transient> two_four;
    const float two_four_pattern[] = {1.0f, 0.22f};
    for (int i = 0; i < 32; ++i) {
        two_four.push_back(rms::audio::Transient(
            static_cast<std::size_t>(i * beat_frames),
            two_four_pattern[i % 2]));
    }
    const rms::audio::TimeSignatureEstimate march =
        rms::audio::TimeSignatureEstimator::estimate(
            two_four, sample_rate, 120.0);
    if (!march.valid() || march.numerator != 2 ||
        march.denominator != 4 || march.confidence < 0.45) {
        std::cerr << "Expected a 2/4 estimate." << std::endl;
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


    // The full-audio path must recover meter from sustained melodic energy,
    // even when no explicit transient list is supplied.
    const std::uint32_t melodic_rate = 8000;
    const int frames_per_beat = 4000;
    const float energy_pattern[] = {1.0f, 0.25f, 0.45f, 0.25f};
    std::vector<float> melodic_samples;
    for (int frame = 0; frame < frames_per_beat * 16; ++frame) {
        const int beat = frame / frames_per_beat;
        const double phase = 2.0 * 3.14159265358979323846 *
            220.0 * static_cast<double>(frame) / melodic_rate;
        melodic_samples.push_back(energy_pattern[beat % 4] *
            static_cast<float>(0.5 * std::sin(phase)));
    }
    const rms::audio::AudioBuffer melodic_buffer(
        melodic_rate, 1, melodic_samples);
    const rms::audio::TimeSignatureEstimate melodic_meter =
        rms::audio::TimeSignatureEstimator::estimate(melodic_buffer, 120.0);
    if (!melodic_meter.valid() || melodic_meter.numerator != 4 ||
        melodic_meter.denominator != 4) {
        std::cerr << "Expected 4/4 from full-audio melodic energy."
                  << std::endl;
        return EXIT_FAILURE;
    }

    // The full-audio RMS path must also retain a two-beat cycle.
    std::vector<float> two_four_samples;
    const float melodic_two_four[] = {1.0f, 0.22f};
    for (int frame = 0; frame < frames_per_beat * 16; ++frame) {
        const int beat = frame / frames_per_beat;
        const double phase = 2.0 * 3.14159265358979323846 *
            220.0 * static_cast<double>(frame) / melodic_rate;
        two_four_samples.push_back(melodic_two_four[beat % 2] *
            static_cast<float>(0.5 * std::sin(phase)));
    }
    const rms::audio::AudioBuffer two_four_buffer(
        melodic_rate, 1, two_four_samples);
    const rms::audio::TimeSignatureEstimate melodic_two_four_estimate =
        rms::audio::TimeSignatureEstimator::estimate(two_four_buffer, 120.0);
    if (!melodic_two_four_estimate.valid() ||
        melodic_two_four_estimate.numerator != 2 ||
        melodic_two_four_estimate.denominator != 4) {
        std::cerr << "Expected 2/4 from full-audio melodic energy."
                  << std::endl;
        return EXIT_FAILURE;
    }

    // A short leading silence shifts the musical downbeat away from frame
    // zero. The full-audio estimator should search the beat phase.
    std::vector<float> shifted_two_four_samples(1400, 0.0f);
    for (int frame = 0; frame < frames_per_beat * 16; ++frame) {
        const int beat = frame / frames_per_beat;
        const double phase = 2.0 * 3.14159265358979323846 *
            220.0 * static_cast<double>(frame) / melodic_rate;
        shifted_two_four_samples.push_back(
            melodic_two_four[beat % 2] *
            static_cast<float>(0.5 * std::sin(phase)));
    }
    const rms::audio::AudioBuffer shifted_two_four_buffer(
        melodic_rate, 1, shifted_two_four_samples);
    const rms::audio::TimeSignatureEstimate shifted_meter =
        rms::audio::TimeSignatureEstimator::estimate(
            shifted_two_four_buffer, 120.0);
    if (!shifted_meter.valid() || shifted_meter.numerator != 2 ||
        shifted_meter.denominator != 4) {
        std::cerr << "Expected 2/4 with leading silence." << std::endl;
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
