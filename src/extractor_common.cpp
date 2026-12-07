// Port of the pure helpers of yt_dlp/extractor/common.py.
// See extractor_common.hpp for the deliberate differences.
#include "extractor_common.hpp"

#include <algorithm>
#include <cctype>
#include <set>

#include "pp_metadataparser.hpp"
#include "utils_errors.hpp"
#include "utils_html.hpp"
#include "utils_parse.hpp"
#include "utils_url.hpp"

namespace ytdlp {
namespace {

// Run the first pattern that matches; fills the smatch and returns the
// PyRegex used (for group names), or nullptr when nothing matched.
const PyRegex* find_match(const std::vector<std::string>& patterns,
                          const std::string& text, std::smatch& m,
                          const SearchOpts& opts) {
    std::string prefix;
    if (opts.icase) prefix += "(?i)";
    if (opts.dotall) prefix += "(?s)";
    for (const std::string& pat : patterns) {
        PyRegex re(prefix + pat);
        if (re.search_match(text, m)) {
            // Keep the regex alive for group-name lookup via a static
            // thread-local slot: the caller uses names immediately.
            static thread_local PyRegex last("");
            last = re;
            return &last;
        }
    }
    return nullptr;
}

// First non-null group of a match (Python: next(g for g in groups()
// if g is not None)); nullopt when every group is None.
std::optional<std::string> first_group(const std::smatch& m) {
    for (size_t i = 1; i < m.size(); ++i) {
        if (m[i].matched) return m[i].str();
    }
    return std::nullopt;
}

std::optional<Value> search_impl(const std::vector<std::string>& patterns,
                                 const std::optional<std::string>& text,
                                 const std::string& name, const SearchOpts& opts,
                                 const std::function<std::optional<Value>(const PyRegex&,
                                                                          const std::smatch&)>& pick) {
    std::smatch m;
    const PyRegex* re = nullptr;
    if (text) re = find_match(patterns, *text, m, opts);
    if (re) {
        if (auto v = pick(*re, m)) return v;
        // A match with no usable group is still a match in Python
        // (group() would return None); fall through to default/fatal.
    }
    if (opts.default_value) return *opts.default_value;
    if (opts.fatal) throw RegexNotFoundError("Unable to extract " + name);
    if (opts.warn) opts.warn("unable to extract " + name);
    return std::nullopt;
}

std::string lower_str(const std::string& s) {
    std::string out = s;
    for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

bool opt_str_eq(const Value& v, const std::string& want) {
    return v.is_string() && lower_str(v.as_string()) == lower_str(want);
}

// Case-insensitive substring search; npos when not found.
size_t find_ci(const std::string& haystack, const std::string& needle, size_t from = 0) {
    if (needle.empty() || haystack.size() < needle.size()) return std::string::npos;
    for (size_t i = from; i + needle.size() <= haystack.size(); ++i) {
        bool ok = true;
        for (size_t j = 0; j < needle.size(); ++j) {
            if (std::tolower(static_cast<unsigned char>(haystack[i + j])) !=
                std::tolower(static_cast<unsigned char>(needle[j]))) { ok = false; break; }
        }
        if (ok) return i;
    }
    return std::string::npos;
}

}  // namespace

// ---- Result builders ----

Value url_result(const std::string& url, const std::optional<std::string>& ie_key,
                 const std::optional<std::string>& video_id,
                 const std::optional<std::string>& video_title, bool url_transparent,
                 const Value& extra) {
    Value out = extra.deep_copy();
    std::string final_url = url;
    if (ie_key) {
        out.set("ie_key", Value(*ie_key));
        if (*ie_key == "Generic") {
            // Silence fallback warning if this is an intentional generic result.
            final_url = smuggle_url(url, Value::object({{"to_generic", Value(true)}}));
        }
    }
    if (video_id) out.set("id", Value(*video_id));
    if (video_title) out.set("title", Value(*video_title));
    out.set("_type", Value(url_transparent ? "url_transparent" : "url"));
    out.set("url", Value(final_url));
    return out;
}

Value playlist_result(const Value& entries, const std::optional<std::string>& playlist_id,
                      const std::optional<std::string>& playlist_title,
                      const std::optional<std::string>& playlist_description,
                      bool multi_video, const Value& extra) {
    Value out = extra.deep_copy();
    if (playlist_id) out.set("id", Value(*playlist_id));
    if (playlist_title) out.set("title", Value(*playlist_title));
    if (playlist_description) out.set("description", Value(*playlist_description));
    out.set("_type", Value(multi_video ? "multi_video" : "playlist"));
    out.set("entries", entries.deep_copy());
    return out;
}

Value playlist_from_matches(const std::vector<std::string>& matches,
                            const std::optional<std::string>& playlist_id,
                            const std::optional<std::string>& playlist_title,
                            const std::optional<std::string>& ie_key,
                            const Value& video_kwargs, const Value& extra) {
    std::set<std::string> seen;
    Value::Array entries;
    for (const std::string& m : matches) {
        if (!seen.insert(m).second) continue;  // orderedSet
        // Python: url_result(m, ie, **video_kwargs); url_transparent is a
        // keyword-only arg of url_result, not a plain extra field.
        bool transparent = false;
        Value kwargs = video_kwargs.deep_copy();
        if (kwargs.is_object()) {
            if (const Value* t = kwargs.find("url_transparent")) {
                if (t->is_bool()) transparent = t->as_bool();
                kwargs.erase("url_transparent");
            }
        }
        entries.push_back(url_result(m, ie_key, std::nullopt, std::nullopt, transparent, kwargs));
    }
    return playlist_result(Value(std::move(entries)), playlist_id, playlist_title,
                           std::nullopt, false, extra);
}

// ---- Regex search ----

std::optional<Value> search_regex(const std::vector<std::string>& patterns,
                                  const std::optional<std::string>& text,
                                  const std::string& name, const SearchOpts& opts) {
    return search_impl(patterns, text, name, opts,
                       [](const PyRegex&, const std::smatch& m) -> std::optional<Value> {
                           if (auto g = first_group(m)) return Value(*g);
                           return std::nullopt;
                       });
}

std::optional<Value> search_regex_group(const std::vector<std::string>& patterns,
                                        const std::optional<std::string>& text,
                                        const std::string& name, const std::string& group,
                                        const SearchOpts& opts) {
    return search_impl(patterns, text, name, opts,
                       [&](const PyRegex& re, const std::smatch& m) -> std::optional<Value> {
                           auto idx = re.group_index(group);
                           if (!idx) return std::nullopt;  // unknown group name
                           if (*idx < m.size() && m[*idx].matched) return Value(m[*idx].str());
                           return Value();  // group did not participate -> None
                       });
}

std::optional<Value> search_regex_group(const std::vector<std::string>& patterns,
                                        const std::optional<std::string>& text,
                                        const std::string& name, int group,
                                        const SearchOpts& opts) {
    return search_impl(patterns, text, name, opts,
                       [&](const PyRegex&, const std::smatch& m) -> std::optional<Value> {
                           size_t idx = static_cast<size_t>(group);
                           if (idx < m.size() && m[idx].matched) return Value(m[idx].str());
                           if (idx < m.size()) return Value();
                           return std::nullopt;
                       });
}

std::optional<Value> search_regex_groups(const std::vector<std::string>& patterns,
                                         const std::optional<std::string>& text,
                                         const std::string& name,
                                         const std::vector<std::string>& groups,
                                         const SearchOpts& opts) {
    return search_impl(patterns, text, name, opts,
                       [&](const PyRegex& re, const std::smatch& m) -> std::optional<Value> {
                           Value::Array out;
                           for (const std::string& g : groups) {
                               auto idx = re.group_index(g);
                               if (!idx) {
                                   out.push_back(Value());
                                   continue;
                               }
                               out.push_back(*idx < m.size() && m[*idx].matched
                                                 ? Value(m[*idx].str())
                                                 : Value());
                           }
                           return Value(std::move(out));
                       });
}

static std::optional<Value> clean_result(const std::optional<Value>& v) {
    if (!v) return std::nullopt;
    if (v->is_string()) {
        auto c = clean_html(v->as_string());
        return c ? Value(*c) : Value();
    }
    if (v->is_array()) {
        Value::Array out;
        for (const Value& item : v->as_array()) {
            if (item.is_string()) {
                auto c = clean_html(item.as_string());
                out.push_back(c ? Value(*c) : Value());
            } else {
                out.push_back(item);
            }
        }
        return Value(std::move(out));
    }
    return v;
}

std::optional<Value> html_search_regex(const std::vector<std::string>& patterns,
                                       const std::optional<std::string>& text,
                                       const std::string& name, const SearchOpts& opts) {
    return clean_result(search_regex(patterns, text, name, opts));
}

std::optional<Value> html_search_regex_group(const std::vector<std::string>& patterns,
                                             const std::optional<std::string>& text,
                                             const std::string& name,
                                             const std::string& group, const SearchOpts& opts) {
    return clean_result(search_regex_group(patterns, text, name, group, opts));
}

std::optional<Value> html_search_regex_groups(const std::vector<std::string>& patterns,
                                              const std::optional<std::string>& text,
                                              const std::string& name,
                                              const std::vector<std::string>& groups,
                                              const SearchOpts& opts) {
    return clean_result(search_regex_groups(patterns, text, name, groups, opts));
}

// ---- OpenGraph / meta helpers ----

std::vector<std::string> og_regexes(const std::string& prop) {
    // Python content_re, with the trailing (?=\s|/?>) lookahead dropped:
    // the value character class already excludes every terminator, so a
    // greedy match is equivalent (see header).
    std::string content_re =
        R"RE(content=(?:"([^"]+?)"|'([^']+?)'|\s*([^\s"'=<>\`]+)))RE";
    std::string property_re = "(?:name|property)=(?:'og(?:&#x3A;|[:-])" + py_re_escape(prop) +
                              "'|\"og(?:&#x3A;|[:-])" + py_re_escape(prop) +
                              "\"|\\s*og(?:&#x3A;|[:-])" + py_re_escape(prop) + "\\b)";
    std::string tmpl = "<meta[^>]+?%s[^>]+?%s";
    auto fill = [&](const std::string& a, const std::string& b) {
        std::string out = tmpl;
        size_t pos = out.find("%s");
        out.replace(pos, 2, a);
        pos = out.find("%s");
        out.replace(pos, 2, b);
        return out;
    };
    return {fill(property_re, content_re), fill(content_re, property_re)};
}

std::optional<std::string> og_search_property(const std::vector<std::string>& props,
                                              const std::string& html,
                                              const std::optional<std::string>& name,
                                              const SearchOpts& opts) {
    std::vector<std::string> patterns;
    for (const std::string& p : props) {
        auto rs = og_regexes(p);
        patterns.insert(patterns.end(), rs.begin(), rs.end());
    }
    std::string display = name ? *name : "OpenGraph " + (props.empty() ? std::string() : props[0]);
    SearchOpts o = opts;
    o.dotall = true;
    auto res = search_regex(patterns, html, display, o);
    if (!res || !res->is_string()) return std::nullopt;
    return unescape_html(res->as_string());
}

std::optional<std::string> og_search_thumbnail(const std::string& html, const SearchOpts& opts) {
    SearchOpts o = opts;
    o.fatal = false;
    return og_search_property({"image"}, html, "thumbnail URL", o);
}

std::optional<std::string> og_search_description(const std::string& html, const SearchOpts& opts) {
    SearchOpts o = opts;
    o.fatal = false;
    return og_search_property({"description"}, html, std::nullopt, o);
}

std::optional<std::string> og_search_title(const std::string& html, const SearchOpts& opts) {
    SearchOpts o = opts;
    o.fatal = false;
    return og_search_property({"title"}, html, std::nullopt, o);
}

std::optional<std::string> og_search_video_url(const std::string& html, const std::string& name,
                                               bool secure, const SearchOpts& opts) {
    std::vector<std::string> patterns;
    if (secure) {
        auto rs = og_regexes("video:secure_url");
        patterns.insert(patterns.end(), rs.begin(), rs.end());
    }
    for (const char* p : {"video", "video:url"}) {
        auto rs = og_regexes(p);
        patterns.insert(patterns.end(), rs.begin(), rs.end());
    }
    auto res = html_search_regex(patterns, html, name, opts);
    if (!res || !res->is_string()) return std::nullopt;
    return res->as_string();
}

std::optional<std::string> og_search_url(const std::string& html, const SearchOpts& opts) {
    return og_search_property({"url"}, html, std::nullopt, opts);
}

std::optional<std::string> html_extract_title(const std::string& html, const std::string& name,
                                              const SearchOpts& opts) {
    SearchOpts o = opts;
    o.fatal = false;
    auto res = html_search_regex({R"((?s)<title\b[^>]*>([^<]+)</title>)"}, html, name, o);
    if (!res || !res->is_string()) return std::nullopt;
    return res->as_string();
}

std::optional<std::string> html_search_meta(const std::vector<std::string>& names,
                                            const std::string& html,
                                            const std::optional<std::string>& display_name,
                                            const SearchOpts& opts) {
    // Tag scan (see header): <meta ...> up to the first '>', attributes
    // via extract_attributes, first name in list order wins.
    for (const std::string& want : names) {
        size_t pos = 0;
        while (true) {
            size_t start = find_ci(html, "<meta", pos);
            if (start == std::string::npos) break;
            size_t gt = html.find('>', start);
            if (gt == std::string::npos) break;
            std::string tag = html.substr(start, gt - start + 1);
            pos = gt + 1;
            Value attrs = extract_attributes(tag);
            static const char* kKeys[] = {"itemprop", "name", "property", "id", "http-equiv"};
            bool hit = false;
            for (const char* k : kKeys) {
                const Value* v = attrs.find(k);
                if (v && opt_str_eq(*v, want)) { hit = true; break; }
            }
            if (!hit) continue;
            const Value* content = attrs.find("content");
            if (!content || !content->is_string()) continue;
            auto cleaned = clean_html(content->as_string());
            if (cleaned) return cleaned;
            return std::nullopt;
        }
    }
    SearchOpts o = opts;
    std::string display = display_name ? *display_name : (names.empty() ? std::string() : names[0]);
    if (o.default_value && o.default_value->is_string()) return o.default_value->as_string();
    if (o.default_value) return std::nullopt;
    if (o.fatal) throw RegexNotFoundError("Unable to extract " + display);
    if (o.warn) o.warn("unable to extract " + display);
    return std::nullopt;
}

std::optional<std::string> dc_search_uploader(const std::string& html) {
    SearchOpts o;
    o.fatal = false;
    return html_search_meta({"dc.creator"}, html, "uploader", o);
}

std::optional<int> rta_search(const std::string& html) {
    // See http://www.rtalabel.org/index.php?content=howtofaq#single
    {
        std::smatch m;
        PyRegex re(R"((?i)<meta\s+name="rating"\s+content="RTA-5042-1996-1400-1577-RTA")");
        if (re.search_match(html, m)) return 18;
    }
    static const char* kMarkers[] = {
        R"(Proudly Labeled <a href="http://www\.rtalabel\.org/" title="Restricted to Adults">RTA</a>)",
        R"(>[^<]*you acknowledge you are at least (\d+) years old)",
        R"(>\s*(?:18\s+U(?:\.S\.C\.|SC)\s+)?(?:§+\s*)?2257\b)",
    };
    std::optional<int> age_limit;
    for (const char* pat : kMarkers) {
        std::smatch m;
        PyRegex re(pat);
        if (!re.search_match(html, m)) continue;
        int age = 18;
        if (m.size() > 1 && m[1].matched) {
            try { age = std::stoi(m[1].str()); } catch (...) { age = 18; }
        }
        age_limit = std::max(age_limit.value_or(0), age);
    }
    return age_limit;
}

std::optional<int> media_rating_search(const std::string& html) {
    SearchOpts o;
    o.fatal = false;
    auto rating = html_search_meta({"rating"}, html, std::nullopt, o);
    if (!rating) return std::nullopt;
    static const std::pair<const char*, int> kTable[] = {
        {"safe for kids", 0}, {"general", 8}, {"14 years", 14}, {"mature", 17}, {"restricted", 19},
    };
    std::string low = lower_str(*rating);
    for (const auto& kv : kTable) {
        if (low == kv.first) return kv.second;
    }
    return std::nullopt;
}

std::optional<int> family_friendly_search(const std::string& html) {
    SearchOpts o;
    o.default_value = Value();
    auto ff = html_search_meta({"isFamilyFriendly"}, html, std::nullopt, o);
    if (!ff) return std::nullopt;
    static const std::pair<const char*, int> kTable[] = {
        {"1", 0}, {"true", 0}, {"0", 18}, {"false", 18},
    };
    std::string low = lower_str(*ff);
    for (const auto& kv : kTable) {
        if (low == kv.first) return kv.second;
    }
    return std::nullopt;
}

std::optional<std::string> twitter_search_player(const std::string& html) {
    SearchOpts o;
    o.fatal = false;
    return html_search_meta({"twitter:player"}, html, "twitter card player", o);
}

// ---- HTML forms ----

static std::string strip_html_comments(const std::string& html) {
    // Python: re.sub(r'<!--(?:(?!<!--).)*-->', '', html) -- the body
    // cannot contain '<!--'; a nested '<!--' restarts the match.
    std::string out;
    size_t pos = 0;
    while (pos < html.size()) {
        size_t start = html.find("<!--", pos);
        if (start == std::string::npos) { out += html.substr(pos); break; }
        out += html.substr(pos, start - pos);
        size_t end = html.find("-->", start + 4);
        size_t nested = html.find("<!--", start + 4);
        if (end == std::string::npos) break;  // unterminated: drop the rest
        if (nested != std::string::npos && nested < end) {
            // The regex would fail here and re-search from the nested start.
            pos = nested;
            continue;
        }
        pos = end + 3;
    }
    return out;
}

Value hidden_inputs(const std::string& html) {
    std::string cleaned = strip_html_comments(html);
    Value::Object out;
    std::smatch m;
    PyRegex re(R"((?i)(<input[^>]+>))");
    std::string rest = cleaned;
    while (re.search_match(rest, m)) {
        std::string tag = m[1].str();
        size_t adv = static_cast<size_t>(m.position()) + m.length();
        rest = rest.substr(adv);
        Value attrs = extract_attributes(tag);
        const Value* type = attrs.find("type");
        std::string t = (type && type->is_string()) ? type->as_string() : "";
        if (t != "hidden" && t != "submit") continue;
        const Value* name_v = attrs.find("name");
        if (!name_v || !name_v->is_string()) name_v = attrs.find("id");
        const Value* value = attrs.find("value");
        if (!name_v || !name_v->is_string() || !value || !value->is_string()) continue;
        out.push_back({name_v->as_string(), Value(value->as_string())});
    }
    return Value(std::move(out));
}

Value form_hidden_inputs(const std::string& form_id, const std::string& html) {
    std::string pat = "(?is)<form[^>]+?id=([\"'])" + py_re_escape(form_id) +
                      "\\1[^>]*>(?P<form>.+?)</form>";
    auto form = search_regex_group({pat}, html, form_id + " form", "form", SearchOpts{});
    if (!form || !form->is_string()) return Value::object({});
    return hidden_inputs(form->as_string());
}

// ---- Formats ----

void remove_duplicate_formats(Value& formats) {
    if (!formats.is_array()) return;
    std::set<std::string> seen_urls;
    std::set<std::string> seen_fragment_keys;
    Value::Array unique;
    for (const Value& f : formats.as_array()) {
        if (!f.is_object()) { unique.push_back(f); continue; }
        const Value* fragments = f.find("fragments");
        if (fragments && fragments->is_array() && !fragments->as_array().empty()) {
            std::vector<std::string> keys;
            for (const Value& frag : fragments->as_array()) {
                std::string frag_url;
                const Value* u = frag.find("url");
                if (u && u->is_string()) frag_url = u->as_string();
                else {
                    const Value* base = f.find("fragment_base_url");
                    const Value* path = frag.find("path");
                    if (base && base->is_string() && path && path->is_string()) {
                        auto joined = urljoin(base->as_string(), path->as_string());
                        frag_url = joined ? *joined : "";
                    }
                }
                std::string br;
                const Value* byte_range = frag.find("byte_range");
                if (byte_range && byte_range->is_object()) {
                    const Value* s = byte_range->find("start");
                    const Value* e = byte_range->find("end");
                    br = (s ? s->dump() : "null") + "," + (e ? e->dump() : "null");
                }
                keys.push_back(frag_url + "|" + br);
            }
            std::sort(keys.begin(), keys.end());
            std::string key;
            for (const std::string& k : keys) { key += k; key += '\x1f'; }
            if (seen_fragment_keys.insert(key).second) unique.push_back(f);
        } else if (fragments && !fragments->is_null() && !fragments->is_array()) {
            // Not a list: Python keeps it when callable; no callables exist
            // in the C++ data model, so keep it (conservative).
            unique.push_back(f);
        } else {
            const Value* url = f.find("url");
            std::string u = (url && url->is_string()) ? url->as_string() : "";
            if (seen_urls.insert(u).second) unique.push_back(f);
        }
    }
    formats = Value(std::move(unique));
}

// ---- URLs / IDs / titles ----

std::string proto_relative_url(const std::string& url, const std::string& scheme) {
    std::string s = scheme;
    if (!s.empty() && s.back() == ':') s.pop_back();
    auto out = sanitize_url(url, s);
    return out ? *out : url;
}

std::string generic_id(const std::string& url) {
    std::string u = url;
    while (!u.empty() && u.back() == '/') u.pop_back();
    size_t slash = u.rfind('/');
    std::string last = slash == std::string::npos ? u : u.substr(slash + 1);
    size_t dot = last.rfind('.');
    if (dot != std::string::npos) last = last.substr(0, dot);
    return url_unquote(last);
}

std::optional<std::string> generic_title(const std::string& url, const std::string& webpage,
                                         const std::optional<std::string>& def) {
    if (auto t = og_search_title(webpage)) return t;
    if (auto t = html_extract_title(webpage)) return t;
    auto base = url_basename(url);
    {
        std::string stem = base;
        size_t dot = stem.rfind('.');
        if (dot != std::string::npos) stem = stem.substr(0, dot);
        std::string title = url_unquote(stem);
        if (!title.empty()) return title;
    }
    return def;
}

// ---- Coercion ----

std::optional<long long> ie_int(const Value& v, const std::string& name, bool fatal,
                                WarnFn warn, double scale, std::optional<long long> def) {
    auto res = int_or_none(v, scale, def);
    if (res) return res;
    std::string msg = "Failed to extract " + name + ": Could not parse value " + v.dump();
    if (fatal) throw ExtractorError(msg);
    if (warn) warn(msg);
    return std::nullopt;
}

std::optional<double> ie_float(const Value& v, const std::string& name, bool fatal,
                               WarnFn warn, double scale, double invscale,
                               std::optional<double> def) {
    auto res = float_or_none(v, scale, invscale, def);
    if (res) return res;
    std::string msg = "Failed to extract " + name + ": Could not parse value " + v.dump();
    if (fatal) throw ExtractorError(msg);
    if (warn) warn(msg);
    return std::nullopt;
}

// ---- Subtitles ----

Value merge_subtitle_items(const Value& list1, const Value& list2) {
    std::set<std::string> seen;
    Value::Array out;
    auto add = [&](const Value& item) {
        std::string key;
        if (item.is_object()) {
            const Value* u = item.find("url");
            const Value* d = item.find("data");
            key = (u ? u->dump() : "null") + "\x1f" + (d ? d->dump() : "null");
        }
        if (seen.insert(key).second) out.push_back(item);
    };
    if (list1.is_array()) for (const Value& item : list1.as_array()) add(item);
    if (list2.is_array()) for (const Value& item : list2.as_array()) add(item);
    return Value(std::move(out));
}

Value merge_subtitles(const std::vector<Value>& dicts, const Value& target) {
    Value out = target.deep_copy();
    for (const Value& d : dicts) {
        if (!d.is_object()) continue;
        for (const auto& kv : d.as_object()) {
            const Value* cur = out.find(kv.first);
            Value merged = merge_subtitle_items(cur ? *cur : Value::array({}), kv.second);
            out.set(kv.first, std::move(merged));
        }
    }
    return out;
}

// ---- Availability ----

std::optional<std::string> availability(const std::optional<bool>& is_private,
                                        const std::optional<bool>& needs_premium,
                                        const std::optional<bool>& needs_subscription,
                                        const std::optional<bool>& needs_auth,
                                        const std::optional<bool>& is_unlisted) {
    bool all_known = is_private && needs_premium && needs_subscription && needs_auth && is_unlisted;
    if (is_private && *is_private) return "private";
    if (needs_premium && *needs_premium) return "premium_only";
    if (needs_subscription && *needs_subscription) return "subscriber_only";
    if (needs_auth && *needs_auth) return "needs_auth";
    if (is_unlisted && *is_unlisted) return "unlisted";
    if (all_known) return "public";
    return std::nullopt;
}

// ---- Chapters ----

std::optional<Value> extract_chapters_helper(
    const std::vector<std::pair<std::optional<double>, std::string>>& chapter_list,
    const std::optional<double>& duration, bool strict, WarnFn warn) {
    if (!duration) return std::nullopt;
    std::vector<std::pair<std::optional<double>, std::string>> list = chapter_list;
    if (!strict) {
        std::sort(list.begin(), list.end(), [](const auto& a, const auto& b) {
            return a.first.value_or(0) < b.first.value_or(0);
        });
    }
    struct Chapter { double start; std::string title; };
    std::vector<Chapter> chapters = {{0, ""}};
    for (size_t idx = 0; idx < list.size(); ++idx) {
        const auto& [start, title] = list[idx];
        if (!start) {
            if (warn) warn("Incomplete chapter " + std::to_string(idx));
        } else if (chapters.back().start <= *start && *start <= *duration) {
            chapters.push_back({*start, title});
        } else {
            bool dup = false;
            for (const auto& c : chapters) {
                if (c.start == *start && c.title == title) { dup = true; break; }
            }
            if (!dup && warn) {
                std::string issue = *start > *duration
                    ? std::to_string(*start) + " > " + std::to_string(*duration)
                    : std::to_string(*start) + " < " + std::to_string(chapters.back().start);
                warn("Invalid start time (" + issue + ") for chapter \"" + title + "\"");
            }
        }
    }
    Value::Array out;
    for (size_t i = 1; i < chapters.size(); ++i) {
        out.push_back(Value::object({{"start_time", Value(chapters[i].start)},
                                     {"title", Value(chapters[i].title)}}));
    }
    return Value(std::move(out));
}

std::optional<Value> extract_chapters_from_description(const std::string& description,
                                                       const std::optional<double>& duration,
                                                       WarnFn warn) {
    if (!duration) return std::nullopt;
    const std::string dur_re = R"((?:\d+:)?\d{1,2}:\d{2})";
    // (?m) is emulated by matching line by line (see header).
    auto find_all = [&](const std::string& pat, bool duration_first) {
        std::vector<std::pair<std::optional<double>, std::string>> found;
        PyRegex re(pat);
        size_t pos = 0;
        while (pos <= description.size()) {
            size_t eol = description.find('\n', pos);
            std::string line = description.substr(pos, eol == std::string::npos
                                                           ? std::string::npos
                                                           : eol - pos);
            std::smatch m;
            // regex_match anchors the whole line, like ^...$ with (?m).
            if (re.match(line, m) && m.size() > 2) {
                std::string d = duration_first ? m[1].str() : m[2].str();
                std::string t = duration_first ? m[2].str() : m[1].str();
                auto secs = parse_duration(d);
                found.push_back({secs, t});
            }
            if (eol == std::string::npos) break;
            pos = eol + 1;
        }
        return found;
    };
    std::string pat1 = "^\\s*(" + dur_re + ")\\b\\W*\\s(.+?)\\s*$";
    std::string pat2 = "^\\s*(.+?)\\b\\W*\\s(" + dur_re + ")\\s*$";
    auto r1 = extract_chapters_helper(find_all(pat1, true), duration, false, warn);
    if (r1 && r1->is_array() && !r1->as_array().empty()) return r1;
    auto r2 = extract_chapters_helper(find_all(pat2, false), duration, false, warn);
    if (r2 && r2->is_array() && !r2->as_array().empty()) return r2;
    return r1 ? r1 : r2;
}

// ---- JSON ----

std::optional<Value> parse_json_ie(const std::string& json_string,
                                   const std::optional<std::string>& video_id,
                                   const JsonTransform& transform, bool fatal,
                                   const std::string& errnote, bool ignore_extra,
                                   WarnFn warn) {
    std::string src = transform ? transform(json_string) : json_string;
    auto fail = [&](const std::string& why) -> std::optional<Value> {
        std::string msg = errnote.empty() ? "Failed to parse JSON" : errnote;
        if (video_id) msg += " (" + *video_id + ")";
        msg += ": " + why;
        if (fatal) throw ExtractorError(msg);
        if (warn) warn(msg);
        return std::nullopt;
    };
    try {
        return parse_json(src);
    } catch (const std::exception& e) {
        if (!ignore_extra) return fail(e.what());
        // ignore_extra (Python: raw_decode, first JSON value only):
        // truncate at the end of the first balanced value, then retry.
        size_t start = src.find_first_not_of(" \t\r\n");
        if (start != std::string::npos && (src[start] == '{' || src[start] == '[')) {
            char open = src[start];
            char close = open == '{' ? '}' : ']';
            int depth = 0;
            bool in_str = false;
            bool esc = false;
            for (size_t i = start; i < src.size(); ++i) {
                char c = src[i];
                if (in_str) {
                    if (esc) esc = false;
                    else if (c == '\\') esc = true;
                    else if (c == '"') in_str = false;
                    continue;
                }
                if (c == '"') in_str = true;
                else if (c == open) ++depth;
                else if (c == close && --depth == 0) {
                    try {
                        return parse_json(src.substr(0, i + 1));
                    } catch (const std::exception&) {
                        break;
                    }
                }
            }
        }
        // Legacy fallback: retry with the text truncated at the last '}'.
        size_t last = src.rfind('}');
        if (last != std::string::npos && last + 1 < src.size()) {
            try {
                return parse_json(src.substr(0, last + 1));
            } catch (const std::exception&) {
                // fall through to the failure path
            }
        }
        return fail(e.what());
    }
}

Value search_json(const std::string& start_pattern, const std::optional<std::string>& text,
                  const std::string& name, const std::optional<std::string>& video_id,
                  const std::string& end_pattern, const std::string& contains_pattern,
                  bool fatal, const std::optional<Value>& def,
                  const JsonTransform& transform, WarnFn warn) {
    bool has_default = def.has_value();
    Value default_value = has_default ? *def : Value::object({});
    bool use_fatal = has_default ? false : fatal;
    std::string pat = "(?:" + start_pattern + ")\\s*(?P<json>" + contains_pattern +
                      ")\\s*(?:" + end_pattern + ")";
    SearchOpts o;
    o.fatal = use_fatal;
    o.warn = warn;
    if (has_default) o.default_value = Value();
    auto json_string = search_regex_group({pat}, text, name, "json", o);
    if (!json_string || !json_string->is_string() || json_string->as_string().empty()) {
        return default_value;
    }
    auto parsed = parse_json_ie(json_string->as_string(), video_id, transform,
                                /*fatal=*/false, "", true, /*warn=*/nullptr);
    if (!parsed) {
        if (use_fatal) {
            throw ExtractorError("Unable to extract " + name + " - Failed to parse JSON");
        }
        if (!has_default && warn) warn("Unable to extract " + name + " - Failed to parse JSON");
        return default_value;
    }
    return *parsed;
}

Value search_nextjs_data(const std::string& webpage,
                         const std::optional<std::string>& video_id,
                         bool fatal, const std::optional<Value>& def, WarnFn warn) {
    std::optional<Value> d = def;
    if (d && d->is_string() && d->as_string() == "{}") {
        if (warn) warn("using `default='{}'` is deprecated, use `default={}` instead");
        d = Value::object({});
    }
    return search_json(R"(<script[^>]+id=[\'"]__NEXT_DATA__[\'"][^>]*>)", webpage,
                       "next.js data", video_id, "</script>", R"({(?s:.+)})", fatal, d, nullptr, warn);
}

}  // namespace ytdlp
