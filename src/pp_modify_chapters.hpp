// Port of yt_dlp/postprocessor/modify_chapters.py (336 lines).
// FFmpegPostProcessor is core and is NOT ported; ModifyChaptersPP here
// inherits PostProcessor directly and the ffmpeg work (ffprobe duration,
// force_keyframes, concat) goes through the injected FfmpegRunner.
// _quote_for_ffmpeg / _concat_spec are small pure helpers from
// ffmpeg.py (core) ported here because _make_concat_opts tests need them.
// Differences from Python (deliberate):
//  - _get_supported_subs() uses FFmpegSubtitlesConvertorPP.SUPPORTED_EXTS
//    = ('srt', 'vtt', 'ass', 'lrc') as a constant.
//  - The chapter title template is evaluated through
//    PpYdl::evaluate_outtmpl (core); tests inject a minimal evaluator
//    for %(...)s / %(...)l.
#pragma once

#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "infodict.hpp"
#include "postprocessor.hpp"
#include "pp_metadataparser.hpp"

namespace ytdlp {

// One concat chunk: inpoint / outpoint / duration as '%.6f' strings.
using ConcatOpts = std::map<std::string, std::string>;

// ffmpeg side of ModifyChaptersPP (injected; tests use a fake).
struct FfmpegRunner {
    // ffprobe duration (None: unknown; fatal=true throws like Python).
    std::function<std::optional<double>(const std::string& filepath)> real_duration;
    // force_keyframes(filename, timestamps) -> keyframed temp file.
    std::function<std::string(const std::string& filename,
                              const std::vector<double>& timestamps)>
        force_keyframes;
    // concat_files(in_files, out_file, concat_opts).
    std::function<void(const std::vector<std::string>& in_files,
                       const std::string& out_file,
                       const std::vector<ConcatOpts>& concat_opts)>
        concat_files;
};

class ModifyChaptersPP : public PostProcessor {
public:
    ModifyChaptersPP(PpYdl* ydl, std::vector<std::string> remove_chapters_patterns = {},
                     std::vector<std::string> remove_sponsor_segments = {},
                     std::vector<std::pair<double, double>> remove_ranges = {},
                     std::string sponsorblock_chapter_title =
                         "[SponsorBlock]: %(category_names)l",
                     bool force_keyframes = false, FfmpegRunner runner = {});

    std::pair<std::vector<std::string>, Value> run_impl(Value info) override;

    // Pure chapter logic (translated from the Python unit tests).
    std::pair<std::vector<Value>, std::vector<Value>> mark_chapters_to_remove(
        std::vector<Value> chapters, std::vector<Value> sponsor_chapters);
    std::pair<std::vector<Value>, std::vector<Value>> remove_marked_arrange_sponsors(
        std::vector<Value> chapters);
    std::vector<ConcatOpts> make_concat_opts(const std::vector<Value>& chapters_to_remove,
                                             double duration) const;
    static std::optional<bool> duration_mismatch(std::optional<double> d1,
                                                 std::optional<double> d2, double tolerance = 2);

    // ffmpeg.py pure helpers.
    static std::string quote_for_ffmpeg(const std::string& s);
    static std::string ffmpeg_filename_argument(const std::string& file);
    static std::string concat_spec(const std::vector<std::string>& in_files,
                                   const std::vector<ConcatOpts>& concat_opts);

    // remove_chapters(filename, ranges, concat_opts, force_keyframes):
    // returns the temp output file.
    std::string remove_chapters(const std::string& filename,
                                const std::vector<Value>& ranges_to_cut,
                                const std::vector<ConcatOpts>& concat_opts,
                                bool force_keyframes = false);

    void set_sponsorblock_chapter_title(std::string t) { sponsorblock_chapter_title_ = std::move(t); }

private:
    std::vector<PyRegex> remove_chapters_patterns_;
    std::vector<std::string> remove_sponsor_segments_;
    std::vector<std::pair<double, double>> ranges_to_remove_;
    std::string sponsorblock_chapter_title_;
    bool force_keyframes_;
    FfmpegRunner runner_;

    double get_real_video_duration(const std::string& filepath, bool fatal = true);
    std::optional<double> get_real_video_duration_opt(const std::string& filepath);
    std::vector<Value> remove_tiny_rename_sponsors(std::vector<Value> chapters);
    std::vector<std::string> get_supported_subs(const Value& info);
    void fixup_chapters(Value& info);
};

}  // namespace ytdlp
