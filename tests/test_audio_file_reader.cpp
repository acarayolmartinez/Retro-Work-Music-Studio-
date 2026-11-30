#include "rms/audio/audio_file_reader.h"

#include <cstdio>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

#ifdef RMS_ENABLE_SNDFILE
#include <sndfile.h>
#endif

namespace {

void write_u32(std::ofstream& out, std::uint32_t value) {
    out.put(static_cast<char>(value & 0xff));
    out.put(static_cast<char>((value >> 8) & 0xff));
    out.put(static_cast<char>((value >> 16) & 0xff));
    out.put(static_cast<char>((value >> 24) & 0xff));
}
void append_u16(std::vector<unsigned char>& out, std::uint16_t value) {
    out.push_back(static_cast<unsigned char>(value & 0xff));
    out.push_back(static_cast<unsigned char>((value >> 8) & 0xff));
}
void append_u32(std::vector<unsigned char>& out, std::uint32_t value) {
    for (int i = 0; i < 4; ++i) out.push_back(static_cast<unsigned char>((value >> (8 * i)) & 0xff));
}
void append_id(std::vector<unsigned char>& out, const char* id) {
    for (int i = 0; i < 4; ++i) out.push_back(static_cast<unsigned char>(id[i]));
}

void write_fixture(const std::string& path, std::uint16_t bits,
                   std::uint16_t channels, std::uint16_t format = 1,
                   bool extra_chunk = false) {
    std::vector<unsigned char> body;
    append_id(body, "WAVE");
    if (extra_chunk) {
        append_id(body, "JUNK"); append_u32(body, 1); body.push_back(0x42);
        body.push_back(0);
    }
    append_id(body, "fmt "); append_u32(body, 16);
    append_u16(body, format); append_u16(body, channels);
    append_u32(body, 44100); append_u32(body, 44100 * channels * (bits / 8));
    append_u16(body, static_cast<std::uint16_t>(channels * (bits / 8)));
    append_u16(body, bits);
    std::vector<unsigned char> pcm;
    if (channels == 2) {
        // One complete stereo frame: left channel at negative full scale,
        // right channel at positive full scale.
        if (bits == 8) {
            pcm.push_back(0); pcm.push_back(255);
        } else if (bits == 16) {
            append_u16(pcm, 0x8000); append_u16(pcm, 0x7fff);
        } else if (bits == 24) {
            pcm.push_back(0); pcm.push_back(0); pcm.push_back(0x80);
            pcm.push_back(0xff); pcm.push_back(0xff); pcm.push_back(0x7f);
        } else {
            append_u32(pcm, 0x80000000u); append_u32(pcm, 0x7fffffffu);
        }
    } else if (bits == 8) {
        pcm.push_back(0); pcm.push_back(128); pcm.push_back(255);
    } else if (bits == 16) {
        append_u16(pcm, 0x8000); append_u16(pcm, 0); append_u16(pcm, 0x7fff);
    } else if (bits == 24) {
        pcm.push_back(0); pcm.push_back(0); pcm.push_back(0x80);
        pcm.push_back(0); pcm.push_back(0); pcm.push_back(0);
        pcm.push_back(0xff); pcm.push_back(0xff); pcm.push_back(0x7f);
    } else {
        append_u32(pcm, 0x80000000u); append_u32(pcm, 0);
        append_u32(pcm, 0x7fffffffu);
    }
    append_id(body, "data"); append_u32(body, static_cast<std::uint32_t>(pcm.size()));
    body.insert(body.end(), pcm.begin(), pcm.end());
    if (pcm.size() & 1u) body.push_back(0);

    std::ofstream out(path.c_str(), std::ios::binary);
    out.write("RIFF", 4);
    write_u32(out, static_cast<std::uint32_t>(body.size()));
    out.write(reinterpret_cast<const char*>(&body[0]),
              static_cast<std::streamsize>(body.size()));
}

bool near(float a, float b) { return (a - b < 0.0001f) && (b - a < 0.0001f); }

void test_bit_depth(std::uint16_t bits, const std::string& path) {
    write_fixture(path, bits, 1, 1, bits == 8);
    const rms::audio::AudioBuffer buffer = rms::audio::AudioFileReader::read_wav(path);
    if (buffer.sample_rate() != 44100 || buffer.channel_count() != 1 ||
        buffer.frame_count() != 3 || !near(buffer.samples()[0], -1.0f) ||
        !near(buffer.samples()[1], 0.0f) || buffer.samples()[2] < 0.99f) {
        throw std::runtime_error("PCM decoding failed for " + std::to_string(bits) + " bits");
    }
    std::remove(path.c_str());
}


void test_rejects_non_wav_header(const std::string& path) {
    {
        std::ofstream out(path.c_str(), std::ios::binary);
        const unsigned char bytes[] = {
            0x86, 0xb4, 0x96, 0x5f, 0x19, 0x3e, 0x2d, 0x0d,
            0x27, 0x2b, 0x5a, 0xa8, 0xb8, 0xa1, 0xe1, 0xfa
        };
        out.write(reinterpret_cast<const char*>(bytes), sizeof(bytes));
    }

    bool informative_error = false;
    try {
        rms::audio::AudioFileReader::read_wav(path);
    } catch (const std::runtime_error& error) {
        const std::string message(error.what());
        informative_error =
            message.find("missing RIFF/WAVE signature") != std::string::npos &&
            message.find("wrong extension") != std::string::npos;
    }
    std::remove(path.c_str());
    if (!informative_error) {
        throw std::runtime_error("Non-WAV data did not produce a useful diagnostic.");
    }
}

void test_rejects(const std::string& path) {
    write_fixture(path, 16, 1, 3);
    bool rejected = false;
    try { rms::audio::AudioFileReader::read_wav(path); }
    catch (const std::runtime_error&) { rejected = true; }
    std::remove(path.c_str());
    if (!rejected) throw std::runtime_error("Non-PCM WAV was not rejected.");
}


#ifdef RMS_ENABLE_SNDFILE
void test_sndfile_format(const std::string& path, int format,
                         bool expect_lossless) {
    SF_INFO info;
    info.frames = 0;
    info.samplerate = 44100;
    info.channels = 1;
    info.format = format;

    if (sf_format_check(&info) == 0) {
        std::cout << "Skipping unsupported libsndfile test format: "
                  << path << '\\n';
        return;
    }

    SNDFILE* output = sf_open(path.c_str(), SFM_WRITE, &info);
    if (output == 0) {
        throw std::runtime_error(std::string("Unable to create fixture: ") +
                                 sf_strerror(0));
    }

    const float source[] = {-0.75f, 0.0f, 0.5f, 0.25f};
    const sf_count_t written = sf_writef_float(output, source, 4);
    const int close_result = sf_close(output);
    if (written != 4 || close_result != 0) {
        std::remove(path.c_str());
        throw std::runtime_error("Unable to write libsndfile fixture.");
    }

    try {
        const rms::audio::AudioBuffer decoded =
            rms::audio::AudioFileReader::read_audio(path);
        if (decoded.sample_rate() != 44100 ||
            decoded.channel_count() != 1 || decoded.frame_count() != 4) {
            throw std::runtime_error("libsndfile decoded incorrect stream metadata.");
        }
        for (std::size_t i = 0; i < decoded.samples().size(); ++i) {
            if (!std::isfinite(decoded.samples()[i])) {
                throw std::runtime_error("libsndfile returned a non-finite sample.");
            }
        }
        if (expect_lossless &&
            (!near(decoded.samples()[0], source[0]) ||
             !near(decoded.samples()[2], source[2]))) {
            throw std::runtime_error("Lossless libsndfile decoding changed PCM samples.");
        }
    } catch (...) {
        std::remove(path.c_str());
        throw;
    }
    std::remove(path.c_str());
}
#endif

} // namespace

int main() {
    try {
        test_bit_depth(8, "rms_test_8bit.wav");
        test_bit_depth(16, "rms_test_16bit.wav");
        test_bit_depth(24, "rms_test_24bit.wav");
        test_bit_depth(32, "rms_test_32bit.wav");
        const std::string stereo_path = "rms_test_stereo.wav";
        write_fixture(stereo_path, 16, 2);
        const rms::audio::AudioBuffer stereo =
            rms::audio::AudioFileReader::read_wav(stereo_path);
        std::remove(stereo_path.c_str());
        if (stereo.channel_count() != 2 || stereo.frame_count() != 1) {
            throw std::runtime_error("Stereo WAV metadata was not read correctly.");
        }
        test_rejects("rms_test_non_pcm.wav");
        test_rejects_non_wav_header("rms_test_invalid_header.wav");
#ifdef RMS_ENABLE_SNDFILE
        test_sndfile_format("rms_test_reader.flac",
                            SF_FORMAT_FLAC | SF_FORMAT_PCM_16, true);
        test_sndfile_format("rms_test_reader.ogg",
                            SF_FORMAT_OGG | SF_FORMAT_VORBIS, false);
#endif
        std::cout << "All AudioFileReader tests passed.\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
