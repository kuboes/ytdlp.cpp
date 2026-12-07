// Port of yt_dlp/postprocessor/ffmpeg.py (1,182 lines):
// FFmpegPostProcessor and all its subclasses.
//
// ffmpeg/ffprobe execution goes through the injected ProcessRunner
// (tests use a fake; no test runs a real ffmpeg). Version/feature
// detection mirrors Python's class-level _version_cache /
// _features_cache with function-local statics keyed by program path.
//
// Differences from Python (deliberate):
//  - _ffmpeg_location is a constructor argument (Python: ContextVar
//    plus the ffmpeg_location param). get_param('ffmpeg_location')
//    is consulted when no explicit location is given.
//  - mutagen is not available in C++: EmbedThumbnailPP skips the
//    mutagen paths (mp4 covr, ogg/opus/flac pictures) and falls
//    through to AtomicParsley / ffmpeg. Documented in the README.
//  - _get_metadata_opts: non-string meta_* values are stringified
//    (Python raises AttributeError on .replace).
//  - get_stream_number walks the Value by hand (traverse_obj with
//    casesense=False); the comparison is string/number equality.
//  - run_ffmpeg_multiple_files / real_run_ffmpeg take
//    optional<string> paths (Python: None entries are skipped).
//  - _get_exe_version_output merges stdout+stderr (Python:
//    stderr=STDOUT) and returns nullopt when the binary cannot be
//    started (Popen raises OSError there).
#pragma once

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "infodict.hpp"
#include "postprocessor.hpp"
#include "process_runner.hpp"

namespace ytdlp {

class FFmpegPostProcessorError : public PostProcessingError {
public:
    explicit FFmpegPostProcessorError(const std::string& msg) : PostProcessingError(msg) {}
};

// EXT_TO_OUT_FORMATS (ffmpeg.py).
const std::map<std::string, std::string>& ext_to_out_formats();

// ACODECS: name -> (ext, encoder, extra opts).
struct ACodecInfo {
    std::string ext;
    std::optional<std::string> encoder;  // nullopt == no -acodec flag
    std::vector<std::string> opts;
};
const std::map<std::string, ACodecInfo>& acodecs();

// MEDIA_EXTENSIONS (utils/_utils.py).
const std::vector<std::string>& media_common_video();
const std::vector<std::string>& media_common_audio();
const std::vector<std::string>& media_thumbnails();
const std::vector<std::string>& media_subtitles();

// create_mapping_re / resolve_mapping (ffmpeg.py).
// mapping_matches: does `mapping` fully match the format mapping
// regex for `supported` (e.g. 'mp3/aac', 'best>mp3')?
bool mapping_matches(const std::string& mapping, const std::vector<std::string>& supported);
// resolve_mapping(source, mapping): (target, error_message).
// error_message is set when the source already is the target or no
// mapping was found; target is nullopt in the latter case.
std::pair<std::optional<std::string>, std::optional<std::string>> resolve_mapping(
    const std::string& source, const std::string& mapping);

// imghdr.what (compat/imghdr.py): image type by magic bytes.
std::optional<std::string> imghdr_what_bytes(const std::vector<uint8_t>& data);
std::optional<std::string> imghdr_what(const std::string& path);

struct FfmpegFeatures {
    bool fdk = false;
    bool setts = false;
    bool needs_adtstoasc = false;
};

class FFmpegPostProcessor : public PostProcessor {
public:
    FFmpegPostProcessor(PpYdl* ydl, ProcessRunner runner = default_process_runner(),
                        std::optional<std::string> ffmpeg_location = std::nullopt);
    // For subclasses: pp_name is the pp_key() (e.g. "ExtractAudio").
    FFmpegPostProcessor(PpYdl* ydl, std::string pp_name, ProcessRunner runner,
                        std::optional<std::string> ffmpeg_location = std::nullopt);

    // -- version / availability (lazy, cached per program path) --
    bool available();
    std::optional<std::string> version();
    std::string basename();  // "" when unavailable (Python: None)
    const FfmpegFeatures& features();
    bool probe_available();
    std::optional<std::string> probe_version();
    std::string probe_basename();
    std::string executable();        // "" when unavailable
    std::string probe_executable();  // "" when unavailable
    const std::map<std::string, std::string>& paths() const { return paths_; }

    void check_version();
    std::optional<std::string> get_audio_codec(const std::string& path);
    Value get_metadata_object(const std::string& path,
                              const std::vector<std::string>& opts = {});
    // (stream index or nullopt, stream count).
    std::pair<std::optional<int>, int> get_stream_number(const std::string& path,
                                                         const std::vector<std::string>& keys,
                                                         const Value& value);

