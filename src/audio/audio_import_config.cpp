#include "rms/audio/audio_import_config.h"

#include "rms/audio/audio_import_format.h"

namespace rms {
namespace audio {

AudioImportConfig::AudioImportConfig()
    : frames_per_waveform_point(1024),
      allow_wav(true),
      allow_wave(true),
#ifdef RMS_ENABLE_SNDFILE
      allow_mp3(true),
      allow_flac(true),
      allow_ogg(true),
#else
      allow_mp3(false),
      allow_flac(false),
      allow_ogg(false),
#endif
      allow_unknown_extensions(false) {
}

bool AudioImportConfig::is_valid() const {
    return frames_per_waveform_point > 0;
}

std::string AudioImportConfig::validation_error() const {
    if (frames_per_waveform_point == 0) {
        return "Frames per waveform point must be greater than zero.";
    }
    return std::string();
}

bool AudioImportConfig::allows_path(const std::string& path) const {
    const AudioImportFormat format = AudioImportFormatInfo::detect(path);
    const std::string ext = AudioImportFormatInfo::extension_from_path(path);
    switch (format) {
    case AudioImportFormat::Wav:
        return ext == ".wave" ? allow_wave : allow_wav;
    case AudioImportFormat::Mp3: return allow_mp3;
    case AudioImportFormat::Flac: return allow_flac;
    case AudioImportFormat::Ogg: return allow_ogg;
    default: return allow_unknown_extensions;
    }
}

std::vector<std::string> AudioImportConfig::allowed_extensions() const {
    std::vector<std::string> extensions;
    if (allow_wav) {
        extensions.push_back(".wav");
    }
    if (allow_wave) extensions.push_back(".wave");
    if (allow_mp3) extensions.push_back(".mp3");
    if (allow_flac) extensions.push_back(".flac");
    if (allow_ogg) {
        extensions.push_back(".ogg");
        extensions.push_back(".oga");
    }
    return extensions;
}

} // namespace audio
} // namespace rms
