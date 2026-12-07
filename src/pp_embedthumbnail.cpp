// EmbedThumbnailPP implementation.  Port of
// yt_dlp/postprocessor/embedthumbnail.py (232 lines).

#include "pp_embedthumbnail.hpp"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <regex>

#include "postprocessor.hpp"
#include "utils_misc.hpp"
#include "utils_str.hpp"

namespace ytdlp {
namespace fs = std::filesystem;

namespace {

std::string lower_str(std::string s) {
    for (auto& c : s) c = (char)std::tolower((unsigned char)c);
    return s;
}

bool file_exists(const std::string& path) {
    std::error_code ec;
    return fs::is_regular_file(path, ec);
}

std::string trim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return "";
    size_t b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}

std::string file_ext(const std::string& filename) {
    size_t dot = filename.find_last_of('.');
    size_t slash = filename.find_last_of("/\\");
    if (dot == std::string::npos || (slash != std::string::npos && dot < slash)) return "";
    return filename.substr(dot + 1);
}

void replace_file(const std::string& from, const std::string& to) {
    std::error_code ec;
    fs::rename(from, to, ec);
    if (ec) {
        fs::copy_file(from, to, fs::copy_options::overwrite_existing, ec);
        if (!ec) fs::remove(from, ec);
    }
    if (ec) throw std::system_error(ec, "os.replace " + from + " -> " + to);
}

double file_mtime(const std::string& path) {
    std::error_code ec;
    auto t = fs::last_write_time(path, ec);
    if (ec) return 0;
    return (double)std::chrono::duration_cast<std::chrono::seconds>(t.time_since_epoch()).count();
}

}  // namespace

EmbedThumbnailPP::EmbedThumbnailPP(PpYdl* ydl, bool already_have_thumbnail, ProcessRunner runner,
                                   std::optional<std::string> atomicparsley_path)
    : FFmpegPostProcessor(ydl, "EmbedThumbnail", std::move(runner)),
      already_have_thumbnail_(already_have_thumbnail),
      atomicparsley_path_(std::move(atomicparsley_path)) {}

bool EmbedThumbnailPP::run_atomicparsley(const std::string& atomicparsley,
                                         const std::string& thumbnail_filename,
                                         const std::string& filepath,
                                         const std::string& temp_filename) {
    std::vector<std::string> cmd = {atomicparsley, filepath, "--artwork", thumbnail_filename,
                                    "-o", temp_filename};
    std::vector<std::string> extra = configuration_args("AtomicParsley");
    cmd.insert(cmd.end(), extra.begin(), extra.end());
    write_debug("AtomicParsley command line: " + shell_quote(cmd));
    ProcessResult res = runner_(cmd, ProcessOptions{});
    if (res.returncode != 0) {
        report_warning("Unable to embed thumbnails using AtomicParsley; " + trim(res.stderr_text));
        return false;
    }
    if (res.stdout_text.find("No changes") != std::string::npos) {
        report_warning("The file format doesn't support embedding a thumbnail");
        return false;
    }
    return true;
}

