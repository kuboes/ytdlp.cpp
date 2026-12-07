// EmbedThumbnailPP: embed thumbnail images into media files.
// Port of yt_dlp/postprocessor/embedthumbnail.py (232 lines).
//
// Python embeds thumbnails via three mechanisms, in order:
//   1. mutagen (mp4 covr, ogg/opus/flac pictures)
//   2. AtomicParsley (mp4/m4a/m4v/mov, --artwork)
//   3. ffmpeg (mp3, mkv/mka, and mp4-family fallback)
// C++ has no mutagen: mechanism 1 is skipped entirely (mp4 falls
// through to AtomicParsley, then ffmpeg), and ogg/opus/flac raise
// EmbedThumbnailPPError('module mutagen was not found...'), exactly
// as Python does when mutagen is absent.  See README.

#pragma once

#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "infodict.hpp"
#include "pp_ffmpeg.hpp"
#include "process_runner.hpp"

namespace ytdlp {

class EmbedThumbnailPPError : public PostProcessingError {
public:
    using PostProcessingError::PostProcessingError;
};

class EmbedThumbnailPP : public FFmpegPostProcessor {
public:
    // `atomicparsley_path`: when set, AtomicParsley is used without
    // probing the system (lets tests inject a fake name + fake runner
    // so no real binary is ever executed).  When unset, the system is
    // probed for 'AtomicParsley' / 'atomicparsley' /
    // 'libatomicparsley.so' via check_executable(x, ['-v']).
    EmbedThumbnailPP(PpYdl* ydl, bool already_have_thumbnail = false,
                     ProcessRunner runner = ProcessRunner(),
                     std::optional<std::string> atomicparsley_path = std::nullopt);

    std::pair<std::vector<std::string>, Value> run_impl(Value info) override;

    // Runs AtomicParsley (`--artwork <thumb> -o <temp>`) on `filepath`.
    // Returns true on success.  `temp_filename` is the output path.
    bool run_atomicparsley(const std::string& atomicparsley, const std::string& thumbnail_filename,
                           const std::string& filepath, const std::string& temp_filename);

private:
    bool already_have_thumbnail_;
    std::optional<std::string> atomicparsley_path_;
};

}  // namespace ytdlp
