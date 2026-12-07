// Port of the pure helpers of yt_dlp/extractor/common.py (InfoExtractor).
// Only the dependency-free parts are here: result builders, regex search,
// OpenGraph/meta HTML helpers, format dedup, coercion, subtitles merge,
// availability, chapters from description, JSON search / Next.js data.
// Everything that needs a downloader, the network, or a JS runtime
// (webpage download, m3u8/mpd/smil/f4m/ism/akamai/wowza/jwplayer parsing,
// _search_nuxt_*, devalue) is NOT ported yet.
//
// Deliberate differences from Python:
//  - _search_regex flags are bool dotall/icase on SearchOpts instead of
//    re flags; inline (?i)/(?s) in patterns still work (PyRegex).
//  - _html_search_meta is implemented by scanning <meta> tags and
//    checking attributes with extract_attributes, because std::regex
//    cannot express the lookahead in Python's _meta_regex. Behaviour
//    matches for quoted content values; an unquoted content value is
//    returned here where Python would not match it at all.
//  - _og_regexes' trailing (?=\s|/?>) lookahead is dropped: the value
//    character class already excludes every terminator, so a greedy
//    match is equivalent.
//  - _hidden_inputs strips HTML comments with a manual scan instead of
//    the (?!<!--) lookahead regex; nested '<!--' restarts the comment
//    the same way re.search would find the next start.
//  - _extract_chapters_from_description matches per line instead of
//    (?m); equivalent for ^...$ patterns.
//  - Non-fatal warnings go through the injected WarnFn (default: drop).
//    Python appends bug_reports_message() to the warning; that text is
//    not added here.
#pragma once

#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "infodict.hpp"

