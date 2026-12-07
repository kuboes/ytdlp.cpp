// Tests for postprocessor/embedthumbnail.py.
// Python oracle: test/test_postprocessors.py (EmbedThumbnailPP cases
// are sparse; behaviour is checked against the module source).
// All ffmpeg/ffprobe/AtomicParsley execution goes through a fake
// ProcessRunner; no real binary is ever invoked.
#include "test_common.hpp"

#include <filesystem>
#include <fstream>

#include "pp_embedthumbnail.hpp"

namespace fs = std::filesystem;
using namespace ytdlp;

namespace {

std::string tmpdir(const std::string& name) {
    fs::path d = fs::temp_directory_path() / ("ytdlp_embedthumb_test_" + name);
    std::error_code ec;
    fs::remove_all(d, ec);
    fs::create_directories(d);
    return d.string();
}

void write_file(const std::string& path, const std::string& content) {
    std::ofstream out(path, std::ios::binary);
    out << content;
}

bool has_arg(const std::vector<std::string>& argv, const std::string& want) {
    return std::find(argv.begin(), argv.end(), want) != argv.end();
}

bool has_pair(const std::vector<std::string>& argv, const std::string& a, const std::string& b) {
    for (size_t i = 0; i + 1 < argv.size(); ++i) {
        if (argv[i] == a && argv[i + 1] == b) return true;
    }
    return false;
}

struct FakeRunner {
    std::vector<std::vector<std::string>> calls;
    std::string ffprobe_json =
        R"({"streams":[{"index":0,"codec_type":"video"}],"format":{}})";
    // ffprobe -show_streams without -of json: flat ini-like output.
    std::string ffprobe_flat =
        "[STREAM]\nindex=0\ncodec_name=h264\ncodec_type=video\n[/STREAM]\n";

    ProcessResult operator()(const std::vector<std::string>& argv, const ProcessOptions&) {
        calls.push_back(argv);
        ProcessResult r;
        if (argv.empty()) {
            r.returncode = -1;
            return r;
        }
        const std::string& exe = argv[0];
        if (exe == "ffmpeg") {
            if (has_arg(argv, "-version")) {
                r.stdout_text =
                    "ffmpeg version 6.1.1\n  libavformat    60. 16.100 / 60. 16.100\n";
                return r;
            }
            if (has_arg(argv, "-bsfs")) {
                r.stdout_text = "Bitstream filters:\n aac_adtstoasc\n setts\n";
                return r;
            }
            if (has_arg(argv, "-i") && argv.size() == 3) {
                // ffmpeg -i probe only; conversion runs fall through
                // to output-file creation below.
                r.returncode = 1;
                r.stderr_text = "";
                return r;
            }
        }
        if (exe == "ffprobe") {
            if (has_arg(argv, "-version") || has_arg(argv, "-bsfs")) {
                r.stdout_text = "ffprobe version 6.1.1\n";
                return r;
            }
            if (has_arg(argv, "-of") || has_arg(argv, "-print_format")) {
                r.stdout_text = ffprobe_json;
            } else {
                r.stdout_text = ffprobe_flat;
            }
            return r;
        }
        // AtomicParsley / ffmpeg conversion: create the output file.
        // ffmpeg args carry a 'file:' prefix (_ffmpeg_filename_argument).
        r.returncode = 0;
        if (exe == "AtomicParsley") {
            r.stdout_text = "AtomicParsley output\n";
            // -o <temp> is the output.
            for (size_t i = 0; i + 1 < argv.size(); ++i) {
                if (argv[i] == "-o") write_file(argv[i + 1], "fake-output");
            }
            return r;
        }
        if (!argv.empty()) {
            std::string last = argv.back();
            if (last.rfind("file:", 0) == 0) last = last.substr(5);
            if (!last.empty() && last[0] != '-') write_file(last, "fake-output");
        }
        return r;
    }

    ProcessRunner as_runner() {
        return [this](const std::vector<std::string>& a, const ProcessOptions& o) {
            return (*this)(a, o);
        };
    }
};

Value info_with_thumb(const std::string& filepath, const std::string& ext,
                      const std::string& thumb) {
    Value info = Value::object({
        {"filepath", Value(filepath)},
        {"ext", Value(ext)},
    });
    Value thumb_dict = Value::object({});
    thumb_dict.set("filepath", Value(thumb));
    thumb_dict.set("ext", Value("jpg"));
    Value thumbs_arr = Value::array({});
    thumbs_arr.as_array().push_back(thumb_dict);
    info.set("thumbnails", thumbs_arr);
    return info;
}

}  // namespace

