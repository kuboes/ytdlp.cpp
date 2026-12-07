// Tests for utils/_utils.py FormatSorter + YoutubeDL.sort_formats.
// Oracle: /tmp/oracle_sort.py and /tmp/oracle_sort2.py (real Python
// FormatSorter on the same format lists).
//
// ORDER MATTERS: FormatSorter's settings table is shared across
// instances, exactly like Python's class attribute, and a non-numeric
// limit flips a field's convert to 'string' for all later sorts in the
// process. The scenarios below run in the same order as the oracle
// scripts so the leaked state matches: the fresh 'res:720' / 'res~720'
// cases come first, the 'res:~720' leak and its consequences after.
// Do not reorder the calls in main() without re-running the oracle.
#include <string>
#include <vector>

#include "format_sorter.hpp"
#include "test_common.hpp"
#include "utils_errors.hpp"
#include "youtubedl.hpp"

using namespace ytdlp;

namespace {

Value obj(std::initializer_list<std::pair<std::string, Value>> items) {
    return Value::object(items);
}
Value arr(std::initializer_list<Value> items) { return Value::array(items); }
Value params_with(std::initializer_list<std::pair<std::string, Value>> kv) {
    return Value::object(kv);
}

std::vector<std::string> sorted_ids(Value formats, const Value& params,
                                    const std::vector<std::string>& fields = {},
                                    FormatSorterHooks hooks = {}) {
    FormatSorter sorter(params, fields, hooks);
    sorter.sort_formats(formats);
    std::vector<std::string> ids;
    for (const auto& f : formats.as_array()) ids.push_back(f.get_string("format_id"));
    return ids;
}

Value audio_formats() {
    return arr({
        obj({{"format_id", Value("mp3-64")}, {"ext", Value("mp3")}, {"abr", Value(64)},
             {"url", Value("http://_")}, {"vcodec", Value("none")}}),
        obj({{"format_id", Value("ogg-64")}, {"ext", Value("ogg")}, {"abr", Value(64)},
             {"url", Value("http://_")}, {"vcodec", Value("none")}}),
        obj({{"format_id", Value("aac-64")}, {"ext", Value("aac")}, {"abr", Value(64)},
             {"url", Value("http://_")}, {"vcodec", Value("none")}}),
        obj({{"format_id", Value("mp3-32")}, {"ext", Value("mp3")}, {"abr", Value(32)},
             {"url", Value("http://_")}, {"vcodec", Value("none")}}),
        obj({{"format_id", Value("aac-32")}, {"ext", Value("aac")}, {"abr", Value(32)},
             {"url", Value("http://_")}, {"vcodec", Value("none")}}),
    });
}

Value res_formats() {
    return arr({
        obj({{"format_id", Value("f360")}, {"ext", Value("mp4")}, {"height", Value(360)},
             {"width", Value(640)}, {"url", Value("http://x")}}),
        obj({{"format_id", Value("f1080")}, {"ext", Value("mp4")}, {"height", Value(1080)},
             {"width", Value(1920)}, {"url", Value("http://x")}}),
        obj({{"format_id", Value("f720")}, {"ext", Value("mp4")}, {"height", Value(720)},
             {"width", Value(1280)}, {"url", Value("http://x")}}),
        obj({{"format_id", Value("f480")}, {"ext", Value("mp4")}, {"height", Value(480)},
             {"width", Value(854)}, {"url", Value("http://x")}}),
    });
}

Value vcodec_formats() {
    return arr({
        obj({{"format_id", Value("av1-format")}, {"ext", Value("mp4")}, {"vcodec", Value("av1")},
             {"acodec", Value("none")}, {"url", Value("http://x")}}),
        obj({{"format_id", Value("vp9-hdr-format")}, {"ext", Value("mp4")},
             {"vcodec", Value("vp09.02.50.10.01.09.18.09.00")}, {"acodec", Value("none")},
             {"url", Value("http://x")}}),
        obj({{"format_id", Value("vp9-sdr-format")}, {"ext", Value("mp4")},
             {"vcodec", Value("vp09.00.50.08")}, {"acodec", Value("none")},
             {"url", Value("http://x")}}),
        obj({{"format_id", Value("h265-format")}, {"ext", Value("mp4")}, {"vcodec", Value("h265")},
             {"acodec", Value("none")}, {"url", Value("http://x")}}),
    });
}

void test_res_fresh() {
    // Fresh process: numeric limits. Must run before any 'res:~720'.
    CHECK_EQ(sorted_ids(res_formats(), params_with({{"format_sort", arr({Value("res:720")})}})),
             (std::vector<std::string>{"f1080", "f360", "f480", "f720"}));
    CHECK_EQ(sorted_ids(res_formats(), params_with({{"format_sort", arr({Value("res~720")})}})),
             (std::vector<std::string>{"f1080", "f360", "f480", "f720"}));
    CHECK_EQ(sorted_ids(res_formats(), params_with({})),
             (std::vector<std::string>{"f360", "f480", "f720", "f1080"}));
}

void test_audio() {
    Value p = params_with({{"format_sort", arr({Value("abr"), Value("ext")})}});
    CHECK_EQ(sorted_ids(audio_formats(), p),
             (std::vector<std::string>{"mp3-32", "aac-32", "ogg-64", "mp3-64", "aac-64"}));
    Value pf = params_with({{"prefer_free_formats", Value(true)},
                            {"format_sort", arr({Value("abr"), Value("ext")})}});
    CHECK_EQ(sorted_ids(audio_formats(), pf),
             (std::vector<std::string>{"aac-32", "mp3-32", "aac-64", "mp3-64", "ogg-64"}));
    CHECK_EQ(sorted_ids(audio_formats(), params_with({})),
             (std::vector<std::string>{"mp3-32", "aac-32", "ogg-64", "mp3-64", "aac-64"}));
}

void test_video() {
    Value formats = arr({
        obj({{"format_id", Value("dash-video-low")}, {"ext", Value("mp4")},
             {"preference", Value(1)}, {"acodec", Value("none")}, {"url", Value("http://x")}}),
        obj({{"format_id", Value("dash-video-high")}, {"ext", Value("mp4")},
             {"preference", Value(2)}, {"acodec", Value("none")}, {"url", Value("http://x")}}),
        obj({{"format_id", Value("vid")}, {"ext", Value("mp4")}, {"preference", Value(3)},
             {"url", Value("http://x")}}),
    });
    CHECK_EQ(sorted_ids(formats, params_with({})),
             (std::vector<std::string>{"dash-video-low", "dash-video-high", "vid"}));
    CHECK_EQ(sorted_ids(formats, params_with({}), {"id"}),
             (std::vector<std::string>{"dash-video-low", "dash-video-high", "vid"}));
}

void test_vcodec() {
    CHECK_EQ(sorted_ids(vcodec_formats(),
                        params_with({{"format_sort", arr({Value("vcodec:vp9.2")})}})),
             (std::vector<std::string>{"av1-format", "h265-format", "vp9-sdr-format",
                                       "vp9-hdr-format"}));
    CHECK_EQ(sorted_ids(vcodec_formats(),
                        params_with({{"format_sort", arr({Value("vcodec:vp9")})}})),
             (std::vector<std::string>{"av1-format", "vp9-hdr-format", "h265-format",
                                       "vp9-sdr-format"}));
    CHECK_EQ(sorted_ids(vcodec_formats(),
                        params_with({{"format_sort", arr({Value("+vcodec:vp9.2")})}})),
             (std::vector<std::string>{"h265-format", "vp9-sdr-format", "av1-format",
                                       "vp9-hdr-format"}));
    CHECK_EQ(sorted_ids(vcodec_formats(),
                        params_with({{"format_sort", arr({Value("+vcodec:vp9")})}})),
             (std::vector<std::string>{"h265-format", "av1-format", "vp9-hdr-format",
                                       "vp9-sdr-format"}));
    CHECK_EQ(sorted_ids(vcodec_formats(), params_with({})),
             (std::vector<std::string>{"h265-format", "vp9-sdr-format", "vp9-hdr-format",
                                       "av1-format"}));
    // Missing / 'none' vcodec: None sorts as order value 2, 'none' as 1.
    Value vc = arr({
        obj({{"format_id", Value("novideo")}, {"ext", Value("mp4")}, {"url", Value("http://x")}}),
        obj({{"format_id", Value("avc")}, {"ext", Value("mp4")}, {"vcodec", Value("avc1")},
             {"acodec", Value("none")}, {"url", Value("http://x")}}),
        obj({{"format_id", Value("none")}, {"ext", Value("mp4")}, {"vcodec", Value("none")},
             {"acodec", Value("aac")}, {"url", Value("http://x")}}),
    });
    CHECK_EQ(sorted_ids(vc, params_with({})),
             (std::vector<std::string>{"none", "novideo", "avc"}));
    CHECK_EQ(sorted_ids(vc, params_with({{"format_sort", arr({Value("vcodec")})}})),
             (std::vector<std::string>{"none", "novideo", "avc"}));
}

void test_res_leak() {
    // 'res:~720' is NOT the closest syntax (that is 'res~720'): the
    // limit is the string '~720', which flips res' convert to 'string'
    // in the shared table. A later 'res:720' then gets a string limit
    // too, and '+res' stops reversing. This is the Python behaviour.
    CHECK_EQ(sorted_ids(res_formats(), params_with({{"format_sort", arr({Value("res:~720")})}})),
             (std::vector<std::string>{"f360", "f480", "f720", "f1080"}));
    CHECK_EQ(sorted_ids(res_formats(), params_with({{"format_sort", arr({Value("res:720")})}})),
             (std::vector<std::string>{"f360", "f480", "f720", "f1080"}));
    CHECK_EQ(sorted_ids(res_formats(), params_with({{"format_sort", arr({Value("+res")})}})),
             (std::vector<std::string>{"f360", "f480", "f720", "f1080"}));
    CHECK_EQ(sorted_ids(res_formats(), params_with({{"format_sort", arr({Value("height:480")})}})),
             (std::vector<std::string>{"f1080", "f720", "f360", "f480"}));
}

void test_hdr_size() {
    Value hdr = arr({
        obj({{"format_id", Value("sdr")}, {"ext", Value("mp4")}, {"dynamic_range", Value("SDR")},
             {"url", Value("http://x")}}),
        obj({{"format_id", Value("hdr10")}, {"ext", Value("mp4")}, {"dynamic_range", Value("HDR10")},
             {"url", Value("http://x")}}),
        obj({{"format_id", Value("dv")}, {"ext", Value("mp4")}, {"dynamic_range", Value("DV")},
             {"url", Value("http://x")}}),
        obj({{"format_id", Value("hlg")}, {"ext", Value("mp4")}, {"dynamic_range", Value("HLG")},
             {"url", Value("http://x")}}),
        obj({{"format_id", Value("hdr12")}, {"ext", Value("mp4")}, {"dynamic_range", Value("HDR12")},
             {"url", Value("http://x")}}),
    });
    CHECK_EQ(sorted_ids(hdr, params_with({})),
             (std::vector<std::string>{"dv", "sdr", "hlg", "hdr10", "hdr12"}));
    CHECK_EQ(sorted_ids(hdr, params_with({{"format_sort", arr({Value("hdr:12")})}})),
             (std::vector<std::string>{"dv", "sdr", "hlg", "hdr10", "hdr12"}));
    Value size = arr({
        obj({{"format_id", Value("a")}, {"ext", Value("mp4")}, {"filesize", Value(1000000)},
             {"tbr", Value(1000)}, {"url", Value("http://x")}}),
        obj({{"format_id", Value("b")}, {"ext", Value("mp4")}, {"filesize_approx", Value(2000000)},
             {"tbr", Value(2000)}, {"url", Value("http://x")}}),
        obj({{"format_id", Value("c")}, {"ext", Value("mp4")}, {"tbr", Value(500)},
             {"url", Value("http://x")}}),
    });
    CHECK_EQ(sorted_ids(size, params_with({})),
             (std::vector<std::string>{"c", "a", "b"}));
    CHECK_EQ(sorted_ids(size, params_with({{"format_sort", arr({Value("size")})}})),
             (std::vector<std::string>{"c", "a", "b"}));
    CHECK_EQ(sorted_ids(size, params_with({{"format_sort", arr({Value("filesize:1500000")})}})),
             (std::vector<std::string>{"c", "b", "a"}));
}

void test_fill_sorting_fields() {
    Value formats = arr({
        obj({{"format_id", Value("x")}, {"ext", Value("mp4")}, {"tbr", Value(1000)},
             {"abr", Value(200)}, {"url", Value("http://x/file.mp4")}}),
        obj({{"format_id", Value("y")}, {"url", Value("http://x/stream.m3u8")}}),
        obj({{"format_id", Value("z")}, {"vcodec", Value("none")}, {"acodec", Value("aac")},
             {"url", Value("http://x/audio.mp3")}}),
        obj({{"format_id", Value("w")}, {"ext", Value("flv")}, {"vcodec", Value("h265")},
             {"url", Value("http://x/v.flv")}}),
    });
    FormatSorter sorter(params_with({}), {});
    for (auto& f : formats.as_array()) sorter.calculate_preference(f);
    const Value& x = formats.as_array()[0];
    CHECK_EQ(x.get_string("protocol"), "http");
    CHECK_EQ(x.get_string("video_ext"), "mp4");
    CHECK_EQ(x.get_string("audio_ext"), "none");
    CHECK_EQ(x.get_number("vbr"), 800);
    const Value& y = formats.as_array()[1];
    CHECK_EQ(y.get_string("protocol"), "m3u8_native");
    CHECK_EQ(y.get_string("ext"), "m3u8");
    CHECK_EQ(y.get_string("video_ext"), "m3u8");
    CHECK_EQ(y.get_string("audio_ext"), "none");
    CHECK(y.find("vbr") && y.find("vbr")->is_null());
    CHECK(y.find("abr") && y.find("abr")->is_null());
    CHECK(y.find("tbr") && y.find("tbr")->is_null());
    const Value& z = formats.as_array()[2];
    CHECK_EQ(z.get_string("protocol"), "http");
    CHECK_EQ(z.get_string("ext"), "mp3");
    CHECK_EQ(z.get_string("audio_ext"), "mp3");
    CHECK_EQ(z.get_string("video_ext"), "none");
    CHECK_EQ(z.get_number("vbr"), 0);
    CHECK(z.find("abr") && z.find("abr")->is_null());
    CHECK(z.find("tbr") && z.find("tbr")->is_null());
    const Value& w = formats.as_array()[3];
    CHECK_EQ(w.get_string("protocol"), "http");
    CHECK_EQ(w.get_string("video_ext"), "flv");
    CHECK_EQ(w.get_string("audio_ext"), "none");
    CHECK_EQ(w.get_number("preference"), -100);  // HEVC-over-FLV
    CHECK(w.find("vbr") && w.find("vbr")->is_null());
}

void test_invalid_and_misc() {
    CHECK_THROWS(sorted_ids(res_formats(),
                            params_with({{"format_sort", arr({Value("foo bar")})}})));
    CHECK_THROWS(sorted_ids(res_formats(),
                            params_with({{"format_sort", arr({Value("+")})}})));
    CHECK_EQ(sorted_ids(res_formats(), params_with({{"format_sort", arr({Value("")})}})),
             (std::vector<std::string>{"f360", "f480", "f720", "f1080"}));
    CHECK_EQ(sorted_ids(res_formats(), params_with({{"format_sort", arr({Value("  res  ")})}})),
             (std::vector<std::string>{"f360", "f480", "f720", "f1080"}));

    std::vector<std::string> depr;
    FormatSorterHooks hooks;
    hooks.deprecated_feature = [&](const std::string& m) { depr.push_back(m); };
    CHECK_EQ(sorted_ids(res_formats(), params_with({{"format_sort", arr({Value("customfield")})}}),
                        {}, hooks),
             (std::vector<std::string>{"f360", "f480", "f720", "f1080"}));
    CHECK_EQ(depr.size(), 1u);
    CHECK(depr[0].find("Using arbitrary fields (customfield)") != std::string::npos);
    depr.clear();
    CHECK_EQ(sorted_ids(res_formats(), params_with({{"format_sort", arr({Value("bitrate")})}}),
                        {}, hooks),
             (std::vector<std::string>{"f360", "f480", "f720", "f1080"}));
    CHECK_EQ(depr.size(), 1u);
    CHECK(depr[0].find("Format sorting alias bitrate is deprecated") != std::string::npos);
    CHECK(depr[0].find("Please use br instead") != std::string::npos);

    Value exts = arr({
        obj({{"format_id", Value("m")}, {"ext", Value("mp4")}, {"vcodec", Value("avc1")},
             {"acodec", Value("aac")}, {"url", Value("http://x")}}),
        obj({{"format_id", Value("w")}, {"ext", Value("webm")}, {"vcodec", Value("vp9")},
             {"acodec", Value("opus")}, {"url", Value("http://x")}}),
    });
    CHECK_EQ(sorted_ids(exts, params_with({{"format_sort", arr({Value("ext:mp4:webm")})}})),
             (std::vector<std::string>{"w", "m"}));
    CHECK_EQ(sorted_ids(exts, params_with({})),
             (std::vector<std::string>{"m", "w"}));
    CHECK_EQ(sorted_ids(exts, params_with({{"prefer_free_formats", Value(true)}})),
             (std::vector<std::string>{"m", "w"}));

    Value lang = arr({
        obj({{"format_id", Value("en")}, {"ext", Value("mp4")}, {"language_preference", Value(10)},
             {"url", Value("http://x")}}),
        obj({{"format_id", Value("de")}, {"ext", Value("mp4")}, {"language_preference", Value(5)},
             {"url", Value("http://x")}}),
        obj({{"format_id", Value("none")}, {"ext", Value("mp4")}, {"url", Value("http://x")}}),
    });
    CHECK_EQ(sorted_ids(lang, params_with({})),
             (std::vector<std::string>{"none", "de", "en"}));
    CHECK_EQ(sorted_ids(lang, params_with({{"format_sort", arr({Value("lang")})}})),
             (std::vector<std::string>{"none", "de", "en"}));

    Value proto = arr({
        obj({{"format_id", Value("http")}, {"ext", Value("mp4")}, {"protocol", Value("http")},
             {"url", Value("http://x")}}),
        obj({{"format_id", Value("https")}, {"ext", Value("mp4")}, {"protocol", Value("https")},
             {"url", Value("http://x")}}),
        obj({{"format_id", Value("m3u8")}, {"ext", Value("mp4")}, {"protocol", Value("m3u8_native")},
             {"url", Value("http://x")}}),
        obj({{"format_id", Value("dash")}, {"ext", Value("mp4")},
             {"protocol", Value("http_dash_segments")}, {"url", Value("http://x")}}),
        obj({{"format_id", Value("rtmp")}, {"ext", Value("mp4")}, {"protocol", Value("rtmp")},
             {"url", Value("http://x")}}),
    });
    CHECK_EQ(sorted_ids(proto, params_with({})),
             (std::vector<std::string>{"rtmp", "dash", "m3u8", "http", "https"}));
}

void test_fps_closest() {
    Value fps = arr({
        obj({{"format_id", Value("f30")}, {"ext", Value("mp4")}, {"fps", Value(30)},
             {"url", Value("http://x")}}),
        obj({{"format_id", Value("f60")}, {"ext", Value("mp4")}, {"fps", Value(60)},
             {"url", Value("http://x")}}),
        obj({{"format_id", Value("f24")}, {"ext", Value("mp4")}, {"fps", Value(24)},
             {"url", Value("http://x")}}),
    });
    CHECK_EQ(sorted_ids(fps, params_with({{"format_sort", arr({Value("fps~30")})}})),
             (std::vector<std::string>{"f60", "f24", "f30"}));
    CHECK_EQ(sorted_ids(fps, params_with({{"format_sort", arr({Value("fps:30")})}})),
             (std::vector<std::string>{"f60", "f24", "f30"}));
    CHECK_EQ(sorted_ids(fps, params_with({{"format_sort", arr({Value("+fps~30")})}})),
             (std::vector<std::string>{"f60", "f24", "f30"}));
    CHECK_EQ(sorted_ids(fps, params_with({{"format_sort", arr({Value("fps:1.5")})}})),
             (std::vector<std::string>{"f60", "f30", "f24"}));
    CHECK_EQ(sorted_ids(fps, params_with({{"format_sort", arr({Value("fps:-3")})}})),
             (std::vector<std::string>{"f60", "f30", "f24"}));
    CHECK_EQ(sorted_ids(fps, params_with({{"format_sort", arr({Value("fps")})}})),
             (std::vector<std::string>{"f24", "f30", "f60"}));
}

void test_hasvid_preference_force() {
    Value hv = arr({
        obj({{"format_id", Value("both")}, {"ext", Value("mp4")}, {"vcodec", Value("avc1")},
             {"acodec", Value("aac")}, {"url", Value("http://x")}}),
        obj({{"format_id", Value("vidonly")}, {"ext", Value("mp4")}, {"vcodec", Value("avc1")},
             {"acodec", Value("none")}, {"url", Value("http://x")}}),
        obj({{"format_id", Value("audonly")}, {"ext", Value("mp4")}, {"vcodec", Value("none")},
             {"acodec", Value("aac")}, {"url", Value("http://x")}}),
        obj({{"format_id", Value("neither")}, {"ext", Value("mp4")}, {"vcodec", Value("none")},
             {"acodec", Value("none")}, {"url", Value("http://x")}}),
    });
    CHECK_EQ(sorted_ids(hv, params_with({})),
             (std::vector<std::string>{"neither", "audonly", "vidonly", "both"}));
    Value pref = arr({
        obj({{"format_id", Value("p-neg")}, {"ext", Value("mp4")}, {"preference", Value(-5)},
             {"url", Value("http://x")}}),
        obj({{"format_id", Value("p-zero")}, {"ext", Value("mp4")}, {"preference", Value(0)},
             {"url", Value("http://x")}}),
        obj({{"format_id", Value("p-pos")}, {"ext", Value("mp4")}, {"preference", Value(10)},
             {"url", Value("http://x")}}),
        obj({{"format_id", Value("p-none")}, {"ext", Value("mp4")}, {"url", Value("http://x")}}),
    });
    CHECK_EQ(sorted_ids(pref, params_with({})),
             (std::vector<std::string>{"p-neg", "p-none", "p-zero", "p-pos"}));
    Value vc = arr({
        obj({{"format_id", Value("novideo")}, {"ext", Value("mp4")}, {"url", Value("http://x")}}),
        obj({{"format_id", Value("avc")}, {"ext", Value("mp4")}, {"vcodec", Value("avc1")},
             {"acodec", Value("none")}, {"url", Value("http://x")}}),
        obj({{"format_id", Value("none")}, {"ext", Value("mp4")}, {"vcodec", Value("none")},
             {"acodec", Value("aac")}, {"url", Value("http://x")}}),
    });
    CHECK_EQ(sorted_ids(vc, params_with({{"format_sort", arr({Value("id")})},
                                         {"format_sort_force", Value(true)}})),
             (std::vector<std::string>{"avc", "none", "novideo"}));
    CHECK_EQ(sorted_ids(vc, params_with({{"format_sort", arr({Value("id")})}})),
             (std::vector<std::string>{"none", "avc", "novideo"}));
}

void test_verbose() {
    std::vector<std::string> debug;
    FormatSorterHooks hooks;
    hooks.write_debug = [&](const std::string& m) { debug.push_back(m); };
    FormatSorter sorter(params_with({{"format_sort", arr({Value("abr"), Value("ext")})},
                                     {"verbose", Value(true)}}),
                        {}, hooks);
    CHECK_EQ(debug.size(), 2u);
    if (debug.size() == 2) {
        CHECK_EQ(debug[0], "Sort order given by user: abr, ext");
        CHECK_EQ(debug[1],
                 "Formats sorted by: hasvid, ie_pref, abr, vext, aext, lang, quality, res, "
                 "fps, hdr:12(7), vcodec, channels, acodec, size, br, asr, proto, hasaud, "
                 "source, id");
    }
    debug.clear();
    FormatSorter sorter2(params_with({{"format_sort", arr({Value("vcodec:vp9.2")})},
                                      {"verbose", Value(true)}}),
                         {"id"}, hooks);
    CHECK_EQ(debug.size(), 3u);
    if (debug.size() == 3) {
        CHECK_EQ(debug[0], "Sort order given by user: vcodec:vp9.2");
        CHECK_EQ(debug[1], "Sort order given by extractor: id");
        CHECK_EQ(debug[2],
                 "Formats sorted by: hasvid, ie_pref, vcodec:vp9.2(10), id, lang, quality, "
                 "res, fps, hdr:12(7), channels, acodec, size, br, asr, proto, vext, aext, "
                 "hasaud, source");
    }
}

void test_ydl_sort_formats() {
    YdlSinks sinks;
    std::string screen;
    sinks.screen = [&](const std::string& s) { screen += s; };
    YoutubeDL ydl(params_with({{"format_sort", arr({Value("abr"), Value("ext")})}}),
                  std::move(sinks));
    Value info = obj({{"id", Value("testid")},
                      {"formats", audio_formats()},
                      {"_format_sort_fields", arr({Value("id")})}});
    ydl.sort_formats(info);
    std::vector<std::string> ids;
    for (const auto& f : info.find("formats")->as_array()) ids.push_back(f.get_string("format_id"));
    // _format_sort_fields ['id'] loses to the user's abr/ext sort.
    CHECK_EQ(ids, (std::vector<std::string>{"mp3-32", "aac-32", "ogg-64", "mp3-64", "aac-64"}));
    // The formats were filled in place (protocol / ext / video_ext).
    CHECK_EQ(info.find("formats")->as_array()[0].get_string("protocol"), "http");

    // No formats key at all: no-op, no crash.
    Value info2 = obj({{"id", Value("testid")}, {"url", Value("http://x/v.mp4")}});
    ydl.sort_formats(info2);
    CHECK(!info2.find("formats"));
}

}  // namespace

int main() {
    // Deliberate order (see the header comment): fresh res cases first,
    // the res:~720 leak last among the res tests.
    test_res_fresh();
    test_audio();
    test_video();
    test_vcodec();
    test_res_leak();
    test_hdr_size();
    test_fill_sorting_fields();
    test_invalid_and_misc();
    test_fps_closest();
    test_hasvid_preference_force();
    test_verbose();
    test_ydl_sort_formats();
    return test_finish("format_sorter");
}