std::pair<std::vector<std::string>, Value> EmbedThumbnailPP::run_impl(Value info) {
    if (!restrict_to(ydl_, info, true, true, false, true)) return {{}, info};
    std::string filename = info.get_string("filepath");
    std::string temp_filename = prepend_extension(filename, "temp", std::nullopt);

    const Value* thumbs = info.find("thumbnails");
    if (!thumbs || !thumbs->is_array() || thumbs->as_array().empty()) {
        to_screen("There aren't any thumbnails to embed");
        return {{}, info};
    }
    // idx = next((-i for i, t in enumerate(reversed, 1) if t.get('filepath')))
    int idx = 0;
    {
        const auto& arr = thumbs->as_array();
        for (int i = 1; i <= (int)arr.size(); ++i) {
            const Value& t = arr[arr.size() - i];
            if (!t.get_string("filepath").empty()) {
                idx = -i;
                break;
            }
        }
        if (idx == 0) {
            to_screen("There are no thumbnails on disk");
            return {{}, info};
        }
    }
    const Value& thumb_dict = thumbs->as_array()[thumbs->as_array().size() + idx];
    std::string thumbnail_filename = thumb_dict.get_string("filepath");
    if (!file_exists(thumbnail_filename)) {
        report_warning("Skipping embedding the thumbnail because the file is missing.");
        return {{}, info};
    }

    // Correct extension for WebP file with wrong extension.
    FFmpegThumbnailsConvertorPP convertor(ydl_, "png", runner_);
    convertor.fixup_webp(info, idx);
    const Value* thumbs2 = info.find("thumbnails");
    thumbnail_filename = thumbs2->as_array()[thumbs2->as_array().size() + idx].get_string("filepath");
    std::string original_thumbnail = thumbnail_filename;

    // Convert unsupported thumbnail formats (PNG preferred; JPEG is lossy).
    std::string thumbnail_ext = lower_str(file_ext(thumbnail_filename));
    std::string ext = info.get_string("ext");
    if (ext != "mkv" && ext != "mka" && thumbnail_ext != "jpg" && thumbnail_ext != "jpeg" &&
        thumbnail_ext != "png") {
        thumbnail_filename = convertor.convert_thumbnail(thumbnail_filename, "png");
        thumbnail_ext = "png";
    }

    double mtime = file_mtime(filename);
    bool success = true;

    if (ext == "mp3") {
        std::vector<std::string> options = {"-c", "copy", "-map", "0:0", "-map", "1:0",
                                            "-write_id3v1", "1", "-id3v2_version", "3",
                                            "-metadata:s:v", "title=Album cover",
                                            "-metadata:s:v", "comment=Cover (front)"};
        to_screen("ffmpeg: Adding thumbnail to \"" + filename + "\"");
        run_ffmpeg_multiple_files({filename, thumbnail_filename}, temp_filename, options);
    } else if (ext == "mkv" || ext == "mka") {
        std::vector<std::string> options = stream_copy_opts();
        std::string mimetype = "image/" + (thumbnail_ext == "jpg" ? "jpeg" : thumbnail_ext);
        auto [old_stream, new_stream] =
            get_stream_number(filename, {"tags", "mimetype"}, Value(mimetype));
        if (old_stream) {
            options.push_back("-map");
            options.push_back("-0:" + std::to_string(*old_stream));
            --new_stream;
        }
        options.push_back("-attach");
        options.push_back(ffmpeg_filename_argument(thumbnail_filename));
        options.push_back("-metadata:s:" + std::to_string(new_stream));
        options.push_back("mimetype=" + mimetype);
        options.push_back("-metadata:s:" + std::to_string(new_stream));
        options.push_back("filename=cover." + thumbnail_ext);
        to_screen("ffmpeg: Adding thumbnail to \"" + filename + "\"");
        run_ffmpeg(filename, temp_filename, options);
    } else if (ext == "m4a" || ext == "mp4" || ext == "m4v" || ext == "mov") {
        bool prefer_atomicparsley = ydl_ && ydl_->has_compat_opt("embed-thumbnail-atomicparsley");
        // Method 1: mutagen — unavailable in C++; skip straight to
        // AtomicParsley (success stays false, as if mutagen were absent).
        success = false;
        // Method 2: AtomicParsley.
        if (!success) {
            success = true;
            std::optional<std::string> atomicparsley = atomicparsley_path_;
            if (!atomicparsley) {
                for (const std::string& cand :
                     {"AtomicParsley", "atomicparsley", "libatomicparsley.so"}) {
                    if (!check_executable(cand, {"-v"}).empty()) {
                        atomicparsley = cand;
                        break;
                    }
                }
            }
            if (!atomicparsley) {
                to_screen("Neither mutagen nor AtomicParsley was found. Falling back to ffmpeg");
                success = false;
            } else {
                if (!prefer_atomicparsley) {
                    to_screen("mutagen was not found. Falling back to AtomicParsley");
                }
                to_screen("atomicparsley: Adding thumbnail to \"" + filename + "\"");
                if (!run_atomicparsley(*atomicparsley, thumbnail_filename, filename,
                                       temp_filename)) {
                    success = false;
                }
            }
        }
        // Method 3: ffmpeg + ffprobe.
        if (!success) {
            success = true;
            try {
                std::vector<std::string> options = stream_copy_opts();
                options.push_back("-map");
                options.push_back("1");
                auto [old_stream, new_stream] =
                    get_stream_number(filename, {"disposition", "attached_pic"}, Value(1.0));
                if (old_stream) {
                    options.push_back("-map");
                    options.push_back("-0:" + std::to_string(*old_stream));
                    --new_stream;
                }
                options.push_back("-disposition:" + std::to_string(new_stream));
                options.push_back("attached_pic");
                to_screen("ffmpeg: Adding thumbnail to \"" + filename + "\"");
                run_ffmpeg_multiple_files({filename, thumbnail_filename}, temp_filename, options);
            } catch (const PostProcessingError& err) {
                success = false;
                throw EmbedThumbnailPPError(std::string("Unable to embed using ffprobe & ffmpeg; ") +
                                           err.what());
            }
        }
    } else if (ext == "ogg" || ext == "opus" || ext == "flac") {
        // mutagen is the only mechanism Python has for these.
        throw EmbedThumbnailPPError(
            "module mutagen was not found. Please install using `python3 -m pip install mutagen`");
    } else {
        throw EmbedThumbnailPPError(
            "Supported filetypes for thumbnail embedding are: mp3, mkv/mka, ogg/opus/flac, "
            "m4a/mp4/m4v/mov");
    }

    if (success && temp_filename != filename) {
        replace_file(temp_filename, filename);
    }
    try_utime(filename, mtime, mtime);
    bool converted = original_thumbnail != thumbnail_filename;
    std::vector<std::string> to_delete;
    if (converted || !already_have_thumbnail_) to_delete.push_back(thumbnail_filename);
    if (converted && !already_have_thumbnail_) to_delete.push_back(original_thumbnail);
    delete_downloaded_files(to_delete);
    return {{}, info};
}

}  // namespace ytdlp
