#include "rms/audio/tempo_estimator.h"
#include "rms/audio/audio_buffer.h"

#include <cmath>
#include <iostream>
#include <stdexcept>
#include <vector>

int main() {
    const std::vector<rms::audio::Transient> events = {
        rms::audio::Transient(0, 1.0f),
        rms::audio::Transient(22050, 0.9f),
        rms::audio::Transient(44100, 0.8f),
        rms::audio::Transient(66150, 0.9f)
    };

    const rms::audio::TempoEstimate estimate =
        rms::audio::TempoEstimator::estimate(events, 44100);
    if (std::fabs(estimate.bpm - 120.0) > 0.0001 ||
        std::fabs(estimate.confidence - 1.0) > 0.0001) {
        std::cerr << "Expected 120 BPM with full confidence." << std::endl;
        return 1;
    }

    const double bpm =
        rms::audio::TempoEstimator::estimate_bpm(events, 44100);
    if (std::fabs(bpm - 120.0) > 0.0001) {
        std::cerr << "Compatibility estimate_bpm failed." << std::endl;
        return 1;
    }

    const double half_time =
        rms::audio::TempoEstimator::estimate_bpm(
            events, 44100, 50.0, 80.0);
    if (std::fabs(half_time - 60.0) > 0.0001) {
        std::cerr << "Expected half-time candidate of 60 BPM." << std::endl;
        return 1;
    }

    const double double_time =
        rms::audio::TempoEstimator::estimate_bpm(
            events, 44100, 200.0, 260.0);
    if (std::fabs(double_time - 240.0) > 0.0001) {
        std::cerr << "Expected double-time candidate of 240 BPM."
                  << std::endl;
        return 1;
    }

    const std::vector<rms::audio::Transient> irregular = {
        rms::audio::Transient(0, 1.0f),
        rms::audio::Transient(22050, 0.9f),
        rms::audio::Transient(48510, 0.8f),
        rms::audio::Transient(66150, 0.9f)
    };
    const rms::audio::TempoEstimate less_regular =
        rms::audio::TempoEstimator::estimate(irregular, 44100);
    if (less_regular.confidence < 0.0 ||
        less_regular.confidence >= estimate.confidence) {
        std::cerr << "Irregular intervals should reduce confidence."
                  << std::endl;
        return 1;
    }

    const std::vector<rms::audio::Transient> insufficient = {
        rms::audio::Transient(0, 1.0f)
    };
    const rms::audio::TempoEstimate empty_estimate =
        rms::audio::TempoEstimator::estimate(insufficient, 44100);
    if (empty_estimate.bpm != 0.0 ||
        empty_estimate.confidence != 0.0) {
        std::cerr << "Insufficient events should return an empty estimate."
                  << std::endl;
        return 1;
    }

    const std::uint32_t rate = 8000;
    std::vector<float> melodic_samples(rate * 8, 0.0f);
    const double pi = 3.14159265358979323846;
    for (std::size_t i = 0; i < melodic_samples.size(); ++i) {
        const double t = static_cast<double>(i) / rate;
        const double phase = std::fmod(t, 0.5);
        const double envelope = 0.15 + 0.85 * std::exp(-phase * 12.0);
        melodic_samples[i] = static_cast<float>(0.5 * envelope *
            std::sin(2.0 * pi * 440.0 * t));
    }
    const rms::audio::AudioBuffer melodic(rate, 1, melodic_samples);
    const rms::audio::TempoEstimate audio_estimate =
        rms::audio::TempoEstimator::estimate(melodic);
    if (audio_estimate.bpm < 115.0 || audio_estimate.bpm > 125.0 ||
        audio_estimate.confidence <= 0.0) {
        std::cerr << "Melodic envelope tempo test failed: "
                  << audio_estimate.bpm << " BPM, confidence "
                  << audio_estimate.confidence << std::endl;
        return 1;
    }

    const std::uint32_t rate = 8000;
    std::vector<float> melodic_samples(rate * 8, 0.0f);
    const double pi = 3.14159265358979323846;
    for (std::size_t i = 0; i < melodic_samples.size(); ++i) {
        const double time = static_cast<double>(i) / rate;
        const double phase = std::fmod(time, 0.5);
        const double envelope = 0.15 + 0.85 * std::exp(-phase * 12.0);
        melodic_samples[i] = static_cast<float>(0.5 * envelope *
            std::sin(2.0 * pi * 440.0 * time));
    }
    const rms::audio::AudioBuffer melodic(rate, 1, melodic_samples);
    const rms::audio::TempoEstimate audio_estimate =
        rms::audio::TempoEstimator::estimate(melodic);
    if (audio_estimate.bpm < 115.0 || audio_estimate.bpm > 125.0 ||
        audio_estimate.confidence <= 0.0) {
        std::cerr << "Melodic envelope tempo test failed: "
                  << audio_estimate.bpm << " BPM, confidence "
                  << audio_estimate.confidence << std::endl;
        return 1;
    }

    bool rejected_invalid_range = false;
    try {
        rms::audio::TempoEstimator::estimate(
            events, 44100, 200.0, 100.0);
    } catch (const std::invalid_argument&) {
        rejected_invalid_range = true;
    }
    if (!rejected_invalid_range) {
        std::cerr << "Invalid BPM range was not rejected." << std::endl;
        return 1;
    }

    std::cout << "TempoEstimator tests passed." << std::endl;
    return 0;
}