int main() {
    {
        // No thumbnails at all.
        PpYdl ydl;
        FakeRunner fake;
        EmbedThumbnailPP pp(&ydl, false, fake.as_runner());
        Value info = Value::object({{"filepath", Value("/tmp/v.mp4")}, {"ext", Value("mp4")}});
        auto [del, out] = pp.run_wrapped(info);
        CHECK(del.empty());
        CHECK(fake.calls.empty());
    }
    {
        // Thumbnail file missing on disk: warning, no run.
        std::string dir = tmpdir("missing");
        PpYdl ydl;
        FakeRunner fake;
        EmbedThumbnailPP pp(&ydl, false, fake.as_runner());
        auto [del, out] = pp.run_wrapped(info_with_thumb(dir + "/v.mp4", "mp4", dir + "/no.jpg"));
        CHECK(del.empty());
        CHECK(fake.calls.empty());
    }
    {
        // mp3: ffmpeg with -map 0:0 -map 1:0, id3 options.
        std::string dir = tmpdir("mp3");
        std::string file = dir + "/song.mp3", thumb = dir + "/cover.jpg";
        write_file(file, "audio");
        write_file(thumb, "jpgdata");
        PpYdl ydl;
        FakeRunner fake;
        EmbedThumbnailPP pp(&ydl, false, fake.as_runner());
        auto [del, out] = pp.run_wrapped(info_with_thumb(file, "mp3", thumb));
        bool map0 = false, map1 = false, id3 = false;
        for (const auto& c : fake.calls) {
            if (has_pair(c, "-map", "0:0")) map0 = true;
            if (has_pair(c, "-map", "1:0")) map1 = true;
            if (has_pair(c, "-id3v2_version", "3")) id3 = true;
        }
        CHECK(map0);
        CHECK(map1);
        CHECK(id3);
        CHECK(fs::exists(file));
        // Thumbnail deleted in place (not already_have_thumbnail);
        // run returns no files-to-delete (Python deletes it too).
        CHECK(del.empty());
        CHECK(!fs::exists(thumb));
    }
    {
        // mkv: -attach with mimetype + filename=cover.jpg.
        std::string dir = tmpdir("mkv");
        std::string file = dir + "/v.mkv", thumb = dir + "/cover.jpg";
        write_file(file, "video");
        write_file(thumb, "jpgdata");
        PpYdl ydl;
        FakeRunner fake;
        EmbedThumbnailPP pp(&ydl, false, fake.as_runner());
        auto [del, out] = pp.run_wrapped(info_with_thumb(file, "mkv", thumb));
        bool attach = false, mime = false;
        for (const auto& c : fake.calls) {
            if (has_arg(c, "-attach")) attach = true;
            if (has_pair(c, "-metadata:s:1", "mimetype=image/jpeg")) mime = true;
        }
        CHECK(attach);
        CHECK(mime);
        CHECK(fs::exists(file));
    }
    {
        // mp4 with injected AtomicParsley: mutagen skipped, AP runs.
        std::string dir = tmpdir("mp4_ap");
        std::string file = dir + "/v.mp4", thumb = dir + "/cover.jpg";
        write_file(file, "video");
        write_file(thumb, "jpgdata");
        PpYdl ydl;
        FakeRunner fake;
        EmbedThumbnailPP pp(&ydl, false, fake.as_runner(), std::string("AtomicParsley"));
        auto [del, out] = pp.run_wrapped(info_with_thumb(file, "mp4", thumb));
        bool ap = false;
        for (const auto& c : fake.calls) {
            if (!c.empty() && c[0] == "AtomicParsley" && has_pair(c, "--artwork", thumb)) ap = true;
        }
        CHECK(ap);
        CHECK(fs::exists(file));
    }
    {
        // mp4 without AtomicParsley on the system: falls back to ffmpeg
        // (method 3) with -disposition attached_pic.
        std::string dir = tmpdir("mp4_ffmpeg");
        std::string file = dir + "/v.mp4", thumb = dir + "/cover.jpg";
        write_file(file, "video");
        write_file(thumb, "jpgdata");
        PpYdl ydl;
        FakeRunner fake;
        EmbedThumbnailPP pp(&ydl, false, fake.as_runner());
        auto [del, out] = pp.run_wrapped(info_with_thumb(file, "mp4", thumb));
        bool disp = false, ffmpeg_run = false;
        for (const auto& c : fake.calls) {
            if (!c.empty() && c[0] == "ffmpeg" && has_arg(c, "-disposition:1")) disp = true;
            if (!c.empty() && c[0] == "ffmpeg" && has_arg(c, "attached_pic")) ffmpeg_run = true;
        }
        CHECK(disp);
        CHECK(ffmpeg_run);
        CHECK(fs::exists(file));
    }
    {
        // ogg/opus/flac: mutagen is the only mechanism -> error.
        std::string dir = tmpdir("ogg");
        std::string file = dir + "/a.ogg", thumb = dir + "/cover.jpg";
        write_file(file, "audio");
        write_file(thumb, "jpgdata");
        PpYdl ydl;
        FakeRunner fake;
        EmbedThumbnailPP pp(&ydl, false, fake.as_runner());
        CHECK_THROWS(pp.run_wrapped(info_with_thumb(file, "ogg", thumb)));
    }
    {
        // Unsupported container: error.
        std::string dir = tmpdir("avi");
        std::string file = dir + "/v.avi", thumb = dir + "/cover.jpg";
        write_file(file, "video");
        write_file(thumb, "jpgdata");
        PpYdl ydl;
        FakeRunner fake;
        EmbedThumbnailPP pp(&ydl, false, fake.as_runner());
        CHECK_THROWS(pp.run_wrapped(info_with_thumb(file, "avi", thumb)));
    }
    {
        // Thumbnail named .jpg that is really webp: fixup renames it
        // to .webp, then (mp3, non-jpg/png) it is converted to .png
        // and the .png is embedded.
        std::string dir = tmpdir("webp");
        std::string file = dir + "/song.mp3", thumb = dir + "/cover.jpg";
        write_file(file, "audio");
        write_file(thumb, std::string("RIFF\x00\x00\x00\x00WEBP", 12) + "data");
        PpYdl ydl;
        FakeRunner fake;
        EmbedThumbnailPP pp(&ydl, false, fake.as_runner());
        Value info = info_with_thumb(file, "mp3", thumb);
        auto [del, out] = pp.run_wrapped(info);
        bool used_png = false, saw_webp = false;
        for (const auto& c : fake.calls) {
            // ffmpeg args carry a 'file:' prefix.
            if (has_arg(c, "file:" + dir + "/cover.png")) used_png = true;
            if (has_arg(c, "file:" + dir + "/cover.webp")) saw_webp = true;
        }
        CHECK(saw_webp);
        CHECK(used_png);
        CHECK(!fs::exists(dir + "/cover.jpg"));
        CHECK(!fs::exists(dir + "/cover.webp"));
        CHECK(!fs::exists(dir + "/cover.png"));
    }
    {
        // webp thumbnail in a non-jpg/png format for a non-mkv file is
        // converted to png via ffmpeg first.
        std::string dir = tmpdir("webp_convert");
        std::string file = dir + "/song.mp3", thumb = dir + "/cover.webp";
        write_file(file, "audio");
        // Real webp magic so fixup_webp does NOT rename it to png.
        write_file(thumb, std::string("RIFF\x00\x00\x00\x00WEBP", 12) + "data");
        PpYdl ydl;
        FakeRunner fake;
        EmbedThumbnailPP pp(&ydl, false, fake.as_runner());
        Value info = info_with_thumb(file, "mp3", thumb);
        info.find("thumbnails")->as_array()[0].set("ext", Value("webp"));
        auto [del, out] = pp.run_wrapped(info);
        // convert_thumbnail ran (ffmpeg with -update 1) and the mp3
        // embed used the converted .png; both are deleted afterwards.
        bool converted = false;
        for (const auto& c : fake.calls) {
            if (has_arg(c, "-update")) converted = true;
        }
        CHECK(converted);
        CHECK(!fs::exists(dir + "/cover.png"));
        CHECK(!fs::exists(dir + "/cover.webp"));
    }

    return test_finish("embedthumbnail");
}
