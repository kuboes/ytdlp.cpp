// Tests for postprocessor/ffmpeg.py.
// Python oracle: test/test_postprocessors.py (FFmpeg PPs) + the module's
// own behaviour.  All ffmpeg/ffprobe execution goes through a fake
// ProcessRunner; no real ffmpeg binary is ever invoked.
#include "test_common.hpp"

#include <filesystem>
#include <fstream>

#include "pp_ffmpeg.hpp"

namespace fs = std::filesystem;
using namespace ytdlp;

namespace {

std::string tmpdir(const std::string& name) {
    fs::path d = fs::temp_directory_path() / ("ytdlp_ffmpeg_test_" + name);
    std::error_code ec;
    fs::remove_all(d, ec);
    fs::create_directories(d);
    return d.string();
}

void write_file(const std::string& path, const std::string& content) {
    std::ofstream out(path, std::ios::binary);
    out << content;
}

std::string read_file(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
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

// Fake runner: scripted ffprobe/ffmpeg version output, and for real
// conversion runs it creates the output file (last argv element when
// it is a path) so os.replace succeeds.
struct FakeRunner {
    std::vector<std::vector<std::string>> calls;
    std::string ffprobe_json =
        R"({"streams":[{"index":0,"codec_name":"aac","codec_type":"audio"}],"format":{"format_name":"mp4","duration":"10.0"}})";
    // ffprobe -show_streams without -of json: flat ini-like output.
    std::string ffprobe_flat =
        "[STREAM]\nindex=0\ncodec_name=aac\ncodec_type=audio\n[/STREAM]\n";
    std::string ffmpeg_version =
        "ffmpeg version 6.1.1\n"
        "  libavutil      58. 29.100 / 58. 29.100\n"
        "  libavcodec     60. 31.102 / 60. 31.102\n"
        "  libavformat    60. 16.100 / 60. 16.100\n";
    std::string ffmpeg_bsfs =
        "ffmpeg version 6.1.1\n"
        "  libavutil      58. 29.100 / 58. 29.100\n"
        "  libavcodec     60. 31.102 / 60. 31.102\n"
        "  libavformat    60. 16.100 / 60. 16.100\n"
        "Bitstream filters:\n aac_adtstoasc\n setts\n";
    std::string ffmpeg_i_stderr;  // for get_audio_codec ffmpeg -i fallback
    int ffmpeg_i_rc = 0;

    ProcessResult operator()(const std::vector<std::string>& argv, const ProcessOptions&) {
        calls.push_back(argv);
        ProcessResult r;
        if (argv.empty()) {
            r.returncode = -1;
            return r;
        }
        // Match on the basename so tests can point ffmpeg_location at
        // a temp dir (e.g. ".../oldbin/ffmpeg") for old versions.
        const std::string& exe = argv[0];
        size_t slash = exe.find_last_of('/');
        std::string base = slash == std::string::npos ? exe : exe.substr(slash + 1);
        bool is_old = exe.find("oldbin") != std::string::npos;
        if (base == "ffmpeg" || base == "ffmpeg-old") {
            if (is_old) {
                if (has_arg(argv, "-version")) {
                    r.stdout_text = "ffmpeg version 4.3\n  libavformat    58. 29.100 /  58. 29.100\n";
                    return r;
                }
                if (has_arg(argv, "-bsfs")) {
                    r.stdout_text =
                        "ffmpeg version 4.3\n  libavformat    58. 29.100 /  58. 29.100\n"
                        "Bitstream filters:\n aac_adtstoasc\n";
                    return r;
                }
            }
            if (has_arg(argv, "-version")) {
                r.stdout_text = ffmpeg_version;
                return r;
            }
            if (has_arg(argv, "-bsfs")) {
                r.stdout_text = ffmpeg_bsfs;
                return r;
            }
            if (has_arg(argv, "-i")) {
                // ffmpeg -i probe (get_audio_codec fallback): exactly
                // [ffmpeg, -i, path].  Longer argv are conversion runs
                // and fall through to output-file creation below.
                if (argv.size() == 3) {
                    r.returncode = ffmpeg_i_rc;
                    r.stderr_text = ffmpeg_i_stderr;
                    return r;
                }
            }
        }
        if (base == "ffprobe") {
            if (has_arg(argv, "-version") || has_arg(argv, "-bsfs")) {
                r.stdout_text = "ffprobe version 6.1.1\n";
                return r;
            }
            if (has_arg(argv, "-of") || has_arg(argv, "-print_format")) {
                r.stdout_text = ffprobe_json;
            } else {
                r.stdout_text = ffprobe_flat;
            }
            r.returncode = 0;
            return r;
        }
        // Conversion run: create the output file (last argv element).
        // ffmpeg args carry a 'file:' prefix (_ffmpeg_filename_argument).
        r.returncode = 0;
        if (!argv.empty()) {
            std::string last = argv.back();
            if (last.rfind("file:", 0) == 0) last = last.substr(5);
            if (!last.empty() && last[0] != '-') {
                write_file(last, "fake-output");
            }
        }
        return r;
    }

    ProcessRunner as_runner() {
        return [this](const std::vector<std::string>& a, const ProcessOptions& o) {
            return (*this)(a, o);
        };
    }
};

PpYdl make_ydl() {
    PpYdl ydl;
    return ydl;
}

Value info_with(const std::string& filepath, const std::string& ext) {
    return Value::object({
        {"filepath", Value(filepath)},
        {"ext", Value(ext)},
    });
}

}  // namespace

int main() {
    // ---- pure helpers ----
    {
        auto fmts = ext_to_out_formats();
        CHECK_EQ(fmts.at("aac"), "adts");
        CHECK_EQ(fmts.at("m4a"), "ipod");
        CHECK_EQ(fmts.at("mkv"), "matroska");
        CHECK_EQ(fmts.at("vtt"), "webvtt");
        auto ac = acodecs();
        CHECK_EQ(ac.at("mp3").encoder.value_or(""), "libmp3lame");
        CHECK_EQ(ac.at("mp3").ext, "mp3");
        CHECK_EQ(ac.at("aac").ext, "m4a");
        CHECK(media_common_video().size() > 0);
        CHECK(std::find(media_common_video().begin(), media_common_video().end(), "mp4") !=
              media_common_video().end());
        CHECK(std::find(media_thumbnails().begin(), media_thumbnails().end(), "jpg") !=
              media_thumbnails().end());
        CHECK(std::find(media_subtitles().begin(), media_subtitles().end(), "srt") !=
              media_subtitles().end());
    }
    {
        CHECK(mapping_matches("mp4", {"mp4"}));
        CHECK(!mapping_matches("mkv", {"mp4"}));
        CHECK(mapping_matches("mp4", {"mp4", "mkv"}));
        CHECK(mapping_matches("mp4>mkv", {"mkv"}));
        auto [t1, s1] = resolve_mapping("mp4", "mkv");
        CHECK(t1 && *t1 == "mkv" && !s1);
        auto [t2, s2] = resolve_mapping("mp4", "mp4");
        CHECK(t2 && *t2 == "mp4" && s2);
        auto [t3, s3] = resolve_mapping("mp4", "best");
        CHECK(t3 && *t3 == "best" && !s3);
        auto [t4, s4] = resolve_mapping("", "best");
        CHECK(t4 && *t4 == "best");
    }
    {
        CHECK_EQ(imghdr_what_bytes({0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A}).value_or(""),
                 "png");
        CHECK_EQ(imghdr_what_bytes({0xFF, 0xD8, 0xFF}).value_or(""), "jpeg");
        CHECK_EQ(imghdr_what_bytes({'G', 'I', 'F', '8'}).value_or(""), "gif");
        std::vector<uint8_t> webp = {'R', 'I', 'F', 'F', 0, 0, 0, 0, 'W', 'E', 'B', 'P'};
        CHECK_EQ(imghdr_what_bytes(webp).value_or(""), "webp");
        CHECK(!imghdr_what_bytes({1, 2, 3}));
    }
    {
        using FF = FFmpegPostProcessor;
        CHECK(!FF::duration_mismatch(10, 12, 2).value_or(false));
        CHECK(FF::duration_mismatch(10, 13, 2).value_or(false));
        CHECK(!FF::duration_mismatch(10, 10, 0.5).value_or(false));
        // Python: `if not d1 or not d2: return None` -- 0 counts as missing.
        CHECK(!FF::duration_mismatch(0, 5, 2).has_value());
        CHECK(!FF::duration_mismatch(5, 5, 2).value_or(false));
        CHECK(!FF::duration_mismatch(std::nullopt, 5, 2).has_value());
    }
    {
        // Python stream_copy_opts: -map 0 -dn -ignore_unknown, then
        // -c copy if copy, then -c:s mov_text for mp4/mov/m4a.
        auto o1 = FFmpegPostProcessor::stream_copy_opts(true);
        CHECK_EQ(o1.size(), 6u);
        CHECK_EQ(o1[0], "-map");
        CHECK_EQ(o1[1], "0");
        CHECK_EQ(o1[4], "-c");
        CHECK_EQ(o1[5], "copy");
        auto o2 = FFmpegPostProcessor::stream_copy_opts(false);
        CHECK_EQ(o2.size(), 4u);
        auto o3 = FFmpegPostProcessor::stream_copy_opts(true, "mp4");
        CHECK(has_pair(o3, "-c:s", "mov_text"));
        auto o4 = FFmpegPostProcessor::stream_copy_opts(true, "mkv");
        CHECK(!has_arg(o4, "-c:s"));
    }

    // ---- version / features (fake runner) ----
    {
        PpYdl ydl = make_ydl();
        FakeRunner fake;
        FFmpegPostProcessor pp(&ydl, fake.as_runner());
        CHECK(pp.available());
        CHECK_EQ(pp.version().value_or(""), "6.1.1");
        CHECK_EQ(pp.probe_version().value_or(""), "6.1.1");
        CHECK(pp.features().setts);
        CHECK(!pp.features().needs_adtstoasc);
        pp.check_version();  // must not throw
    }
    {
        // Old ffmpeg via a real temp location dir (".../oldbin/ffmpeg").
        std::string dir = tmpdir("oldffmpeg");
        std::string bindir = dir + "/oldbin";
        fs::create_directories(bindir);
        write_file(bindir + "/ffmpeg", "");
        write_file(bindir + "/ffprobe", "");
        PpYdl ydl = make_ydl();
        FakeRunner fake;
        FFmpegPostProcessor pp(&ydl, fake.as_runner(), bindir + "/ffmpeg");
        CHECK(pp.available());
        CHECK_EQ(pp.version().value_or(""), "4.3");
        CHECK(!pp.features().setts);
    }
    {
        // Missing ffmpeg: location does not exist -> available() false.
        PpYdl ydl = make_ydl();
        FakeRunner fake;
        FFmpegPostProcessor pp(&ydl, fake.as_runner(),
                               std::string("/tmp/ytdlp_ffmpeg_test_missing_xyz/ffmpeg"));
        CHECK(!pp.available());
        CHECK_THROWS(pp.check_version());
    }
    {
        // get_audio_codec via ffprobe JSON.
        PpYdl ydl = make_ydl();
        FakeRunner fake;
        FFmpegPostProcessor pp(&ydl, fake.as_runner());
        CHECK_EQ(pp.get_audio_codec("/tmp/x.mp4").value_or(""), "aac");
    }
    {
        // get_stream_number: stream 0 has tags.mimetype application/json.
        PpYdl ydl = make_ydl();
        FakeRunner fake;
        fake.ffprobe_json =
            R"({"streams":[{"index":0,"tags":{"mimetype":"application/json"}},{"index":1,"codec_type":"video"}],"format":{}})";
        FFmpegPostProcessor pp(&ydl, fake.as_runner());
        auto [old_stream, new_stream] =
            pp.get_stream_number("/tmp/x.mkv", {"tags", "mimetype"}, Value("application/json"));
        CHECK(old_stream && *old_stream == 0);
        CHECK_EQ(new_stream, 2);
    }
    {
        // force_keyframes: timestamps deduped, 0 dropped, -force_key_frames.
        std::string dir = tmpdir("keyframes");
        std::string file = dir + "/v.mp4";
        write_file(file, "data");
        PpYdl ydl = make_ydl();
        FakeRunner fake;
        FFmpegPostProcessor pp(&ydl, fake.as_runner());
        // Python: force_keyframes returns the keyframes temp file,
        // timestamps formatted %.6f.
        std::string out = pp.force_keyframes(file, {0, 5, 5, 10});
        CHECK_EQ(out, dir + "/v.keyframes.temp.mp4");
        bool found = false;
        for (const auto& c : fake.calls) {
            if (has_pair(c, "-force_key_frames", "5.000000,10.000000")) found = true;
        }
        CHECK(found);
        CHECK_EQ(read_file(out), "fake-output");
    }
    {
        // concat_files: spec file lists files, ffmpeg gets -f concat.
        std::string dir = tmpdir("concat");
        std::string a = dir + "/a.mp4", b = dir + "/b.mp4";
        write_file(a, "a");
        write_file(b, "b");
        PpYdl ydl = make_ydl();
        FakeRunner fake;
        FFmpegPostProcessor pp(&ydl, fake.as_runner());
        std::string out = dir + "/out.mp4";
        pp.concat_files({a, b}, out);
        CHECK(fs::exists(out));
        bool concat_flag = false;
        for (const auto& c : fake.calls) {
            if (has_pair(c, "-f", "concat")) concat_flag = true;
        }
        CHECK(concat_flag);
    }

    // ---- ExtractAudio ----
    {
        // Already in target format: filecodec == target -> copy branch,
        // new_path == path -> "already in target format", no ffmpeg run
        // (ffprobe + version probe still happen, as in Python).
        std::string dir = tmpdir("extract_skip");
        std::string file = dir + "/song.mp3";
        write_file(file, "data");
        PpYdl ydl = make_ydl();
        FakeRunner fake;
        fake.ffprobe_flat = "[STREAM]\nindex=0\ncodec_name=mp3\ncodec_type=audio\n[/STREAM]\n";
        FFmpegExtractAudioPP pp(&ydl, "mp3", std::nullopt, false, fake.as_runner());
        auto [del, info] = pp.run_wrapped(info_with(file, "mp3"));
        CHECK(del.empty());
        CHECK_EQ(info.get_string("ext"), "mp3");
        bool converted = false;
        for (const auto& c : fake.calls) {
            if (has_arg(c, "-acodec")) converted = true;
        }
        CHECK(!converted);
    }
    {
        // mp3 -> aac with an aac filecodec: Python takes the lossless
        // copy branch (target == filecodec) into an m4a container.
        std::string dir = tmpdir("extract_aac");
        std::string file = dir + "/song.mp3";
        write_file(file, "data");
        PpYdl ydl = make_ydl();
        FakeRunner fake;
        FFmpegExtractAudioPP pp(&ydl, "aac", std::nullopt, false, fake.as_runner());
        auto [del, info] = pp.run_wrapped(info_with(file, "mp3"));
        CHECK_EQ(info.get_string("ext"), "m4a");
        CHECK(info.get_string("filepath").size() > 4 &&
              info.get_string("filepath").substr(info.get_string("filepath").size() - 4) == ".m4a");
        CHECK(!del.empty());
        bool acodec_copy = false;
        for (const auto& c : fake.calls) {
            if (has_pair(c, "-acodec", "copy")) acodec_copy = true;
        }
        CHECK(acodec_copy);
        CHECK(fs::exists(info.get_string("filepath")));
    }
    {
        // quality_args: libmp3lame q=5 -> -q:a 5; q>10 -> -b:a.
        PpYdl ydl = make_ydl();
        FakeRunner fake;
        FFmpegExtractAudioPP pp(&ydl, "mp3", 5.0, false, fake.as_runner());
        auto args = pp.quality_args("libmp3lame");
        CHECK_EQ(args.size(), 2u);
        CHECK_EQ(args[0], "-q:a");
        CHECK_EQ(args[1], "5");
        FFmpegExtractAudioPP pp2(&ydl, "mp3", 192.0, false, fake.as_runner());
        auto args2 = pp2.quality_args("libmp3lame");
        CHECK_EQ(args2[0], "-b:a");
        CHECK_EQ(args2[1], "192k");
    }

    // ---- VideoConvertor / Remuxer ----
    {
        std::string dir = tmpdir("convert");
        std::string file = dir + "/v.mp4";
        write_file(file, "data");
        PpYdl ydl = make_ydl();
        FakeRunner fake;
        FFmpegVideoConvertorPP pp(&ydl, "mkv", fake.as_runner());
        auto [del, info] = pp.run_wrapped(info_with(file, "mp4"));
        CHECK_EQ(info.get_string("ext"), "mkv");
        CHECK(!del.empty());
        CHECK(fs::exists(info.get_string("filepath")));
    }
    {
        // avi conversion adds libxvid options.
        std::string dir = tmpdir("convert_avi");
        std::string file = dir + "/v.mp4";
        write_file(file, "data");
        PpYdl ydl = make_ydl();
        FakeRunner fake;
        FFmpegVideoConvertorPP pp(&ydl, "avi", fake.as_runner());
        auto [del, info] = pp.run_wrapped(info_with(file, "mp4"));
        bool xvid = false;
        for (const auto& c : fake.calls) {
            if (has_pair(c, "-c:v", "libxvid")) xvid = true;
        }
        CHECK(xvid);
        CHECK_EQ(info.get_string("ext"), "avi");
    }

    // ---- EmbedSubtitle ----
    {
        // No subtitles: nothing happens.
        PpYdl ydl = make_ydl();
        FakeRunner fake;
        FFmpegEmbedSubtitlePP pp(&ydl, false, fake.as_runner());
        auto [del, info] = pp.run_wrapped(info_with("/tmp/v.mp4", "mp4"));
        CHECK(del.empty());
        CHECK(fake.calls.empty());
    }
    {
        std::string dir = tmpdir("embedsub");
        std::string file = dir + "/v.mp4";
        std::string sub = dir + "/en.srt";
        write_file(file, "data");
        write_file(sub, "1\n00:00:00,000 --> 00:00:01,000\nHi\n");
        PpYdl ydl = make_ydl();
        FakeRunner fake;
        FFmpegEmbedSubtitlePP pp(&ydl, false, fake.as_runner());
        Value info = info_with(file, "mp4");
        Value sub_info = Value::object({});
        sub_info.set("filepath", Value(sub));
        sub_info.set("ext", Value("srt"));
        sub_info.set("name", Value("English"));
        Value subs = Value::object({});
        subs.set("en", sub_info);
        info.set("requested_subtitles", subs);
        auto [del, out_info] = pp.run_wrapped(info);
        CHECK_EQ(del.size(), 1u);
        CHECK_EQ(del[0], sub);
        bool mapped = false;
        for (const auto& c : fake.calls) {
            if (has_pair(c, "-metadata:s:s:0", "language=eng")) mapped = true;
        }
        CHECK(mapped);
    }

    // ---- Metadata ----
    {
        // metadata_opts: title/date/artist from info.
        PpYdl ydl = make_ydl();
        FakeRunner fake;
        FFmpegMetadataPP pp(&ydl, true, false, Value(false), fake.as_runner());
        Value info = Value::object({
            {"title", Value("My Title")},
            {"upload_date", Value("20261207")},
            {"uploader", Value("Someone")},
        });
        auto opts = pp.metadata_opts(info);
        CHECK(has_pair(opts, "-metadata", "title=My Title"));
        CHECK(has_pair(opts, "-metadata", "date=20261207"));
        CHECK(has_pair(opts, "-metadata", "artist=Someone"));
    }
    {
        // chapter_opts writes FFMETADATA1 with chapters.
        std::string dir = tmpdir("chapters");
        std::string meta = dir + "/meta.txt";
        PpYdl ydl = make_ydl();
        FakeRunner fake;
        FFmpegMetadataPP pp(&ydl, true, true, Value(false), fake.as_runner());
        std::vector<Value> chapters = {
            Value::object({{"start_time", Value(0.0)}, {"end_time", Value(10.0)}, {"title", Value("Intro")}}),
            Value::object({{"start_time", Value(10.0)}, {"end_time", Value(20.0)}, {"title", Value("Main")}}),
        };
        auto opts = pp.chapter_opts(chapters, meta);
        CHECK_EQ(opts.size(), 2u);
        CHECK_EQ(opts[0], "-map_metadata");
        std::string content = read_file(meta);
        CHECK(content.find(";FFMETADATA1") == 0);
        CHECK(content.find("[CHAPTER]") != std::string::npos);
        CHECK(content.find("START=0") != std::string::npos);
        CHECK(content.find("END=10000") != std::string::npos);
        CHECK(content.find("title=Intro") != std::string::npos);
    }
    {
        // Full MetadataPP run with chapters: ffmpeg called, temp replaced.
        std::string dir = tmpdir("metadata_run");
        std::string file = dir + "/v.mp4";
        write_file(file, "data");
        PpYdl ydl = make_ydl();
        FakeRunner fake;
        FFmpegMetadataPP pp(&ydl, true, true, Value(false), fake.as_runner());
        Value info = info_with(file, "mp4");
        info.set("title", Value("T"));
        info.set("chapters",
                 parse_json(R"([{"start_time":0,"end_time":5,"title":"C1"}])"));
        auto [del, out] = pp.run_wrapped(info);
        CHECK(fs::exists(file));
        CHECK_EQ(read_file(file), "fake-output");
        bool has_meta = false;
        for (const auto& c : fake.calls) {
            if (has_pair(c, "-metadata", "title=T")) has_meta = true;
        }
        CHECK(has_meta);
    }

    // ---- Merger ----
    {
        std::string dir = tmpdir("merger");
        std::string v = dir + "/v.mp4", a = dir + "/a.m4a";
        write_file(v, "v");
        write_file(a, "a");
        PpYdl ydl = make_ydl();
        FakeRunner fake;
        FFmpegMergerPP pp(&ydl, fake.as_runner());
        Value info = info_with(dir + "/out.mkv", "mkv");
        info.set("requested_formats",
                 Value::array({
                     Value::object({{"filepath", Value(v)}, {"vcodec", Value("h264")}, {"acodec", Value("none")}}),
                     Value::object({{"filepath", Value(a)}, {"vcodec", Value("none")}, {"acodec", Value("aac")}}),
                 }));
        info.set("__files_to_merge", Value::array({Value(v), Value(a)}));
        auto [del, out] = pp.run_wrapped(info);
        CHECK_EQ(del.size(), 2u);
        bool map_v = false, map_a = false;
        for (const auto& c : fake.calls) {
            if (has_pair(c, "-map", "0:v:0")) map_v = true;
            if (has_pair(c, "-map", "1:a:0")) map_a = true;
        }
        CHECK(map_v);
        CHECK(map_a);
    }

    // ---- Fixups ----
    {
        // Stretched ratio.
        std::string dir = tmpdir("stretched");
        std::string file = dir + "/v.mp4";
        write_file(file, "data");
        PpYdl ydl = make_ydl();
        FakeRunner fake;
        FFmpegFixupStretchedPP pp(&ydl, fake.as_runner());
        Value info = info_with(file, "mp4");
        info.set("stretched_ratio", Value(1.5));
        auto [del, out] = pp.run_wrapped(info);
        bool aspect = false;
        for (const auto& c : fake.calls) {
            if (has_pair(c, "-aspect", "1.5")) aspect = true;
        }
        CHECK(aspect);
    }
    {
        // M4a dash container.
        std::string dir = tmpdir("m4a");
        std::string file = dir + "/a.m4a";
        write_file(file, "data");
        PpYdl ydl = make_ydl();
        FakeRunner fake;
        FFmpegFixupM4aPP pp(&ydl, fake.as_runner());
        Value info = info_with(file, "m4a");
        info.set("container", Value("m4a_dash"));
        auto [del, out] = pp.run_wrapped(info);
        bool fmp4 = false;
        for (const auto& c : fake.calls) {
            if (has_pair(c, "-f", "mp4")) fmp4 = true;
        }
        CHECK(fmp4);
    }
    {
        // M3u8 fixup: mpegts-in-mp4 needs fixup; mp4 does not.
        PpYdl ydl = make_ydl();
        FakeRunner fake;
        fake.ffprobe_json =
            R"({"streams":[],"format":{"format_name":"mpegts"}})";
        FFmpegFixupM3u8PP pp(&ydl, fake.as_runner());
        Value info = info_with("/tmp/v.mp4", "mp4");
        info.set("protocol", Value("m3u8_native"));
        CHECK(pp.needs_fixup(info));
        fake.ffprobe_json = R"({"streams":[],"format":{"format_name":"mp4"}})";
        CHECK(!pp.needs_fixup(info));
    }
    {
        // Timestamp fixup: setts available -> bsf setts.
        std::string dir = tmpdir("timestamp");
        std::string file = dir + "/v.mp4";
        write_file(file, "data");
        PpYdl ydl = make_ydl();
        FakeRunner fake;
        FFmpegFixupTimestampPP pp(&ydl, 0.001, fake.as_runner());
        auto [del, out] = pp.run_wrapped(info_with(file, "mp4"));
        bool bsf = false;
        for (const auto& c : fake.calls) {
            if (has_arg(c, "setts=ts=TS-STARTPTS")) bsf = true;
        }
        CHECK(bsf);
    }
    {
        // Timestamp fixup with old ffmpeg (no setts): re-encode path.
        std::string dir = tmpdir("timestamp_old");
        std::string file = dir + "/v.mp4";
        write_file(file, "data");
        std::string bindir = dir + "/oldbin";
        fs::create_directories(bindir);
        write_file(bindir + "/ffmpeg", "");
        write_file(bindir + "/ffprobe", "");
        PpYdl ydl = make_ydl();
        FakeRunner fake;
        FFmpegFixupTimestampPP pp(&ydl, 0.001, fake.as_runner(), bindir + "/ffmpeg");
        auto [del, out] = pp.run_wrapped(info_with(file, "mp4"));
        bool vf = false;
        for (const auto& c : fake.calls) {
            if (has_pair(c, "-vf", "setpts=PTS-STARTPTS")) vf = true;
        }
        CHECK(vf);
    }
    {
        // CopyStream.
        std::string dir = tmpdir("copystream");
        std::string file = dir + "/v.mp4";
        write_file(file, "data");
        PpYdl ydl = make_ydl();
        FakeRunner fake;
        FFmpegCopyStreamPP pp(&ydl, fake.as_runner());
        auto [del, out] = pp.run_wrapped(info_with(file, "mp4"));
        bool copy = false;
        for (const auto& c : fake.calls) {
            if (has_pair(c, "-c", "copy")) copy = true;
        }
        CHECK(copy);
    }

    // ---- SubtitlesConvertor ----
    {
        std::string dir = tmpdir("subconvert");
        std::string sub = dir + "/en.srt";
        write_file(sub, "1\n00:00:00,000 --> 00:00:01,000\nHi\n");
        PpYdl ydl = make_ydl();
        FakeRunner fake;
        FFmpegSubtitlesConvertorPP pp(&ydl, "vtt", fake.as_runner());
        Value info = Value::object({});
        Value sub_info = Value::object({});
        sub_info.set("filepath", Value(sub));
        sub_info.set("ext", Value("srt"));
        sub_info.set("data", Value(""));
        Value subs = Value::object({});
        subs.set("en", sub_info);
        info.set("requested_subtitles", subs);        auto [del, out] = pp.run_wrapped(info);
        const Value* subs_out = out.find("requested_subtitles");
        CHECK(subs_out && subs_out->is_object());
        const Value* en = subs_out ? subs_out->find("en") : nullptr;
        CHECK(en && en->get_string("ext") == "vtt");
        CHECK(fs::exists(dir + "/en.vtt"));
        bool fmt = false;
        for (const auto& c : fake.calls) {
            if (has_pair(c, "-f", "webvtt")) fmt = true;
        }
        CHECK(fmt);
    }

    // ---- SplitChapters ----
    {
        std::string dir = tmpdir("split");
        std::string file = dir + "/v.mp4";
        write_file(file, "data");
        PpYdl ydl = make_ydl();
        ydl.prepare_filename = [dir](const Value&, const std::string&) {
            static int n = 0;
            return dir + "/chapter" + std::to_string(++n) + ".mp4";
        };
        FakeRunner fake;
        FFmpegSplitChaptersPP pp(&ydl, false, fake.as_runner());
        Value info = info_with(file, "mp4");
        info.set("chapters",
                 Value::array({
                     Value::object({{"start_time", Value(0.0)}, {"end_time", Value(5.0)}, {"title", Value("A")}}),
                     Value::object({{"start_time", Value(5.0)}, {"end_time", Value(10.0)}, {"title", Value("B")}}),
                 }));
        auto [del, out] = pp.run_wrapped(info);
        int runs = 0;
        for (const auto& c : fake.calls) {
            if (has_arg(c, "-ss")) ++runs;
        }
        CHECK_EQ(runs, 2);
    }

    // ---- ThumbnailsConvertor ----
    {
        // fixup_webp: a file named .jpg that is really webp gets .webp.
        std::string dir = tmpdir("webp_fix");
        std::string thumb = dir + "/t.jpg";
        write_file(thumb, std::string("RIFF\x00\x00\x00\x00WEBP", 12) + "rest");
        PpYdl ydl = make_ydl();
        FakeRunner fake;
        FFmpegThumbnailsConvertorPP pp(&ydl, "jpg", fake.as_runner());
        Value info = Value::object({});
        Value thumb_dict = Value::object({});
        thumb_dict.set("filepath", Value(thumb));
        thumb_dict.set("ext", Value("jpg"));
        Value thumbs_arr = Value::array({});
        thumbs_arr.as_array().push_back(thumb_dict);
        info.set("thumbnails", thumbs_arr);
        pp.fixup_webp(info, -1);
        const Value* thumbs = info.find("thumbnails");
        CHECK(thumbs && thumbs->as_array()[0].get_string("filepath") == dir + "/t.webp");
        CHECK(fs::exists(dir + "/t.webp"));
        CHECK(!fs::exists(dir + "/t.jpg"));
    }
    {
        // convert_thumbnail: runs ffmpeg with -update 1, jpg adds bsf.
        std::string dir = tmpdir("thumb_convert");
        std::string thumb = dir + "/t.png";
        write_file(thumb, "pngdata");
        PpYdl ydl = make_ydl();
        FakeRunner fake;
        FFmpegThumbnailsConvertorPP pp(&ydl, "jpg", fake.as_runner());
        std::string out = pp.convert_thumbnail(thumb, "jpg");
        CHECK_EQ(out, dir + "/t.jpg");
        bool bsf = false;
        for (const auto& c : fake.calls) {
            if (has_pair(c, "-bsf:v", "mjpeg2jpeg")) bsf = true;
        }
        CHECK(bsf);
    }

    // ---- Concat ----
    {
        // Single entry: moves the file, no ffmpeg run.
        std::string dir = tmpdir("concat_single");
        std::string file = dir + "/part1.mp4";
        write_file(file, "data");
        PpYdl ydl = make_ydl();
        ydl.prepare_filename = [dir](const Value& info, const std::string&) {
            return dir + "/full." + info.get_string("ext");
        };
        FakeRunner fake;
        FFmpegConcatPP pp(&ydl, false, fake.as_runner());
        Value info = Value::object({});
        info.set("entries",
                 Value::array({Value::object({
                     {"requested_downloads",
                      Value::array({Value::object({{"filepath", Value(file)},
                                                   {"ext", Value("mp4")}})})},
                 })}));
        auto [del, out] = pp.run_wrapped(info);
        CHECK(fs::exists(dir + "/full.mp4"));
        CHECK(fake.calls.empty());
    }
    {
        // Two entries, same codec: concat runs.
        std::string dir = tmpdir("concat_multi");
        std::string f1 = dir + "/p1.mp4", f2 = dir + "/p2.mp4";
        write_file(f1, "1");
        write_file(f2, "2");
        PpYdl ydl = make_ydl();
        ydl.prepare_filename = [dir](const Value& info, const std::string&) {
            return dir + "/full." + info.get_string("ext");
        };
        FakeRunner fake;
        fake.ffprobe_json =
            R"({"streams":[{"codec_name":"h264"},{"codec_name":"aac"}],"format":{}})";
        FFmpegConcatPP pp(&ydl, false, fake.as_runner());
        Value info = Value::object({});
        info.set("entries",
                 Value::array({
                     Value::object({{"requested_downloads",
                                     Value::array({Value::object({{"filepath", Value(f1)},
                                                                 {"ext", Value("mp4")}})})}}),
                     Value::object({{"requested_downloads",
                                     Value::array({Value::object({{"filepath", Value(f2)},
                                                                 {"ext", Value("mp4")}})})}}),
                 }));
        auto [del, out] = pp.run_wrapped(info);
        CHECK_EQ(del.size(), 2u);
        bool concat_flag = false;
        for (const auto& c : fake.calls) {
            if (has_pair(c, "-f", "concat")) concat_flag = true;
        }
        CHECK(concat_flag);
    }

    return test_finish("pp_ffmpeg");
}
