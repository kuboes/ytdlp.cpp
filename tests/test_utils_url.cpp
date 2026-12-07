// Tests for src/utils_url.{hpp,cpp}, translated from yt_dlp test/test_utils.py.
#include "test_common.hpp"
#include "utils_url.hpp"

using namespace ytdlp;

static std::string opt_str(const std::optional<std::string>& o) { return o ? *o : "<none>"; }
static std::string qs_get(const QueryParams& q, const std::string& key) {
    auto* v = q.get(key);
    if (!v || v->empty()) return "<none>";
    std::string out;
    for (size_t i = 0; i < v->size(); ++i) { if (i) out += ","; out += (*v)[i]; }
    return out;
}
static std::vector<uint8_t> bytes_of(const std::string& s) { return std::vector<uint8_t>(s.begin(), s.end()); }

int main() {
    // --- quote / unquote ---
    CHECK_EQ(url_quote("foo bar"), "foo%20bar");
    CHECK_EQ(url_quote_plus("a b+c"), "a+b%2Bc");
    CHECK_EQ(url_unquote("foo%20bar"), "foo bar");
    CHECK_EQ(url_unquote_plus("a+b%2Bc"), "a b+c");

    // --- sanitize_url (test_sanitize_url) ---
    CHECK_EQ(opt_str(sanitize_url("//foo.bar")), "http://foo.bar");
    CHECK_EQ(opt_str(sanitize_url("httpss://foo.bar")), "https://foo.bar");
    CHECK_EQ(opt_str(sanitize_url("rmtps://foo.bar")), "rtmps://foo.bar");
    CHECK_EQ(opt_str(sanitize_url("https://foo.bar")), "https://foo.bar");
    CHECK_EQ(opt_str(sanitize_url("foo bar")), "foo bar");

    // --- extract_basic_auth (test_extract_basic_auth) ---
    { auto r = extract_basic_auth("http://:foo.bar"); CHECK_EQ(r.first, "http://:foo.bar"); CHECK(!r.second); }
    { auto r = extract_basic_auth("http://foo.bar"); CHECK_EQ(r.first, "http://foo.bar"); CHECK(!r.second); }
    { auto r = extract_basic_auth("http://@foo.bar"); CHECK_EQ(r.first, "http://foo.bar"); CHECK_EQ(r.second.value_or(""), "Basic Og=="); }
    { auto r = extract_basic_auth("http://:pass@foo.bar"); CHECK_EQ(r.first, "http://foo.bar"); CHECK_EQ(r.second.value_or(""), "Basic OnBhc3M="); }
    { auto r = extract_basic_auth("http://user:@foo.bar"); CHECK_EQ(r.first, "http://foo.bar"); CHECK_EQ(r.second.value_or(""), "Basic dXNlcjo="); }
    { auto r = extract_basic_auth("http://user:pass@foo.bar"); CHECK_EQ(r.first, "http://foo.bar"); CHECK_EQ(r.second.value_or(""), "Basic dXNlcjpwYXNz"); }

    // --- get_domain / url_basename / base_url ---
    CHECK_EQ(get_domain("http://www.foo.de/bar").value_or(""), "foo.de");
    CHECK_EQ(url_basename("http://foo.de/"), "");
    CHECK_EQ(url_basename("http://foo.de/bar/baz"), "baz");
    CHECK_EQ(url_basename("http://foo.de/bar/baz?x=y"), "baz");
    CHECK_EQ(url_basename("http://foo.de/bar/baz#x=y"), "baz");
    CHECK_EQ(url_basename("http://foo.de/bar/baz/"), "baz");
    CHECK_EQ(url_basename("http://media.w3.org/2010/05/sintel/trailer.mp4"), "trailer.mp4");
    CHECK_EQ(base_url("http://foo.de/"), "http://foo.de/");
    CHECK_EQ(base_url("http://foo.de/bar"), "http://foo.de/");
    CHECK_EQ(base_url("http://foo.de/bar/"), "http://foo.de/bar/");
    CHECK_EQ(base_url("http://foo.de/bar/baz"), "http://foo.de/bar/");
    CHECK_EQ(base_url("http://foo.de/bar/baz?x=z/x/c"), "http://foo.de/bar/");
    CHECK_EQ(base_url("http://foo.de/bar/baz&x=z&w=y/x/c"), "http://foo.de/bar/baz&x=z&w=y/x/");

    // --- urljoin (test_urljoin) ---
    CHECK_EQ(urljoin("http://foo.de/", "/a/b/c.txt").value_or(""), "http://foo.de/a/b/c.txt");
    CHECK_EQ(urljoin("//foo.de/", "/a/b/c.txt").value_or(""), "//foo.de/a/b/c.txt");
    CHECK_EQ(urljoin("http://foo.de/", "a/b/c.txt").value_or(""), "http://foo.de/a/b/c.txt");
    CHECK_EQ(urljoin("http://foo.de", "/a/b/c.txt").value_or(""), "http://foo.de/a/b/c.txt");
    CHECK_EQ(urljoin("http://foo.de", "a/b/c.txt").value_or(""), "http://foo.de/a/b/c.txt");
    CHECK_EQ(urljoin("http://foo.de/", "http://foo.de/a/b/c.txt").value_or(""), "http://foo.de/a/b/c.txt");
    // Protocol-relative inherits the base scheme (urllib.parse.urljoin);
    // the old expectation ("//foo.de/...") was wrong vs Python.
    CHECK_EQ(urljoin("http://foo.de/", "//foo.de/a/b/c.txt").value_or(""), "http://foo.de/a/b/c.txt");
    CHECK_EQ(urljoin_opt(std::nullopt, std::string("http://foo.de/a/b/c.txt")).value_or(""), "http://foo.de/a/b/c.txt");
    CHECK_EQ(urljoin_opt(std::nullopt, std::string("//foo.de/a/b/c.txt")).value_or(""), "//foo.de/a/b/c.txt");
    // urllib.parse.urljoin collapses '//' in the merged (relative) path
    // only; an absolute '/x//y' path keeps its double slash.
    CHECK_EQ(urljoin("https://cdn.example.com/smil//", "movie.mp4").value_or(""),
             "https://cdn.example.com/smil/movie.mp4");
    CHECK_EQ(urljoin("http://foo.de/b/", "/x//y").value_or(""), "http://foo.de/x//y");
    CHECK_EQ(urljoin_opt(std::string(""), std::string("http://foo.de/a/b/c.txt")).value_or(""), "http://foo.de/a/b/c.txt");
    CHECK(urljoin("http://foo.de/", "") == std::nullopt);
    CHECK_EQ(urljoin("http://foo.de/a/b/c.txt", ".././../d.txt").value_or(""), "http://foo.de/d.txt");
    CHECK_EQ(urljoin("http://foo.de/a/b/c.txt", "rtmp://foo.de").value_or(""), "rtmp://foo.de");
    CHECK_EQ(urljoin_opt(std::nullopt, std::string("rtmp://foo.de")).value_or(""), "rtmp://foo.de");

    // --- determine_ext (test_determine_ext) ---
    CHECK_EQ(determine_ext("http://example.com/foo/bar.mp4/?download").value_or(""), "mp4");
    CHECK(determine_ext("http://example.com/foo/bar/?download", std::nullopt) == std::nullopt);
    CHECK(determine_ext("http://example.com/foo/bar.nonext/?download", std::nullopt) == std::nullopt);
    CHECK(determine_ext("http://example.com/foo/bar/mp4?download", std::nullopt) == std::nullopt);
    CHECK_EQ(determine_ext("http://example.com/foo/bar.m3u8//?download").value_or(""), "m3u8");
    CHECK(determine_ext("foobar", std::nullopt) == std::nullopt);

    // --- smuggle_url (test_smuggle_url) ---
    {
        Value data = Value::object({{"\xc3\xb6", Value("\xc3\xb6")}, {"abc", Value::array({Value(3)})}});
        std::string url = "https://foo.bar/baz?x=y#a";
        std::string smug = smuggle_url(url, data);
        auto [u2, d2] = unsmuggle_url(smug);
        CHECK_EQ(u2, url);
        CHECK(d2 && d2->dump() == data.dump());
        auto [u3, d3] = unsmuggle_url(url);
        CHECK_EQ(u3, url);
        CHECK(!d3);
        std::string smug2 = smuggle_url(smuggle_url(url, Value::object({{"a", Value("b")}, {"c", Value("old")}})),
                                    Value::object({{"c", Value("d")}}));
        auto [u4, d4] = unsmuggle_url(smug2);
        CHECK_EQ(u4, url);
        CHECK(d4 && d4->dump() == Value::object({{"a", Value("b")}, {"c", Value("d")}}).dump());
    }

    // --- read_batch_urls (test_read_batch_urls) ---
    {
        std::vector<std::string> lines = {
            "\xef\xbb\xbf foo",
            "            bar\r",
            "            baz",
            "            # More after this line\r",
            "            ; or after this",
            "            bam",
        };
        auto out = read_batch_urls(lines);
        CHECK_EQ(out.size(), (size_t)4);
        if (out.size() == 4) {
            CHECK_EQ(out[0], "foo"); CHECK_EQ(out[1], "bar");
            CHECK_EQ(out[2], "baz"); CHECK_EQ(out[3], "bam");
        }
    }

    // --- urlencode_postdata ---
    {
        auto data = urlencode_postdata({{"username", {"foo@bar.com"}}, {"password", {"1234"}}});
        CHECK(!data.empty());
        CHECK_EQ(std::string(data.begin(), data.end()), "username=foo%40bar.com&password=1234");
    }

    // --- update_url_query (test_update_url_query) ---
    {
        auto q1 = parse_qs(update_url_query("http://example.com/path", {{"quality", {"HD"}}, {"format", {"mp4"}}}));
        CHECK_EQ(qs_get(q1, "quality"), "HD");
        CHECK_EQ(qs_get(q1, "format"), "mp4");
        auto q2 = parse_qs(update_url_query("http://example.com/path", {{"system", {"LINUX", "WINDOWS"}}}));
        CHECK_EQ(qs_get(q2, "system"), "LINUX,WINDOWS");
        auto q3 = parse_qs(update_url_query("http://example.com/path", {{"fields", {"id,formats,subtitles"}}}));
        CHECK_EQ(qs_get(q3, "fields"), "id,formats,subtitles");
        auto q4 = parse_qs(update_url_query("http://example.com/path", {{"fields", {"id,formats,subtitles", "thumbnails"}}}));
        CHECK_EQ(qs_get(q4, "fields"), "id,formats,subtitles,thumbnails");
        auto q5 = parse_qs(update_url_query("http://example.com/path?manifest=f4m", {{"manifest", {}}}));
        CHECK(q5.get("manifest") == nullptr);
        auto q6 = parse_qs(update_url_query("http://example.com/path?system=LINUX&system=WINDOWS", {{"system", {"LINUX"}}}));
        CHECK_EQ(qs_get(q6, "system"), "LINUX");
        auto q7 = parse_qs(update_url_query("http://example.com/path", {{"width", {"1080"}}, {"height", {"720"}}}));
        CHECK_EQ(qs_get(q7, "width"), "1080");
        CHECK_EQ(qs_get(q7, "height"), "720");
        auto q8 = parse_qs(update_url_query("http://example.com/path", {{"bitrate", {"5020.43"}}}));
        CHECK_EQ(qs_get(q8, "bitrate"), "5020.43");
        auto q9 = parse_qs(update_url_query("http://example.com/path", {{"test", {"\xe7\xac\xac\xe4\xba\x8c\xe8\xa1\x8c\xd1\x82\xd0\xb5\xd1\x81\xd1\x82"}}}));
        CHECK_EQ(qs_get(q9, "test"), "\xe7\xac\xac\xe4\xba\x8c\xe8\xa1\x8c\xd1\x82\xd0\xb5\xd1\x81\xd1\x82");
    }

    // --- multipart_encode (test_multipart_encode) ---
    {
        auto [body, ct] = multipart_encode({{"field", bytes_of("value")}}, "AAAAAA");
        CHECK_EQ(std::string(body.begin(), body.end()),
                 "--AAAAAA\r\nContent-Disposition: form-data; name=\"field\"\r\n\r\nvalue\r\n--AAAAAA--\r\n");
        CHECK_EQ(ct, "multipart/form-data; boundary=AAAAAA");
        auto [body2, ct2] = multipart_encode({{"\xe6\xac\x84\xe4\xbd\x8d", bytes_of("\xe5\x80\xbc")}}, "AAAAAA");
        CHECK_EQ(std::string(body2.begin(), body2.end()),
                 "--AAAAAA\r\nContent-Disposition: form-data; name=\"\xe6\xac\x84\xe4\xbd\x8d\"\r\n\r\n\xe5\x80\xbc\r\n--AAAAAA--\r\n");
        CHECK_THROWS(multipart_encode({{"field", bytes_of("value")}}, "value"));
    }

    // --- mimetype2ext (test_mimetype2ext) ---
    CHECK(mimetype2ext(std::nullopt) == std::nullopt);
    CHECK_EQ(mimetype2ext(std::string("video/x-flv")).value_or(""), "flv");
    CHECK_EQ(mimetype2ext(std::string("application/x-mpegURL")).value_or(""), "m3u8");
    CHECK_EQ(mimetype2ext(std::string("text/vtt")).value_or(""), "vtt");
    CHECK_EQ(mimetype2ext(std::string("text/vtt;charset=utf-8")).value_or(""), "vtt");
    CHECK_EQ(mimetype2ext(std::string("text/html; charset=utf-8")).value_or(""), "html");
    CHECK_EQ(mimetype2ext(std::string("audio/x-wav")).value_or(""), "wav");
    CHECK_EQ(mimetype2ext(std::string("audio/x-wav;codec=pcm")).value_or(""), "wav");

    // --- parse_codecs (test_parse_codecs) ---
    CHECK(!parse_codecs("").present);
    { auto r = parse_codecs("avc1.77.30, mp4a.40.2"); CHECK(r.present); CHECK_EQ(r.vcodec.value_or(""), "avc1.77.30"); CHECK_EQ(r.acodec.value_or(""), "mp4a.40.2"); CHECK(!r.dynamic_range); }
    { auto r = parse_codecs("mp4a.40.2"); CHECK(r.present); CHECK_EQ(r.vcodec.value_or("none"), "none"); CHECK_EQ(r.acodec.value_or(""), "mp4a.40.2"); }
    { auto r = parse_codecs("mp4a.40.5,avc1.42001e"); CHECK_EQ(r.vcodec.value_or(""), "avc1.42001e"); CHECK_EQ(r.acodec.value_or(""), "mp4a.40.5"); }
    { auto r = parse_codecs("avc3.640028"); CHECK_EQ(r.vcodec.value_or(""), "avc3.640028"); CHECK_EQ(r.acodec.value_or("none"), "none"); }
    { auto r = parse_codecs(", h264,,newcodec,aac"); CHECK_EQ(r.vcodec.value_or(""), "h264"); CHECK_EQ(r.acodec.value_or(""), "aac"); }
    { auto r = parse_codecs("av01.0.05M.08"); CHECK_EQ(r.vcodec.value_or(""), "av01.0.05M.08"); CHECK(!r.dynamic_range); }
    { auto r = parse_codecs("vp9.2"); CHECK_EQ(r.vcodec.value_or(""), "vp9.2"); CHECK_EQ(r.dynamic_range.value_or(""), "HDR10"); }
    { auto r = parse_codecs("vp09.02.50.10.01.09.18.09.00"); CHECK_EQ(r.vcodec.value_or(""), "vp09.02.50.10.01.09.18.09.00"); CHECK_EQ(r.dynamic_range.value_or(""), "HDR10"); }
    { auto r = parse_codecs("av01.0.12M.10.0.110.09.16.09.0"); CHECK_EQ(r.dynamic_range.value_or(""), "HDR10"); }
    { auto r = parse_codecs("dvhe"); CHECK_EQ(r.vcodec.value_or(""), "dvhe"); CHECK_EQ(r.dynamic_range.value_or(""), "DV"); }
    { auto r = parse_codecs("fLaC"); CHECK_EQ(r.acodec.value_or(""), "flac"); CHECK_EQ(r.vcodec.value_or("none"), "none"); }
    { auto r = parse_codecs("theora, vorbis"); CHECK_EQ(r.vcodec.value_or(""), "theora"); CHECK_EQ(r.acodec.value_or(""), "vorbis"); }
    { auto r = parse_codecs("unknownvcodec, unknownacodec"); CHECK(r.two_unknown); CHECK_EQ(r.vcodec.value_or(""), "unknownvcodec"); CHECK_EQ(r.acodec.value_or(""), "unknownacodec"); }
    CHECK(!parse_codecs("unknown").present);

    // --- get_compatible_ext (test_get_compatible_ext) ---
    CHECK_EQ(get_compatible_ext({std::nullopt}, {std::nullopt, std::nullopt}, {"mp4"}, {"m4a", "m4a"}), "mkv");
    CHECK_EQ(get_compatible_ext({std::nullopt}, {std::nullopt}, {"flv"}, {"flv"}), "flv");
    CHECK_EQ(get_compatible_ext({std::nullopt}, {std::nullopt}, {"mp4"}, {"m4a"}), "mp4");
    CHECK_EQ(get_compatible_ext({std::nullopt}, {std::nullopt}, {"mp4"}, {"webm"}), "mkv");
    CHECK_EQ(get_compatible_ext({std::nullopt}, {std::nullopt}, {"webm"}, {"m4a"}), "mkv");
    CHECK_EQ(get_compatible_ext({std::nullopt}, {std::nullopt}, {"webm"}, {"webm"}), "webm");
    CHECK_EQ(get_compatible_ext({std::nullopt}, {std::nullopt}, {"webm"}, {"weba"}), "webm");
    CHECK_EQ(get_compatible_ext({std::string("h264")}, {std::string("mp4a")}, {"mov"}, {"m4a"}), "mp4");
    CHECK_EQ(get_compatible_ext({std::string("av01.0.12M.08")}, {std::string("opus")}, {"mp4"}, {"webm"}), "webm");
    CHECK_EQ(get_compatible_ext({std::string("vp9")}, {std::string("opus")}, {"webm"}, {"webm"}, {"flv", "mp4"}), "mp4");
    CHECK_EQ(get_compatible_ext({std::string("av1")}, {std::string("mp4a")}, {"webm"}, {"m4a"}, {"webm", "mkv"}), "mkv");

    // --- disposition_filename (test_disposition_filename) ---
    CHECK(disposition_filename(std::nullopt) == std::nullopt);
    CHECK(disposition_filename(std::string("attachment")) == std::nullopt);
    CHECK_EQ(disposition_filename(std::string("attachment; filename=\"video.mp4\"")).value_or(""), "video.mp4");
    CHECK_EQ(disposition_filename(std::string("attachment; FILENAME=\"video.mp4\"")).value_or(""), "video.mp4");
    CHECK_EQ(disposition_filename(std::string("inline; filename=video.mp4")).value_or(""), "video.mp4");
    CHECK_EQ(disposition_filename(std::string("attachment; filename=\" video.mp4 \"")).value_or(""), "video.mp4");
    CHECK_EQ(disposition_filename(std::string("attachment; filename*=UTF-8''r%C3%A9sum%C3%A9.mp4")).value_or(""), "r\xc3\xa9sum\xc3\xa9.mp4");
    CHECK_EQ(disposition_filename(std::string("attachment; filename=fallback.mp4; filename*=UTF-8''actual.webm")).value_or(""), "actual.webm");
    CHECK_EQ(disposition_filename(std::string("attachment; filename*=UTF-8''actual.webm; filename=fallback.mp4")).value_or(""), "actual.webm");

    // --- urlhandle_detect_ext ---
    {
        HTTPHeaderDict h;
        h.set("Content-Disposition", "attachment; filename=fallback.mp4; filename*=UTF-8''actual.webm");
        h.set("Content-Type", "video/mp4");
        CHECK_EQ(urlhandle_detect_ext(h).value_or(""), "webm");
    }

    // --- encode_data_uri / age_restricted / is_html ---
    CHECK_EQ(encode_data_uri(bytes_of("hello"), "text/plain"), "data:text/plain;base64,aGVsbG8=");
    CHECK(!age_restricted(std::nullopt, 10));
    CHECK(!age_restricted(1, std::nullopt));
    CHECK(!age_restricted(8, 10));
    CHECK(age_restricted(18, 14));
    CHECK(!age_restricted(18, 18));
    CHECK(!is_html(bytes_of("\x49\x44\x43<html")));
    CHECK(is_html(bytes_of("<!DOCTYPE foo>\xaa")));
    CHECK(is_html(bytes_of("\xef\xbb\xbf<!DOCTYPE foo>\xaa")));
    CHECK(is_html({0xFF, 0xFE, '<', 0x00, 'h', 0x00, 't', 0x00, 'm', 0x00, 'l', 0x00, '>', 0x00, 0xE4, 0x00}));
    CHECK(is_html({0xFE, 0xFF, 0x00, '<', 0x00, 'h', 0x00, 't', 0x00, 'm', 0x00, 'l', 0x00, '>', 0x00, 0xE4}));

    // --- iri_to_uri (test_iri_to_uri) ---
    CHECK_EQ(iri_to_uri("https://www.google.com/search?q=foo&ie=utf-8&oe=utf-8&client=firefox-b"),
             "https://www.google.com/search?q=foo&ie=utf-8&oe=utf-8&client=firefox-b");
    CHECK_EQ(iri_to_uri("https://www.google.com/search?q=K\xc3\xa4seso\xc3\x9f" "enr\xc3\xbc" "hrl\xc3\xb6" "ffel"),
             "https://www.google.com/search?q=K%C3%A4seso%C3%9Fenr%C3%BChrl%C3%B6ffel");
    CHECK_EQ(iri_to_uri("https://www.google.com/search?q=lt<+gt>+eq%3D+amp%26+percent%25+hash%23+colon%3A+tilde~#trash=?&garbage=#"),
             "https://www.google.com/search?q=lt%3C+gt%3E+eq%3D+amp%26+percent%25+hash%23+colon%3A+tilde~#trash=?&garbage=#");
    CHECK_EQ(iri_to_uri("http://\xd0\xbf\xd1\x80\xd0\xb0\xd0\xb2\xd0\xbe\xd0\xb7\xd0\xb0\xd1\x89\xd0\xb8\xd1\x82\xd0\xb0" "38.\xd1\x80\xd1\x84/category/news/"),
             "http://xn--38-6kcaak9aj5chl4a3g.xn--p1ai/category/news/");
    CHECK_EQ(iri_to_uri("http://www.\xd0\xbf\xd1\x80\xd0\xb0\xd0\xb2\xd0\xbe\xd0\xb7\xd0\xb0\xd1\x89\xd0\xb8\xd1\x82\xd0\xb0" "38.\xd1\x80\xd1\x84/category/news/"),
             "http://www.xn--38-6kcaak9aj5chl4a3g.xn--p1ai/category/news/");
    CHECK_EQ(iri_to_uri("https://i\xe2\x9d\xa4.ws/emojidomain/\xf0\x9f\x91\x8d\xf0\x9f\x91\x8f\xf0\x9f\xa4\x9d\xf0\x9f\x92\xaa"),
             "https://xn--i-7iq.ws/emojidomain/%F0%9F%91%8D%F0%9F%91%8F%F0%9F%A4%9D%F0%9F%92%AA");
    CHECK_EQ(iri_to_uri("http://\xe6\x97\xa5\xe6\x9c\xac\xe8\xaa\x9e.jp/"), "http://xn--wgv71a119e.jp/");
    CHECK_EQ(iri_to_uri("http://\xe5\xaf\xbc\xe8\x88\xaa.\xe4\xb8\xad\xe5\x9b\xbd/"), "http://xn--fet810g.xn--fiqs8s/");
    CHECK_EQ(iri_to_uri("file://example.org/run.exe", {"file"}), "file://example.org/run.exe");
    CHECK_THROWS(iri_to_uri("file://example.org/run.exe"));

    // --- clean_podcast_url (test_clean_podcast_url) ---
    CHECK_EQ(clean_podcast_url("https://www.podtrac.com/pts/redirect.mp3/chtbl.com/track/5899E/traffic.megaphone.fm/HSW7835899191.mp3"),
             "https://traffic.megaphone.fm/HSW7835899191.mp3");
    CHECK_EQ(clean_podcast_url("https://play.podtrac.com/npr-344098539/edge1.pod.npr.org/anon.npr-podcasts/podcast/npr/waitwait/2020/10/20201003_waitwait_wwdtmpodcast201003-015621a5-f035-4eca-a9a1-7c118d90bc3c.mp3"),
             "https://edge1.pod.npr.org/anon.npr-podcasts/podcast/npr/waitwait/2020/10/20201003_waitwait_wwdtmpodcast201003-015621a5-f035-4eca-a9a1-7c118d90bc3c.mp3");
    CHECK_EQ(clean_podcast_url("https://pdst.fm/e/2.gum.fm/chtbl.com/track/chrt.fm/track/34D33/pscrb.fm/rss/p/traffic.megaphone.fm/ITLLC7765286967.mp3?updated=1687282661"),
             "https://traffic.megaphone.fm/ITLLC7765286967.mp3?updated=1687282661");
    CHECK_EQ(clean_podcast_url("https://pdst.fm/e/https://mgln.ai/e/441/www.buzzsprout.com/1121972/13019085-ep-252-the-deep-life-stack.mp3"),
             "https://www.buzzsprout.com/1121972/13019085-ep-252-the-deep-life-stack.mp3");

    return test_finish("utils_url");
}