    // Pure helpers (also used by ModifyChaptersPP's port).
    static std::string ffmpeg_filename_argument(const std::string& fn);
    static std::string quote_for_ffmpeg(const std::string& s);
    static std::vector<std::string> stream_copy_opts(bool copy = true,
                                                     const std::string& ext = "");
    static std::optional<bool> duration_mismatch(std::optional<double> d1,
                                                 std::optional<double> d2, double tolerance = 2);

    std::string run_ffmpeg(const std::string& path, const std::optional<std::string>& out_path,
                           const std::vector<std::string>& opts,
                           const std::vector<int>& expected_retcodes = {0});
    std::string run_ffmpeg_multiple_files(const std::vector<std::string>& input_paths,
                                          const std::optional<std::string>& out_path,
                                          const std::vector<std::string>& opts,
                                          const std::vector<int>& expected_retcodes = {0});
    std::string real_run_ffmpeg(
        const std::vector<std::pair<std::optional<std::string>, std::vector<std::string>>>& input_path_opts,
        const std::vector<std::pair<std::optional<std::string>, std::vector<std::string>>>& output_path_opts,
        const std::vector<int>& expected_retcodes = {0});

    std::string force_keyframes(const std::string& filename,
                                const std::vector<double>& timestamps);
    void concat_files(const std::vector<std::string>& in_files, const std::string& out_file,
                      const std::vector<std::map<std::string, std::string>>& concat_opts = {});

    void fixup_chapters(Value& info);
    std::optional<double> get_real_video_duration(const std::string& filepath, bool fatal = true);