namespace ytdlp {

// Warning sink for non-fatal extraction failures (Python: report_warning).
using WarnFn = std::function<void(const std::string&)>;
// Optional string transform of a JSON source before parsing
// (Python: transform_source, e.g. js_to_json).
using JsonTransform = std::function<std::string(const std::string&)>;

struct SearchOpts {
    // Default value returned on no match (Python: default=NO_DEFAULT).
    // When set, fatal is ignored (Python forces fatal=False).
    std::optional<Value> default_value;
    bool fatal = true;
    bool dotall = false;  // Python: flags=re.DOTALL
    bool icase = false;   // Python: flags=re.IGNORECASE
    WarnFn warn;
};

// ---- Result builders (url_result / playlist_result / playlist_from_matches) ----

// extra carries any additional info-dict keys; _type and url always win.
Value url_result(const std::string& url,
                 const std::optional<std::string>& ie_key = std::nullopt,
                 const std::optional<std::string>& video_id = std::nullopt,
                 const std::optional<std::string>& video_title = std::nullopt,
                 bool url_transparent = false,
                 const Value& extra = Value::object({}));
Value playlist_result(const Value& entries,
                      const std::optional<std::string>& playlist_id = std::nullopt,
                      const std::optional<std::string>& playlist_title = std::nullopt,
                      const std::optional<std::string>& playlist_description = std::nullopt,
                      bool multi_video = false,
                      const Value& extra = Value::object({}));
Value playlist_from_matches(const std::vector<std::string>& matches,
                            const std::optional<std::string>& playlist_id = std::nullopt,
                            const std::optional<std::string>& playlist_title = std::nullopt,
                            const std::optional<std::string>& ie_key = std::nullopt,
                            const Value& video_kwargs = Value::object({}),
                            const Value& extra = Value::object({}));

// ---- Regex search (_search_regex / _html_search_regex) ----

// First non-null group of the first matching pattern, or the default,
// or throws RegexNotFoundError (fatal) / warns and returns nullopt.
// nullopt text is treated as "no match" (Python: string is None).
std::optional<Value> search_regex(const std::vector<std::string>& patterns,
                                  const std::optional<std::string>& text,
                                  const std::string& name,
                                  const SearchOpts& opts = {});
// One group by name (or 1-based index via the int overload).
std::optional<Value> search_regex_group(const std::vector<std::string>& patterns,
                                        const std::optional<std::string>& text,
                                        const std::string& name, const std::string& group,
                                        const SearchOpts& opts = {});
std::optional<Value> search_regex_group(const std::vector<std::string>& patterns,
                                        const std::optional<std::string>& text,
                                        const std::string& name, int group,
                                        const SearchOpts& opts = {});
// Several groups at once -> Value array (a group that did not
// participate is null, like Python's tuple of group() results).
std::optional<Value> search_regex_groups(const std::vector<std::string>& patterns,
                                         const std::optional<std::string>& text,
                                         const std::string& name,
                                         const std::vector<std::string>& groups,
                                         const SearchOpts& opts = {});

// Like search_regex, but the result is passed through clean_html.
std::optional<Value> html_search_regex(const std::vector<std::string>& patterns,
                                       const std::optional<std::string>& text,
                                       const std::string& name,
                                       const SearchOpts& opts = {});
std::optional<Value> html_search_regex_group(const std::vector<std::string>& patterns,
                                             const std::optional<std::string>& text,
                                             const std::string& name,
                                             const std::string& group,
                                             const SearchOpts& opts = {});
std::optional<Value> html_search_regex_groups(const std::vector<std::string>& patterns,
                                              const std::optional<std::string>& text,
                                              const std::string& name,
                                              const std::vector<std::string>& groups,
                                              const SearchOpts& opts = {});

// ---- OpenGraph / meta helpers ----

std::vector<std::string> og_regexes(const std::string& prop);
std::optional<std::string> og_search_property(const std::vector<std::string>& props,
                                              const std::string& html,
                                              const std::optional<std::string>& name = std::nullopt,
                                              const SearchOpts& opts = {});
std::optional<std::string> og_search_thumbnail(const std::string& html,
                                               const SearchOpts& opts = {});
std::optional<std::string> og_search_description(const std::string& html,
                                                 const SearchOpts& opts = {});
std::optional<std::string> og_search_title(const std::string& html,
                                           const SearchOpts& opts = {});
std::optional<std::string> og_search_video_url(const std::string& html,
                                               const std::string& name = "video url",
                                               bool secure = true,
                                               const SearchOpts& opts = {});
std::optional<std::string> og_search_url(const std::string& html,
                                         const SearchOpts& opts = {});
std::optional<std::string> html_extract_title(const std::string& html,
                                              const std::string& name = "title",
                                              const SearchOpts& opts = {});
// Searches <meta> tags whose itemprop/name/property/id/http-equiv
// attribute equals one of `names`; returns the content value.
std::optional<std::string> html_search_meta(const std::vector<std::string>& names,
                                            const std::string& html,
                                            const std::optional<std::string>& display_name = std::nullopt,
                                            const SearchOpts& opts = {});
std::optional<std::string> dc_search_uploader(const std::string& html);
std::optional<int> rta_search(const std::string& html);
std::optional<int> media_rating_search(const std::string& html);
std::optional<int> family_friendly_search(const std::string& html);
std::optional<std::string> twitter_search_player(const std::string& html);

// ---- HTML forms ----

Value hidden_inputs(const std::string& html);
Value form_hidden_inputs(const std::string& form_id, const std::string& html);

// ---- Formats ----

// In-place dedup by URL, or by fragment (url, byte_range) key when the
// format has fragments (Python: _remove_duplicate_formats).
void remove_duplicate_formats(Value& formats);

// ---- URLs / IDs / titles ----

// Python: _proto_relative_url (default scheme is the http_scheme(),
// i.e. "https:" unless prefer_insecure).
std::string proto_relative_url(const std::string& url, const std::string& scheme = "https:");
// Python: _generic_id / _generic_title.
std::string generic_id(const std::string& url);
std::optional<std::string> generic_title(const std::string& url, const std::string& webpage,
                                         const std::optional<std::string>& def = std::nullopt);

// ---- Coercion (_int / _float) ----

// Returns nullopt (and warns, or throws ExtractorError when fatal) when
// the value cannot be parsed, like Python's _int/_float.
std::optional<long long> ie_int(const Value& v, const std::string& name, bool fatal = false,
                                WarnFn warn = nullptr, double scale = 1,
                                std::optional<long long> def = std::nullopt);
std::optional<double> ie_float(const Value& v, const std::string& name, bool fatal = false,
                               WarnFn warn = nullptr, double scale = 1, double invscale = 1,
                               std::optional<double> def = std::nullopt);

// ---- Subtitles ----

Value merge_subtitle_items(const Value& list1, const Value& list2);
Value merge_subtitles(const std::vector<Value>& dicts,
                      const Value& target = Value::object({}));

// ---- Availability ----

// Python: _availability; all params default to "unknown" (nullopt).
std::optional<std::string> availability(const std::optional<bool>& is_private = std::nullopt,
                                        const std::optional<bool>& needs_premium = std::nullopt,
                                        const std::optional<bool>& needs_subscription = std::nullopt,
                                        const std::optional<bool>& needs_auth = std::nullopt,
                                        const std::optional<bool>& is_unlisted = std::nullopt);

// ---- Chapters ----

// Python: _extract_chapters_helper. chapters are (start_time, title)
// pairs; returns the validated chapter list (possibly empty), or
// nullopt when duration is missing. strict=false sorts by start_time.
std::optional<Value> extract_chapters_helper(
    const std::vector<std::pair<std::optional<double>, std::string>>& chapter_list,
    const std::optional<double>& duration, bool strict = true, WarnFn warn = nullptr);
// Python: _extract_chapters_from_description.
std::optional<Value> extract_chapters_from_description(const std::string& description,
                                                        const std::optional<double>& duration,
                                                        WarnFn warn = nullptr);

// ---- JSON (_parse_json / _search_json / _search_nextjs_data) ----

std::optional<Value> parse_json_ie(const std::string& json_string,
                                   const std::optional<std::string>& video_id = std::nullopt,
                                   const JsonTransform& transform = nullptr,
                                   bool fatal = true,
                                   const std::string& errnote = "",
                                   bool ignore_extra = false,
                                   WarnFn warn = nullptr);
Value search_json(const std::string& start_pattern,
                  const std::optional<std::string>& text, const std::string& name,
                  const std::optional<std::string>& video_id,
                  const std::string& end_pattern = "",
                  const std::string& contains_pattern = R"({(?s:.+)})",
                  bool fatal = true, const std::optional<Value>& def = std::nullopt,
                  const JsonTransform& transform = nullptr, WarnFn warn = nullptr);
Value search_nextjs_data(const std::string& webpage,
                         const std::optional<std::string>& video_id,
                         bool fatal = true, const std::optional<Value>& def = std::nullopt,
                         WarnFn warn = nullptr);

}  // namespace ytdlp
