#include "rms/audio/audio_import_config.h"

#include <cassert>
#include <iostream>

int main() {
    rms::audio::AudioImportConfig config;
    assert(config.frames_per_waveform_point == 1024);
    assert(config.allow_wav);
    assert(config.allow_wave);
    assert(!config.allow_unknown_extensions);
#ifdef RMS_ENABLE_SNDFILE
    assert(config.allow_mp3);
    assert(config.allow_flac);
    assert(config.allow_ogg);
    assert(config.allowed_extensions().size() == 6);
#else
    assert(!config.allow_mp3);
    assert(!config.allow_flac);
    assert(!config.allow_ogg);
    assert(config.allowed_extensions().size() == 2);
#endif
    assert(config.allows_path("track.wav"));
    assert(config.allows_path("track.wave"));
#ifdef RMS_ENABLE_SNDFILE
    assert(config.allows_path("track.flac"));
#else
    assert(!config.allows_path("track.flac"));
#endif
    assert(config.is_valid());
    assert(config.validation_error().empty());

    config.frames_per_waveform_point = 0;
    assert(!config.is_valid());
    assert(!config.validation_error().empty());

    config.frames_per_waveform_point = 256;
    config.allow_wav = false;
    config.allow_wave = false;
    assert(config.is_valid());
    assert(!config.allows_path("track.wav"));
    assert(!config.allows_path("track.wave"));
    config.allow_mp3 = true;
    config.allow_flac = true;
    config.allow_ogg = true;
    assert(config.allows_path("track.mp3"));
    assert(config.allows_path("track.flac"));
    assert(config.allows_path("track.ogg"));
    config.allow_unknown_extensions = true;
    assert(config.allows_path("track.aiff"));
    config.allow_mp3 = false;
    config.allow_flac = false;
    config.allow_ogg = false;
    assert(config.allowed_extensions().empty());

    std::cout << "AudioImportConfig tests passed.\n";
    return 0;
}