    // _get_exe_version_output(path, args): merged stdout+stderr, or
    // nullopt when the binary cannot be started.
    std::optional<std::string> exe_version_output(const std::string& path,
                                                  const std::vector<std::string>& args);

protected:
    ProcessRunner runner_;
    std::map<std::string, std::string> paths_;

private:
    // (version, features) for a program path; cached across instances.
    std::pair<std::optional<std::string>, FfmpegFeatures> get_ffmpeg_version(
        const std::string& prog);
    std::map<std::string, std::string> determine_executables(
        const std::optional<std::string>& location);
    std::optional<std::string> version_;
    std::optional<std::string> probe_version_;
    std::string basename_;
    std::string probe_basename_;
    FfmpegFeatures features_;
    bool basename_computed_ = false;
    bool probe_basename_computed_ = false;
};

// ---- subclasses (ffmpeg.py) ----

class FFmpegExtractAudioPP : public FFmpegPostProcessor {
public:
    FFmpegExtractAudioPP(PpYdl* ydl, const std::string& preferredcodec = "best",
                         std::optional<double> preferredquality = std::nullopt,
                         bool nopostoverwrites = false,
                         ProcessRunner runner = default_process_runner());
    std::pair<std::vector<std::string>, Value> run_impl(Value info) override;
    std::vector<std::string> quality_args(const std::string& codec);

private:
    std::string mapping_;
    std::optional<double> preferredquality_;
    bool nopostoverwrites_;
    void run_ffmpeg_audio(const std::string& path, const std::string& out_path,
                          const std::optional<std::string>& codec,
                          const std::vector<std::string>& more_opts);
};

class FFmpegVideoConvertorPP : public FFmpegPostProcessor {
public:
    FFmpegVideoConvertorPP(PpYdl* ydl, const std::string& preferedformat = "",
                           ProcessRunner runner = default_process_runner());
    std::pair<std::vector<std::string>, Value> run_impl(Value info) override;
    static std::vector<std::string> options_for(const std::string& target_ext);

protected:
    std::string mapping_;
    std::string action_ = "converting";
};

class FFmpegVideoRemuxerPP : public FFmpegVideoConvertorPP {
public:
    FFmpegVideoRemuxerPP(PpYdl* ydl, const std::string& preferedformat = "mkv",
                         ProcessRunner runner = ProcessRunner());
    static std::vector<std::string> options_for(const std::string& target_ext);
};

class FFmpegEmbedSubtitlePP : public FFmpegPostProcessor {
public:
    FFmpegEmbedSubtitlePP(PpYdl* ydl, bool already_have_subtitle = false,
                          ProcessRunner runner = default_process_runner());
    std::pair<std::vector<std::string>, Value> run_impl(Value info) override;

private:
    bool already_have_subtitle_;
};

class FFmpegMetadataPP : public FFmpegPostProcessor {
public:
    FFmpegMetadataPP(PpYdl* ydl, bool add_metadata = true, bool add_chapters = true,
                     Value add_infojson = Value("if_exists"),
                     ProcessRunner runner = default_process_runner());
    std::pair<std::vector<std::string>, Value> run_impl(Value info) override;
    static std::vector<std::string> options_for(const std::string& target_ext);
    // Writes the ffmetadata chapter file; returns ['-map_metadata', '1'].
    static std::vector<std::string> chapter_opts(const std::vector<Value>& chapters,
                                                 const std::string& metadata_filename);
    std::vector<std::string> metadata_opts(const Value& info);
    std::vector<std::string> infojson_opts(Value& info);

private:
    bool add_metadata_;
    bool add_chapters_;
    Value add_infojson_;
};

class FFmpegMergerPP : public FFmpegPostProcessor {
public:
    explicit FFmpegMergerPP(PpYdl* ydl, ProcessRunner runner = default_process_runner());
    std::pair<std::vector<std::string>, Value> run_impl(Value info) override;
    bool can_merge() { return true; }
};

class FFmpegFixupPostProcessor : public FFmpegPostProcessor {
public:
    using FFmpegPostProcessor::FFmpegPostProcessor;

protected:
    void fixup(const std::string& msg, const std::string& filename,
               const std::vector<std::string>& options);
};

class FFmpegFixupStretchedPP : public FFmpegFixupPostProcessor {
public:
    using FFmpegFixupPostProcessor::FFmpegFixupPostProcessor;
    std::pair<std::vector<std::string>, Value> run_impl(Value info) override;
};

class FFmpegFixupM4aPP : public FFmpegFixupPostProcessor {
public:
    using FFmpegFixupPostProcessor::FFmpegFixupPostProcessor;
    std::pair<std::vector<std::string>, Value> run_impl(Value info) override;
};

class FFmpegFixupM3u8PP : public FFmpegFixupPostProcessor {
public:
    using FFmpegFixupPostProcessor::FFmpegFixupPostProcessor;
    std::pair<std::vector<std::string>, Value> run_impl(Value info) override;
    bool needs_fixup(const Value& info);

private:
};

class FFmpegFixupTimestampPP : public FFmpegFixupPostProcessor {
public:
    FFmpegFixupTimestampPP(PpYdl* ydl, double trim = 0.001,
                           ProcessRunner runner = default_process_runner(),
                           std::optional<std::string> ffmpeg_location = std::nullopt);
    std::pair<std::vector<std::string>, Value> run_impl(Value info) override;

private:
    std::string trim_;
};

class FFmpegCopyStreamPP : public FFmpegFixupPostProcessor {
public:
    using FFmpegFixupPostProcessor::FFmpegFixupPostProcessor;
    std::pair<std::vector<std::string>, Value> run_impl(Value info) override;
    virtual std::string message() const { return "Copying stream"; }
};

class FFmpegFixupDurationPP : public FFmpegCopyStreamPP {
public:
    using FFmpegCopyStreamPP::FFmpegCopyStreamPP;
    std::string message() const override { return "Fixing video duration"; }
};

class FFmpegFixupDuplicateMoovPP : public FFmpegCopyStreamPP {
public:
    using FFmpegCopyStreamPP::FFmpegCopyStreamPP;
    std::string message() const override { return "Fixing duplicate MOOV atoms"; }
};

class FFmpegSubtitlesConvertorPP : public FFmpegPostProcessor {
public:
    FFmpegSubtitlesConvertorPP(PpYdl* ydl, const std::string& format = "",
                               ProcessRunner runner = default_process_runner());
    std::pair<std::vector<std::string>, Value> run_impl(Value info) override;

private:
    std::string format_;
};

class FFmpegSplitChaptersPP : public FFmpegPostProcessor {
public:
    FFmpegSplitChaptersPP(PpYdl* ydl, bool force_keyframes = false,
                          ProcessRunner runner = default_process_runner());
    std::pair<std::vector<std::string>, Value> run_impl(Value info) override;

private:
    bool force_keyframes_;
    std::string prepare_filename(int number, const Value& chapter, const Value& info);
    std::optional<std::pair<std::string, std::vector<std::string>>> ffmpeg_args_for_chapter(
        int number, Value& chapter, const Value& info);
};

class FFmpegThumbnailsConvertorPP : public FFmpegPostProcessor {
public:
    FFmpegThumbnailsConvertorPP(PpYdl* ydl, const std::string& format = "",
                                ProcessRunner runner = default_process_runner());
    std::pair<std::vector<std::string>, Value> run_impl(Value info) override;
    void fixup_webp(Value& info, int idx = -1);
    static bool is_webp(const std::string& path);
    static std::vector<std::string> options_for(const std::string& target_ext);
    std::string convert_thumbnail(const std::string& thumbnail_filename,
                                  const std::string& target_ext);

private:
    std::string mapping_;
};

class FFmpegConcatPP : public FFmpegPostProcessor {
public:
    FFmpegConcatPP(PpYdl* ydl, bool only_multi_video = false,
                   ProcessRunner runner = default_process_runner());
    std::pair<std::vector<std::string>, Value> run_impl(Value info) override;
    // Returns files to delete (empty when a single file was moved).
    std::vector<std::string> concat_files_checked(const std::vector<std::string>& in_files,
                                                  const std::string& out_file);

private:
    bool only_multi_video_;
    std::vector<std::string> get_codecs(const std::string& file);
};

}  // namespace ytdlp
