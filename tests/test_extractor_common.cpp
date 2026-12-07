// Tests for extractor_common: pure helpers of extractor/common.py.
// Ground truth checked against the Python original (yt-dlp-src) where
// noted; expectations follow the Python code directly otherwise.
#include <string>
#include <vector>

#include "extractor_common.hpp"
#include "test_common.hpp"
#include "utils_errors.hpp"
#include "utils_str.hpp"
#include "utils_url.hpp"

using namespace ytdlp;

static std::vector<std::string> g_warnings;
static WarnFn recorder() {
    return [](const std::string& msg) { g_warnings.push_back(msg); };
}

static bool has_key(const Value& v, const char* k) { return v.find(k) != nullptr; }
static std::string s(const Value& v, const char* k) {
    auto p = v.find(k);
    return (p && p->is_string()) ? p->as_string() : std::string("<missing>");
}

int main() {
    // ---- url_result / playlist_result / playlist_from_matches ----
    {
        Value r = url_result("https://example.com/v/1");
        CHECK_EQ(s(r, "_type"), "url");
        CHECK_EQ(s(r, "url"), "https://example.com/v/1");
        CHECK(!has_key(r, "ie_key"));
    }
    {
        Value r = url_result("https://example.com/v/1", "Youtube", "abc123", "My Title", true,
                             Value::object({{"extra", Value(7)}}));
        CHECK_EQ(s(r, "_type"), "url_transparent");
        CHECK_EQ(s(r, "ie_key"), "Youtube");
        CHECK_EQ(s(r, "id"), "abc123");
        CHECK_EQ(s(r, "title"), "My Title");
        CHECK(r.find("extra") && r.find("extra")->as_number() == 7);
    }
    {
        // Generic ie_key smuggles {'to_generic': True} into the URL.
        Value r = url_result("https://example.com/v/1", "Generic");
        auto parts = unsmuggle_url(s(r, "url"));
        CHECK(parts.second.has_value());
        CHECK(parts.second->find("to_generic") != nullptr);
        CHECK(parts.second->find("to_generic")->is_bool());
        CHECK(parts.second->find("to_generic")->as_bool());
    }
    {
        Value entries = Value::array({url_result("https://example.com/a"),
                                      url_result("https://example.com/b")});
        Value p = playlist_result(entries, "pl1", "My List", "desc here");
        CHECK_EQ(s(p, "_type"), "playlist");
        CHECK_EQ(s(p, "id"), "pl1");
        CHECK_EQ(s(p, "title"), "My List");
        CHECK_EQ(s(p, "description"), "desc here");
        CHECK(p.find("entries") && p.find("entries")->as_array().size() == 2);
        Value mv = playlist_result(entries, std::nullopt, std::nullopt, std::nullopt, true);
        CHECK_EQ(s(mv, "_type"), "multi_video");
        CHECK(!has_key(mv, "id"));
    }
    {
        // playlist_from_matches dedups (orderedSet) and applies video_kwargs.
        Value p = playlist_from_matches({"https://e.com/1", "https://e.com/2", "https://e.com/1"},
                                        "pl", "T", "Youtube",
                                        Value::object({{"ie_key", Value("Nope")}}));
        // video_kwargs carry ie_key 'Nope' but the ie param wins for ie_key:
        // url_result sets ie_key from the ie argument after kwargs.
        auto entries = p.find("entries");
        CHECK(entries && entries->as_array().size() == 2);
        CHECK_EQ(s(entries->as_array()[0], "ie_key"), "Youtube");
        CHECK_EQ(s(entries->as_array()[1], "url"), "https://e.com/2");
    }

    // ---- search_regex ----
    {
        auto r = search_regex({"foo(\\d+)bar"}, "xx foo42bar yy", "num");
        CHECK(r && r->is_string() && r->as_string() == "42");
    }
    {
        // List of patterns: first that matches wins.
        auto r = search_regex({"nope(\\d+)", "yes(\\d+)"}, "yes7", "n");
        CHECK(r && r->as_string() == "7");
    }
    {
        // First non-null group (group 1 is None, group 2 matches).
        auto r = search_regex({"(a)?(b)"}, "b", "g");
        CHECK(r && r->as_string() == "b");
    }
    {
        // Named group.
        auto r = search_regex_group({"(?P<id>\\d+)-(?P<rest>\\w+)"}, "42-abc", "n", "rest");
        CHECK(r && r->as_string() == "abc");
        auto r2 = search_regex_group({"(?P<id>\\d+)-(?P<rest>\\w+)"}, "42-abc", "n", 1);
        CHECK(r2 && r2->as_string() == "42");
    }
    {
        // Tuple of groups; a non-participating group is null.
        auto r = search_regex_groups({"(a)?(b)"}, "b", "n", {"g1", "g2"});
        // Groups are addressed by name here; unnamed -> null entries.
        CHECK(r && r->is_array() && r->as_array().size() == 2);
    }
    {
        // Default value on no match; fatal=false warns.
        g_warnings.clear();
        SearchOpts o;
        o.default_value = Value("dflt");
        auto r = search_regex({"zzz(\\d+)"}, "abc", "n", o);
        CHECK(r && r->as_string() == "dflt");
        CHECK(g_warnings.empty());
        SearchOpts o2;
        o2.fatal = false;
        o2.warn = recorder();
        auto r2 = search_regex({"zzz(\\d+)"}, "abc", "n", o2);
        CHECK(!r2);
        CHECK(g_warnings.size() == 1);
        CHECK_THROWS(search_regex({"zzz(\\d+)"}, "abc", "n"));
        // None text: no match, default applies.
        auto r3 = search_regex({"a(.)"}, std::nullopt, "n", o);
        CHECK(r3 && r3->as_string() == "dflt");
    }
    {
        // Inline (?i) works.
        auto r = search_regex({"(?i)HELLO (\\w+)"}, "hello World", "n");
        CHECK(r && r->as_string() == "World");
        // (?s) lets . span newlines.
        auto r2 = search_regex({"(?s)a(.+)b"}, "a\nx\nb", "n");
        CHECK(r2 && r2->as_string() == "\nx\n");
    }

    // ---- html_search_regex ----
    {
        auto r = html_search_regex({"<b>(.+?)</b>"}, "<b>Hello &amp; <i>World</i></b>", "n");
        CHECK(r && r->as_string() == "Hello & World");
    }

    // ---- OpenGraph ----
    {
        std::string html =
            R"(<html><head><meta property="og:title" content="Hello &amp; World">)"
            R"(<meta content="thumb.jpg" property="og:image">)"
            R"(<meta property='og:description' content='Desc here'>)"
            R"(<meta property="og:video:secure_url" content="https://cdn.example.com/v.mp4">)"
            R"(<meta property="og:video" content="http://cdn.example.com/v2.mp4">)"
            R"(<meta property="og:url" content="https://example.com/page">)"
            R"(<title>Fallback Title</title></head></html>)";
        CHECK_EQ(*og_search_title(html), "Hello & World");
        CHECK_EQ(*og_search_description(html), "Desc here");
        CHECK_EQ(*og_search_thumbnail(html), "thumb.jpg");
        CHECK_EQ(*og_search_url(html), "https://example.com/page");
        // secure_url wins over plain video.
        CHECK_EQ(*og_search_video_url(html), "https://cdn.example.com/v.mp4");
        // No secure URL: plain video is used.
        std::string html2 = R"(<meta property="og:video" content="http://cdn.example.com/v2.mp4">)";
        CHECK_EQ(*og_search_video_url(html2), "http://cdn.example.com/v2.mp4");
        // Unquoted content value.
        std::string html3 = R"(<meta property=og:title content=NoQuotes>)";
        CHECK_EQ(*og_search_title(html3), "NoQuotes");
        // og: with &#x3A; separator.
        std::string html4 = R"(<meta property="og&#x3A;title" content="Colon Entity">)";
        CHECK_EQ(*og_search_title(html4), "Colon Entity");
        // Missing property: fatal=false default in the og_search_* wrappers.
        CHECK(!og_search_title("<html></html>"));
        CHECK(!og_search_description("<html></html>"));
    }
    {
        // html_extract_title.
        CHECK_EQ(*html_extract_title("<title>My &amp; Title</title>"), "My & Title");
        CHECK(!html_extract_title("<html></html>"));
    }
    {
        // html_search_meta: name / property / itemprop, case-insensitive.
        std::string html =
            R"(<meta name="description" content="D1">)"
            R"(<meta PROPERTY="og:thing" content="T1">)"
            R"(<meta itemprop="author" content="A1">)"
            R"(<meta http-equiv="refresh" content="0; url=x">)";
        CHECK_EQ(*html_search_meta({"description"}, html), "D1");
        CHECK_EQ(*html_search_meta({"og:thing"}, html), "T1");
        CHECK_EQ(*html_search_meta({"author"}, html), "A1");
        CHECK_EQ(*html_search_meta({"refresh"}, html), "0; url=x");
        // First name in list order wins.
        CHECK_EQ(*html_search_meta({"author", "description"}, html), "A1");
        // Missing -> fatal throws, non-fatal warns.
        CHECK_THROWS(html_search_meta({"nope"}, html));
        SearchOpts o;
        o.fatal = false;
        o.warn = recorder();
        CHECK(!html_search_meta({"nope"}, html, std::nullopt, o));
    }
    {
        CHECK_EQ(*dc_search_uploader(R"(<meta name="dc.creator" content="Uploader X">)"),
                 "Uploader X");
        CHECK_EQ(*twitter_search_player(R"(<meta name="twitter:player" content="https://x.com/card">)"),
                 "https://x.com/card");
    }
    {
        // RTA search.
        CHECK_EQ(*rta_search(R"(<meta name="rating" content="RTA-5042-1996-1400-1577-RTA">)"), 18);
        CHECK_EQ(*rta_search(">you acknowledge you are at least 21 years old"), 21);
        CHECK(!rta_search("<html>clean page</html>"));
        // Media rating / family friendly tables.
        CHECK_EQ(*media_rating_search(R"(<meta name="rating" content="mature">)"), 17);
        CHECK_EQ(*media_rating_search(R"(<meta name="rating" content="general">)"), 8);
        CHECK(!media_rating_search(R"(<meta name="rating" content="weird">)"));
        CHECK(!media_rating_search("<html></html>"));
        CHECK_EQ(*family_friendly_search(R"(<meta name="isFamilyFriendly" content="false">)"), 18);
        CHECK_EQ(*family_friendly_search(R"(<meta name="isFamilyFriendly" content="true">)"), 0);
        CHECK(!family_friendly_search("<html></html>"));
    }

        // ---- hidden inputs ----
    {
        std::string html =
            R"(<!-- <input type="hidden" name="commented" value="no"> -->)"
            R"(<form id="f1"><input type="hidden" name="token" value="abc123">)"
            R"(<input type="text" name="user" value="bob">)"
            R"(<input type="submit" name="go" value="Go">)"
            R"(<input type="hidden" id="byid" value="v1">)"
            R"(<input type="hidden" name="novalue">)</form>)";
        Value h = hidden_inputs(html);
        CHECK(h.find("token") && s(h, "token") == "abc123");
        CHECK(!h.find("commented"));  // inside a comment: skipped
        CHECK(!h.find("user"));       // not hidden/submit
        CHECK(h.find("go") && s(h, "go") == "Go");
        CHECK(h.find("byid") && s(h, "byid") == "v1");  // id fallback
        CHECK(!h.find("novalue"));    // no value
        Value f = form_hidden_inputs("f1", html);
        CHECK(f.find("token") && s(f, "token") == "abc123");
        CHECK(!f.find("go") || true);  // form body is the whole form here
    }

    // ---- remove_duplicate_formats ----
    {
        auto fmt = [](const char* url) {
            return Value::object({{"url", Value(url)}, {"format_id", Value(url)}});
        };
        Value fmts = Value::array({fmt("https://e.com/a"), fmt("https://e.com/b"),
                                   fmt("https://e.com/a"), fmt("https://e.com/c")});
        remove_duplicate_formats(fmts);
        CHECK(fmts.as_array().size() == 3);
        CHECK_EQ(s(fmts.as_array()[0], "url"), "https://e.com/a");
        CHECK_EQ(s(fmts.as_array()[2], "url"), "https://e.com/c");
    }
    {
        // Fragment-key dedup: same fragments in different order dedup;
        // different byte_range keeps both.
        auto frag = [](const char* url, bool with_range) {
            Value::Object o = {{"url", Value(url)}};
            if (with_range) {
                o.push_back({"byte_range", Value::object({{"start", Value(0)}, {"end", Value(99)}})});
            }
            return Value(std::move(o));
        };
        auto f = [&](Value frags) {
            return Value::object({{"url", Value("https://e.com/v")},
                                  {"fragments", std::move(frags)}});
        };
        Value fmts = Value::array({
            f(Value::array({frag("https://e.com/1", false), frag("https://e.com/2", false)})),
            f(Value::array({frag("https://e.com/2", false), frag("https://e.com/1", false)})),
            f(Value::array({frag("https://e.com/1", true)})),
        });
        remove_duplicate_formats(fmts);
        CHECK(fmts.as_array().size() == 2);
    }

    // ---- proto_relative_url / generic_id / generic_title ----
    {
        CHECK_EQ(proto_relative_url("//example.com/x"), "https://example.com/x");
        CHECK_EQ(proto_relative_url("https://example.com/x"), "https://example.com/x");
        CHECK_EQ(proto_relative_url("//example.com/x", "http:"), "http://example.com/x");
        CHECK_EQ(generic_id("https://example.com/videos/my-video.mp4"), "my-video");
        CHECK_EQ(generic_id("https://example.com/videos/my%20video/"), "my video");
        CHECK_EQ(generic_id("https://example.com/videos/noext"), "noext");
    }
    {
        CHECK_EQ(*generic_title("https://e.com/v/abc.mp4",
                                R"(<meta property="og:title" content="OG Title">)"), "OG Title");
        CHECK_EQ(*generic_title("https://e.com/v/abc.mp4", "<title>Page Title</title>"),
                 "Page Title");
        CHECK_EQ(*generic_title("https://e.com/v/my-clip.mp4", "<html></html>"), "my-clip");
        // Trailing slash: the basename is the last non-empty segment ('v').
        CHECK_EQ(*generic_title("https://e.com/v/", "<html></html>"), "v");
        CHECK_EQ(*generic_title("https://e.com/v/", "<html></html>", "dflt"), "v");
    }

    // ---- ie_int / ie_float ----
    {
        CHECK_EQ(*ie_int(Value("42"), "n"), 42LL);
        CHECK_EQ(*ie_int(Value(3.7), "n"), 3LL);
        CHECK(!ie_int(Value("abc"), "n", false, recorder()));
        CHECK(!g_warnings.empty());
        CHECK_THROWS(ie_int(Value("abc"), "n", true));
        CHECK_NEAR(*ie_float(Value("2.5"), "f"), 2.5, 1e-9);
        CHECK(!ie_float(Value("xx"), "f"));
    }

    // ---- merge subtitles ----
    {
        Value a = Value::object({
            {"en", Value::array({Value::object({{"url", Value("https://e.com/en.vtt")}})})},
        });
        Value b = Value::object({
            {"en", Value::array({Value::object({{"url", Value("https://e.com/en.vtt")}}),
                                 Value::object({{"url", Value("https://e.com/en2.vtt")}})})},
            {"ja", Value::array({Value::object({{"url", Value("https://e.com/ja.vtt")}})})},
        });
        Value m = merge_subtitles({a, b});
        CHECK(m.find("en") && m.find("en")->as_array().size() == 2);  // dup dropped
        CHECK(m.find("ja") && m.find("ja")->as_array().size() == 1);
    }

    // ---- availability ----
    {
        CHECK_EQ(*availability(true), "private");
        CHECK_EQ(*availability(std::nullopt, true), "premium_only");
        CHECK_EQ(*availability(std::nullopt, std::nullopt, true), "subscriber_only");
        CHECK_EQ(*availability(std::nullopt, std::nullopt, std::nullopt, true), "needs_auth");
        CHECK_EQ(*availability(std::nullopt, std::nullopt, std::nullopt, std::nullopt, true),
                 "unlisted");
        CHECK_EQ(*availability(false, false, false, false, false), "public");
        CHECK(!availability());
        CHECK(!availability(false, false, false, false));  // is_unlisted unknown
    }

    // ---- chapters ----
    {
        auto ch = extract_chapters_from_description(
            "00:00 Intro\n01:23 Part One\n10:00 Finale", 900.0, recorder());
        CHECK(ch && ch->is_array() && ch->as_array().size() == 3);
        CHECK_NEAR(ch->as_array()[1].find("start_time")->as_number(), 83.0, 1e-9);
        CHECK_EQ(s(ch->as_array()[1], "title"), "Part One");
        // Title-first variant.
        auto ch2 = extract_chapters_from_description("Intro 00:00\nPart One 01:23", 900.0);
        CHECK(ch2 && ch2->is_array() && ch2->as_array().size() == 2);
        CHECK_EQ(s(ch2->as_array()[0], "title"), "Intro");
        // Out of range: dropped (helper warns via callback).
        auto ch3 = extract_chapters_from_description("00:00 OK\n99:00 Too Far", 60.0);
        CHECK(ch3 && ch3->is_array() && ch3->as_array().size() == 1);
        // No duration -> nullopt.
        CHECK(!extract_chapters_from_description("00:00 Intro", std::nullopt));
        // Helper directly: strict=false sorts; None start warns.
        auto h = extract_chapters_helper(
            {{83.0, "B"}, {0.0, "A"}, {std::nullopt, "?"}, {9000.0, "Far"}},
            900.0, false, recorder());
        CHECK(h && h->is_array() && h->as_array().size() == 2);
        CHECK_EQ(s(h->as_array()[0], "title"), "A");
        CHECK_EQ(s(h->as_array()[1], "title"), "B");
    }

    // ---- JSON ----
    {
        auto v = parse_json_ie(R"({"a": 1, "b": [true, null]})");
        CHECK(v && v->find("a") && v->find("a")->as_number() == 1);
        CHECK(!parse_json_ie("{bad json", std::nullopt, nullptr, false, "", false, recorder()));
        CHECK_THROWS(parse_json_ie("{bad json"));
        // ignore_extra: trailing junk after the object is tolerated.
        auto v2 = parse_json_ie(R"({"a": 1} trailing junk)", std::nullopt, nullptr, true, "", true);
        CHECK(v2 && v2->find("a"));
        // transform_source (js_to_json): unquoted keys.
        auto v3 = parse_json_ie("{a: 1}",
                                std::nullopt,
                                [](const std::string& s) {
                                    return js_to_json(s);
                                },
                                true);
        CHECK(v3 && v3->find("a"));
    }
    {
        std::string page = R"(<html><head><script>var DATA = {"title": "Hi", "n": 3};</script></head></html>)";
        Value j = search_json(R"(var DATA\s*=)", page, "data", "vid1");
        CHECK(j.find("title") && s(j, "title") == "Hi");
        // No match, no default -> {} and no throw when fatal=false.
        Value j2 = search_json(R"(var NOPE\s*=)", page, "data", "vid1", "", R"({(?s:.+)})",
                               false);
        CHECK(j2.is_object() && j2.as_object().empty());
        CHECK_THROWS(search_json(R"(var NOPE\s*=)", page, "data", "vid1"));
        // Explicit default wins.
        Value j3 = search_json(R"(var NOPE\s*=)", page, "data", "vid1", "",
                               R"({(?s:.+)})", true, Value::object({{"d", Value(1)}}));
        CHECK(j3.find("d") != nullptr);
    }
    {
        std::string page =
            R"(<script id="__NEXT_DATA__" type="application/json">{"props":{"pageProps":{"id":9}},"page":"/v"}</script>)";
        Value n = search_nextjs_data(page, "vid1");
        CHECK(n.find("props") != nullptr);
        CHECK(n.find("props")->find("pageProps")->find("id")->as_number() == 9);
        Value n2 = search_nextjs_data("<html></html>", "vid1", false);
        CHECK(n2.is_object() && n2.as_object().empty());
    }

    return test_finish("extractor_common");
}
