// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "aw/project.hpp"
#include <cstddef>

namespace aw {
struct MediaReference {
    std::filesystem::path source;
    std::size_t clips{}, pads{};
    double requiredSeconds{};
    bool available{};
};
struct AudioInfo {
    double seconds{}, sampleRate{};
    unsigned channels{}, bitDepth{};
};
struct WaveformPeak { float minimum{}, maximum{}; };
struct Waveform {
    AudioInfo info;
    // All channels combined, one signed min/max pair per equal source-time bin.
    std::vector<WaveformPeak> peaks;
};
class ProjectMedia {
public:
    static std::vector<MediaReference> list(const Project&);
    // Caller supplies the duration verified by the audio decoder.
    // All references are changed together, without altering source files.
    static std::size_t relink(Project&, const std::filesystem::path& oldSource,
                              const std::filesystem::path& replacement,double decodedSeconds);
};
enum class ExportFormat { wav, flac };
struct ExportOptions {
    ExportFormat format{ExportFormat::wav};
    double sampleRate{48000};
    int bitDepth{24};
    bool mono{};
    bool normalize{};
    // Fixed extra time, e.g. to preserve a reverb tail.
    double tailSeconds{};
};
}
