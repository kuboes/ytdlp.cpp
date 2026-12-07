#include "extractor_net.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <set>

#include "devalue.hpp"
#include "downloader_hls.hpp"
#include "extractor_common.hpp"
#include "pp_metadataparser.hpp"  // PyRegex
#include "traversal.hpp"
#include "utils_html.hpp"
#include "utils_misc.hpp"
#include "utils_parse.hpp"
#include "utils_str.hpp"
#include "utils_url.hpp"

namespace ytdlp {
namespace {

void warn_or_drop(const WarnFn2& warn, const std::string& msg) {
    if (warn) warn(msg);
}

std::string lower_ascii(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

bool starts_with(const std::string& s, const std::string& p) {
    return s.size() >= p.size() && s.compare(0, p.size(), p) == 0;
}

// Python json.dumps of a parsed value, for the Nuxt arg substitution.
std::string json_dumps(const Value& v) {
    if (v.is_null()) return "null";
    if (v.is_bool()) return v.as_bool() ? "true" : "false";
    if (v.is_number()) {
        double d = v.as_number();
        if (d == std::floor(d) && std::abs(d) < 9e15) {
            return std::to_string(static_cast<long long>(d));
        }
        char buf[40];
        std::snprintf(buf, sizeof(buf), "%.17g", d);
        return buf;
    }
    if (v.is_string()) return json_escape(v.as_string());
    if (v.is_array()) {
        std::string out = "[";
        bool first = true;
        for (const auto& item : v.as_array()) {
            if (!first) out += ",";
            first = false;
            out += json_dumps(item);
        }
        return out + "]";
    }
    std::string out = "{";
    bool first = true;
    for (const auto& [k, item] : v.as_object()) {
        if (!first) out += ",";
        first = false;
        out += json_escape(k) + ":" + json_dumps(item);
    }
    return out + "}";
}

}  // namespace

// All re.findall matches of a pattern: repeated search_match on the
// remainder, like Python's findall (non-overlapping, left to right).
// Groups are copied to std::string: std::smatch only holds iterators into
// the searched string, so returning it would dangle.
std::vector<std::vector<std::string>> findall_regex(const std::string& pattern, const std::string& text) {
    std::vector<std::vector<std::string>> out;
    PyRegex rx(pattern);
    std::string rest = text;
    while (!rest.empty()) {
        std::smatch m;
        if (!rx.search_match(rest, m)) break;
        std::vector<std::string> groups;
        for (size_t i = 0; i < m.size(); ++i) groups.push_back(m[i].str());
        out.push_back(std::move(groups));
        size_t adv = static_cast<size_t>(m.position()) + m.length();
        if (adv == 0) break;  // empty match: avoid an infinite loop
        rest = rest.substr(adv);
    }
    return out;
}


// ---- fetching ----

std::optional<FetchResult> request_webpage(
    const WebpageFetcher& fetch, const std::string& url,
    const std::optional<std::string>& video_id,
    const std::optional<std::string>& errnote, bool fatal,
    const std::optional<std::string>& data,
    const std::map<std::string, std::string>& headers,
    const std::map<std::string, std::string>& query) {
    if (!fetch) {
        if (fatal) throw ExtractorError(errnote.value_or("Unable to download webpage"), false, "", video_id);
        return std::nullopt;
    }
    FetchRequest req{url, video_id, data, headers, query};
    auto res = fetch(req);
    if (!res) {
        if (fatal) {
            throw ExtractorError(errnote.value_or("Unable to download webpage"), false, "", video_id);
        }
        return std::nullopt;
    }
    return res;
}

std::optional<std::string> download_webpage(
    const WebpageFetcher& fetch, const std::string& url,
    const std::optional<std::string>& video_id,
    const std::optional<std::string>& errnote, bool fatal,
    const std::optional<std::string>& data,
    const std::map<std::string, std::string>& headers,
    const std::map<std::string, std::string>& query) {
    auto res = request_webpage(fetch, url, video_id, errnote, fatal, data, headers, query);
    if (!res) return std::nullopt;
    return res->content;
}

std::optional<Value> download_json(
    const WebpageFetcher& fetch, const std::string& url,
    const std::optional<std::string>& video_id,
    const std::optional<std::string>& errnote, bool fatal,
    const std::optional<std::string>& data,
    const std::map<std::string, std::string>& headers,
    const std::map<std::string, std::string>& query,
    const std::function<std::string(const std::string&)>& transform, WarnFn2 warn) {
    auto content = download_webpage(fetch, url, video_id, errnote, fatal, data, headers, query);
    if (!content) return std::nullopt;
    auto parsed = parse_json_ie(*content, video_id, transform, fatal,
                                errnote.value_or(""), false, warn);
    if (!parsed) return std::nullopt;
    return *parsed;
}

std::optional<std::string> download_xml(
    const WebpageFetcher& fetch, const std::string& url,
    const std::optional<std::string>& video_id,
    const std::optional<std::string>& errnote, bool fatal,
    const std::optional<std::string>& data,
    const std::map<std::string, std::string>& headers,
    const std::map<std::string, std::string>& query) {
    // Python parses with ElementTree here; the C++ port returns the raw
    // text and leaves element lookup to xml_find_text (see header).
    return download_webpage(fetch, url, video_id, errnote, fatal, data, headers, query);
}

std::optional<std::string> xml_find_text(const std::string& xml, const std::string& tag) {
    std::string open = "<" + tag;
    size_t pos = 0;
    while (true) {
        size_t start = xml.find(open, pos);
        if (start == std::string::npos) return std::nullopt;
        size_t after = start + open.size();
        // Tag name must end at whitespace, '>' or '/' (not a longer name).
        if (after < xml.size() && xml[after] != '>' && xml[after] != '/' &&
            !std::isspace(static_cast<unsigned char>(xml[after]))) {
            pos = after;
            continue;
        }
        size_t gt = xml.find('>', start);
        if (gt == std::string::npos) return std::nullopt;
        if (xml[gt - 1] == '/') return std::string("");  // self-closing
        std::string close = "</" + tag + ">";
        size_t end = xml.find(close, gt + 1);
        if (end == std::string::npos) return std::nullopt;
        std::string inner = xml.substr(gt + 1, end - gt - 1);
        // Strip any nested tags (flat config files do not nest, but a
        // nested tag would otherwise leak markup into the text).
        std::string text;
        bool in_tag = false;
        for (char c : inner) {
            if (c == '<') in_tag = true;
            else if (c == '>') in_tag = false;
            else if (!in_tag) text += c;
        }
        size_t b = text.find_first_not_of(" \t\r\n");
        size_t e = text.find_last_not_of(" \t\r\n");
        if (b == std::string::npos) return std::string("");
        return unescape_html(text.substr(b, e - b + 1));
    }
}

bool is_valid_url(const WebpageFetcher& fetch, const std::string& url,
                  const std::optional<std::string>& video_id, const std::string& item,
                  const std::map<std::string, std::string>& headers, ScreenFn screen) {
    std::string u = proto_relative_url(url, "http:");
    if (!starts_with(u, "http://") && !starts_with(u, "https://")) return true;
    try {
        request_webpage(fetch, u, video_id, std::nullopt, true, std::nullopt, headers);
        return true;
    } catch (const ExtractorError& e) {
        if (screen) screen((video_id ? *video_id + ": " : "") + item + " URL is invalid, skipping: " + e.cause);
        return false;
    }
}

// ---- playlist / extractor args ----

bool yes_playlist(const Value& params,
                  const std::optional<std::string>& playlist_id,
                  const std::optional<std::string>& video_id,
                  const Value& smuggled_data,
                  const std::string& playlist_label, const std::string& video_label,
                  ScreenFn screen) {
    if (!playlist_id || !video_id) return !video_id;
    if (smuggled_data.is_object()) {
        const Value* force = smuggled_data.find("force_noplaylist");
        if (force && !force->is_null()) return !force->truthy();
    }
    std::string vid = *video_id == "true" ? "" : " " + *video_id;
    std::string pid = *playlist_id == "true" ? "" : " " + *playlist_id;
    const Value* nopl = params.is_object() ? params.find("noplaylist") : nullptr;
    if (nopl && nopl->truthy()) {
        if (screen) screen("Downloading just the " + video_label + vid + " because of --no-playlist");
        return false;
    }
    if (screen) {
        screen("Downloading " + playlist_label + pid + " - add --no-playlist to download just the " +
               video_label + vid);
    }
    return true;
}

std::vector<std::string> configuration_arg(
    const Value& params, const std::string& key, const std::string& ie_key,
    const std::optional<std::vector<std::string>>& def, bool casesense) {
    // traverse_obj(params, ('extractor_args', ie_key.lower(), key))
    Value val;
    if (params.is_object()) {
        const Value* ea = params.find("extractor_args");
        if (ea && ea->is_object()) {
            const Value* ie = ea->find(lower_ascii(ie_key));
            if (ie && ie->is_object()) {
                const Value* v = ie->find(key);
                if (v) val = *v;
            }
        }
    }
    if (val.is_null()) {
        if (def) return *def;
        return {};
    }
    std::vector<std::string> out;
    if (val.is_array()) {
        for (const auto& item : val.as_array()) {
            if (item.is_string()) out.push_back(casesense ? item.as_string() : lower_ascii(item.as_string()));
        }
    } else if (val.is_string()) {
        out.push_back(casesense ? val.as_string() : lower_ascii(val.as_string()));
    }
    return out;
}

// ---- Next.js / Nuxt ----

Value search_nextjs_v13_data(const std::string& webpage,
                             const std::optional<std::string>& video_id,
                             bool fatal, WarnFn2 warn) {
    Value nextjs_data = Value::object({});
    std::function<void(const Value&)> flatten = [&](const Value& flight_data) {
        if (!flight_data.is_array()) return;
        const auto& a = flight_data.as_array();
        if (a.size() == 4 && a[0].is_string() && a[0].as_string() == "$") {
            const Value& name = a[1];
            const Value& data = a[3];
            if (!data.is_object()) return;
            Value d = data.deep_copy();
            const Value* children = d.find("children");
            Value ch = children ? *children : Value();
            d.erase("children");
            if (!d.as_object().empty() && name.is_string()) {
                PyRegex rx(R"(\$L[0-9a-f]+)");
                std::smatch m;
                if (rx.match(name.as_string(), m)) {
                    nextjs_data.set(name.as_string().substr(2), d);
                }
            }
            flatten(ch);
            return;
        }
        for (const auto& f : a) flatten(f);
    };

    std::string flight_text;
    for (const auto& m : findall_regex(
             R"(<script\b[^>]*>self\.__next_f\.push\((\[.+?\])\)</script>)", webpage)) {
        if (m.size() < 2) continue;
        auto segment = parse_json_ie(m[1], video_id, nullptr, fatal,
                                     fatal ? "" : "", false, warn);
        if (!segment) continue;
        if (!segment->is_array() || segment->as_array().size() != 2) continue;
        const auto& seg = segment->as_array();
        if (!seg[0].is_number() || seg[0].as_number() != 1) continue;
        if (seg[1].is_string()) flight_text += seg[1].as_string();
    }

    size_t pos = 0;
    while (pos < flight_text.size()) {
        size_t nl = flight_text.find('\n', pos);
        std::string line = flight_text.substr(pos, nl == std::string::npos ? std::string::npos : nl - pos);
        pos = nl == std::string::npos ? flight_text.size() : nl + 1;
        size_t b = line.find_first_not_of(" \t\r");
        if (b != std::string::npos) line = line.substr(b);
        size_t colon = line.find(':');
        if (colon == std::string::npos) continue;
        std::string prefix = line.substr(0, colon);
        std::string body = line.substr(colon + 1);
        bool hex_only = !prefix.empty() &&
            std::all_of(prefix.begin(), prefix.end(), [](unsigned char c) {
                return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
            });
        if (!hex_only) continue;
        if (body.size() >= 2 && body.front() == '[' && body.back() == ']') {
            auto parsed = parse_json_ie(body, video_id, nullptr, false, "", false, nullptr);
            if (parsed) flatten(*parsed);
        } else if (body.size() >= 2 && body.front() == '{' && body.back() == '}') {
            auto data = parse_json_ie(body, video_id, nullptr, false, "", false, nullptr);
            if (data) nextjs_data.set(prefix, *data);
        }
    }
    return nextjs_data;
}

Value search_nuxt_data(const std::string& webpage,
                       const std::optional<std::string>& video_id,
                       const std::string& context_name, bool fatal, WarnFn2 warn) {
    // re.escape(context_name)
    std::string rectx = py_re_escape(context_name);
    std::string function_re =
        R"(\(function\((?P<arg_keys>.*?)\){.*?\breturn\s+(?P<js>{.*?})\s*;?\s*}\((?P<arg_vals>.*?)\))";
    SearchOpts o;
    o.fatal = fatal;
    o.warn = warn;
    auto groups = search_regex_groups(
        {R"(<script>\s*window\.)" + rectx + "=" + function_re + R"(\s*\)\s*;?\s*</script>)",
         rectx + R"(\(.*?)" + function_re},
        webpage, context_name, {"js", "arg_keys", "arg_vals"}, o);
    if (!groups || !groups->is_array() || groups->as_array().size() != 3) return Value::object({});
    const auto& g = groups->as_array();
    if (g[0].is_null()) return Value::object({});
    std::string js = g[0].as_string();
    std::string arg_keys = g[1].is_string() ? g[1].as_string() : "";
    std::string arg_vals = g[2].is_string() ? g[2].as_string() : "";

    auto parsed_vals = parse_json_ie(
        "[" + arg_vals + "]", video_id,
        [](const std::string& s) { return js_to_json(s); }, fatal, "", false, warn);
    std::vector<std::string> keys;
    {
        size_t start = 0;
        while (start <= arg_keys.size()) {
            size_t comma = arg_keys.find(',', start);
            std::string k = arg_keys.substr(start, comma == std::string::npos ? std::string::npos : comma - start);
            size_t kb = k.find_first_not_of(" \t");
            size_t ke = k.find_last_not_of(" \t");
            if (kb != std::string::npos) keys.push_back(k.substr(kb, ke - kb + 1));
            if (comma == std::string::npos) break;
            start = comma + 1;
        }
    }
    std::map<std::string, std::string> args;
    if (parsed_vals && parsed_vals->is_array()) {
        const auto& vals = parsed_vals->as_array();
        for (size_t i = 0; i < keys.size() && i < vals.size(); ++i) {
            args[keys[i]] = json_dumps(vals[i]);
        }
    }
    auto ret = parse_json_ie(
        js, video_id,
        [args](const std::string& s) { return js_to_json(s, args); }, fatal, "", false, warn);
    if (!ret) return Value::object({});
    Value traversed = traverse_obj(*ret, TravPath{TravKey::str_key("data"), TravKey::int_key(0)});
    if (traversed.is_null()) return Value::object({});
    return traversed;
}

Value resolve_nuxt_array(const Value& array,
                         const std::optional<std::string>& video_id,
                         bool fatal, const std::optional<Value>& def, WarnFn2 warn) {
    bool has_default = def.has_value();
    auto fail = [&](const std::string& msg) -> Value {
        if (fatal) throw ExtractorError(msg, false, "", video_id);
        if (!has_default) warn_or_drop(warn, msg);
        return has_default ? *def : Value::object({});
    };
    if (!array.is_array() || array.as_array().empty()) {
        return fail("Unable to resolve Nuxt JSON data: invalid input");
    }
    DevalueRevivers revivers;
    auto indirect = [](const Value& v) { return v; };
    auto json_reviver = [](const Value& v) -> Value {
        if (!v.is_string()) throw std::invalid_argument("json reviver needs a string");
        return parse_json(v.as_string());
    };
    revivers["NuxtError"] = indirect;
    revivers["EmptyShallowRef"] = json_reviver;
    revivers["EmptyRef"] = json_reviver;
    revivers["ShallowRef"] = indirect;
    revivers["ShallowReactive"] = indirect;
    revivers["Ref"] = indirect;
    revivers["Reactive"] = indirect;
    revivers["skipHydrate"] = indirect;
    auto [value, err] = devalue_parse_iter(array, revivers);
    if (!err.empty()) {
        return fail("Error resolving Nuxt JSON: " + err);
    }
    if (value.is_null()) return has_default ? *def : Value::object({});
    return value;
}

Value search_nuxt_json(const std::string& webpage,
                       const std::optional<std::string>& video_id,
                       bool fatal, const std::optional<Value>& def, WarnFn2 warn) {
    bool has_default = def.has_value();
    Value array = search_json(
        R"(<script\b[^>]+\bid="__NUXT_DATA__"[^>]*>)", webpage, "Nuxt JSON data", video_id,
        "", R"(\[(?s:.+)\])", fatal, has_default ? std::optional<Value>(Value()) : std::nullopt,
        nullptr, warn);
    if (array.is_null() || (array.is_array() && array.as_array().empty())) {
        return has_default ? *def : Value::object({});
    }
    return resolve_nuxt_array(array, video_id, fatal, def, warn);
}

// ---- JWPlayer ----

namespace {

// Extract the balanced {...} or [...] starting at pos (which must point at
// the opening bracket), skipping over string literals and escapes.
// Returns the substring including the brackets, or nullopt.
std::optional<std::string> balanced_bracket(const std::string& s, size_t pos) {
    if (pos >= s.size() || (s[pos] != '{' && s[pos] != '[')) return std::nullopt;
    char open = s[pos], close = open == '{' ? '}' : ']';
    int depth = 0;
    bool in_str = false;
    char quote = 0;
    for (size_t i = pos; i < s.size(); ++i) {
        char c = s[i];
        if (in_str) {
            if (c == '\\') { ++i; continue; }
            if (c == quote) in_str = false;
            continue;
        }
        if (c == '"' || c == '\'') { in_str = true; quote = c; continue; }
        if (c == open) ++depth;
        else if (c == close) {
            if (--depth == 0) return s.substr(pos, i - pos + 1);
        }
    }
    return std::nullopt;
}

void skip_ws(const std::string& s, size_t& i) {
    while (i < s.size() && std::isspace(static_cast<unsigned char>(s[i]))) ++i;
}

// Parse one jwplayer source into formats (Python: _parse_jwplayer_formats).
std::vector<Value> parse_jwplayer_formats(
    const Value& sources, const std::optional<std::string>& video_id,
    const std::optional<std::string>& m3u8_id, const std::optional<std::string>& mpd_id,
    const std::optional<std::string>& base_url, const ManifestExtractors& manifests) {
    std::vector<Value> formats;
    if (!sources.is_array()) return formats;
    std::set<std::string> urls;
    for (const auto& source : sources.as_array()) {
        if (!source.is_object()) continue;
        const Value* file_v = source.find("file");
        std::string source_url;
        if (file_v && file_v->is_string()) {
            auto joined = urljoin_opt(base_url, proto_relative_url(file_v->as_string()));
            if (joined) source_url = *joined;
        }
        if (source_url.empty() || urls.count(source_url)) continue;
        urls.insert(source_url);
        std::string source_type;
        const Value* type_v = source.find("type");
        if (type_v && type_v->is_string()) source_type = type_v->as_string();
        auto ext = determine_ext(source_url, mimetype2ext(source_type));
        std::string ext_s = ext.value_or("");
        if (source_type == "hls" || ext_s == "m3u8" || source_url.find("format=m3u8-aapl") != std::string::npos) {
            if (manifests.m3u8) {
                auto [fmts, subs] = manifests.m3u8(source_url, video_id, m3u8_id);
                formats.insert(formats.end(), fmts.begin(), fmts.end());
            }
        } else if (source_type == "dash" || ext_s == "mpd" || source_url.find("format=mpd-time-csf") != std::string::npos) {
            if (manifests.mpd) {
                auto [fmts, subs] = manifests.mpd(source_url, video_id, mpd_id);
                formats.insert(formats.end(), fmts.begin(), fmts.end());
            }
        } else if (ext_s == "smil") {
            if (manifests.smil) {
                auto [fmts, subs] = manifests.smil(source_url, video_id, std::nullopt);
                formats.insert(formats.end(), fmts.begin(), fmts.end());
            }
        } else if (starts_with(source_type, "audio") || ext_s == "oga" || ext_s == "aac" ||
                   ext_s == "mp3" || ext_s == "mpeg" || ext_s == "vorbis") {
            Value f = Value::object({{"url", Value(source_url)},
                                     {"vcodec", Value("none")},
                                     {"ext", Value(ext_s)}});
            formats.push_back(f);
        } else {
            auto format_id = str_or_none(source.find("label") ? *source.find("label") : Value());
            auto height = int_or_none(source.find("height") ? *source.find("height") : Value());
            if (!height && format_id) {
                auto res = parse_resolution(*format_id);
                auto it = res.find("height");
                if (it != res.end()) height = it->second;
            }
            Value f = Value::object({
                {"url", Value(source_url)},
                {"width", int_or_none(source.find("width") ? *source.find("width") : Value())
                              ? Value(static_cast<double>(*int_or_none(source.find("width") ? *source.find("width") : Value())))
                              : Value()},
                {"height", height ? Value(static_cast<double>(*height)) : Value()},
                {"tbr", int_or_none(source.find("bitrate") ? *source.find("bitrate") : Value(), 1000)
                            ? Value(static_cast<double>(*int_or_none(source.find("bitrate") ? *source.find("bitrate") : Value(), 1000)))
                            : Value()},
                {"filesize", int_or_none(source.find("filesize") ? *source.find("filesize") : Value())
                                 ? Value(static_cast<double>(*int_or_none(source.find("filesize") ? *source.find("filesize") : Value())))
                                 : Value()},
                {"ext", Value(ext_s)},
                {"format_id", format_id ? Value(*format_id) : Value()},
            });
            if (starts_with(source_url, "rtmp")) {
                f.set("ext", Value("flv"));
                // re.split(r'((?:mp4|mp3|flv):)', source_url, maxsplit=1)
                size_t best = std::string::npos;
                std::string best_sep;
                for (const char* sep : {"mp4:", "mp3:", "flv:"}) {
                    size_t p = source_url.find(sep);
                    if (p != std::string::npos && (best == std::string::npos || p < best)) {
                        best = p;
                        best_sep = sep;
                    }
                }
                if (best != std::string::npos) {
                    f.set("url", Value(source_url.substr(0, best)));
                    f.set("play_path", Value(best_sep + source_url.substr(best + best_sep.size())));
                }
            }
            formats.push_back(f);
        }
    }
    return formats;
}

}  // namespace

Value find_jwplayer_data(const std::string& webpage,
                         const std::optional<std::string>& video_id,
                         WarnFn2 warn) {
    // Python's _find_jwplayer_data uses a _search_json call whose pattern
    // contains a lookbehind and a conditional group, neither of which
    // std::regex supports. The equivalent scan is done by hand here:
    // jwplayer('id').setup({...}) or jwplayer('id').load([{...}, ...]).
    size_t search_from = 0;
    while (true) {
        size_t jw = webpage.find("jwplayer", search_from);
        if (jw == std::string::npos) return Value();
        size_t i = jw + 8;
        skip_ws(webpage, i);
        if (i >= webpage.size() || webpage[i] != '(') { search_from = jw + 8; continue; }
        ++i;
        skip_ws(webpage, i);
        if (i >= webpage.size() || (webpage[i] != '"' && webpage[i] != '\'')) { search_from = jw + 8; continue; }
        char q = webpage[i++];
        size_t qend = webpage.find(q, i);
        if (qend == std::string::npos) { search_from = jw + 8; continue; }
        i = qend + 1;
        skip_ws(webpage, i);
        if (i >= webpage.size() || webpage[i] != ')') { search_from = jw + 8; continue; }
        ++i;
        // Scan forward to .setup( / .load([, stopping at </script>.
        size_t script_end = webpage.find("</script>", i);
        size_t limit = script_end == std::string::npos ? webpage.size() : script_end;
        size_t dot = webpage.find('.', i);
        bool is_load = false;
        size_t json_start = std::string::npos;
        while (dot != std::string::npos && dot < limit) {
            size_t j = dot + 1;
            skip_ws(webpage, j);
            if (webpage.compare(j, 5, "setup") == 0) {
                j += 5;
                skip_ws(webpage, j);
                if (j < limit && webpage[j] == '(') {
                    ++j;
                    skip_ws(webpage, j);
                    if (j < limit && webpage[j] == '{') { json_start = j; break; }
                }
            } else if (webpage.compare(j, 4, "load") == 0) {
                j += 4;
                skip_ws(webpage, j);
                if (j < limit && webpage[j] == '(') {
                    ++j;
                    skip_ws(webpage, j);
                    if (j < limit && webpage[j] == '[') { is_load = true; json_start = j; break; }
                }
            }
            dot = webpage.find('.', dot + 1);
        }
        if (json_start == std::string::npos) { search_from = jw + 8; continue; }
        auto json_text = balanced_bracket(webpage, json_start);
        if (!json_text) { search_from = jw + 8; continue; }
        if (is_load) {
            // Python's regex strips the brackets and usually fails to parse
            // multi-item loads; take the first object (documented difference).
            size_t brace = json_text->find('{');
            if (brace == std::string::npos) return Value();
            auto obj = balanced_bracket(*json_text, brace);
            if (!obj) return Value();
            auto parsed = parse_json_ie(*obj, video_id,
                                        [](const std::string& s) { return js_to_json(s); },
                                        false, "", true, nullptr);
            return parsed ? *parsed : Value();
        }
        auto parsed = parse_json_ie(*json_text, video_id,
                                    [](const std::string& s) { return js_to_json(s); },
                                    false, "", true, nullptr);
        if (!parsed) {
            warn_or_drop(warn, "Unable to extract JWPlayer data - Failed to parse JSON");
            return Value();
        }
        return *parsed;
    }
}

Value parse_jwplayer_data(const Value& jwplayer_data,
                          const std::optional<std::string>& video_id,
                          bool require_title,
                          const std::optional<std::string>& m3u8_id,
                          const std::optional<std::string>& mpd_id,
                          const std::optional<std::string>& base_url,
                          const ManifestExtractors& manifests, WarnFn2 warn) {
    (void)warn;
    Value entries = Value::array({});
    if (!jwplayer_data.is_object()) return entries;
    const Value* playlist_v = jwplayer_data.find("playlist");
    std::vector<Value> playlist_items;
    if (playlist_v && playlist_v->is_array()) {
        playlist_items = playlist_v->as_array();
    } else if (playlist_v && !playlist_v->is_null()) {
        playlist_items = {*playlist_v};
    } else {
        playlist_items = {jwplayer_data};
    }
    for (const auto& video_data : playlist_items) {
        if (!video_data.is_object()) continue;
        Value vd = video_data.deep_copy();
        if (!vd.contains("sources")) {
            vd.set("sources", Value::array({vd}));
        }
        const Value* sources = vd.find("sources");
        std::string this_video_id;
        if (video_id) {
            this_video_id = *video_id;
        } else {
            const Value* mid = vd.find("mediaid");
            if (mid && mid->is_string()) this_video_id = mid->as_string();
        }
        auto formats = parse_jwplayer_formats(
            sources ? *sources : Value(), this_video_id.empty() ? std::nullopt : std::optional<std::string>(this_video_id),
            m3u8_id, mpd_id, base_url, manifests);

        Value subtitles = Value::object({});
        // traverse_obj(video_data, ('tracks', lambda _, v: v['kind'] in ...))
        const Value* tracks = vd.find("tracks");
        if (tracks && tracks->is_array()) {
            for (const auto& track : tracks->as_array()) {
                if (!track.is_object()) continue;
                const Value* kind = track.find("kind");
                if (!kind || !kind->is_string()) continue;
                std::string k = lower_ascii(kind->as_string());
                if (k != "captions" && k != "subtitles") continue;
                const Value* file_v = track.find("file");
                if (!file_v || !file_v->is_string()) continue;
                auto track_url = urljoin_opt(base_url, file_v->as_string());
                if (!track_url || track_url->empty()) continue;
                std::string label = "en";
                const Value* label_v = track.find("label");
                if (label_v && label_v->is_string() && !label_v->as_string().empty()) label = label_v->as_string();
                Value sub = Value::object({{"url", Value(proto_relative_url(*track_url))}});
                const Value* existing = subtitles.find(label);
                if (existing) {
                    Value arr = *existing;
                    arr.as_array().push_back(sub);
                    subtitles.set(label, arr);
                } else {
                    subtitles.set(label, Value::array({sub}));
                }
            }
        }

        auto get_str = [&](const char* key) -> std::optional<std::string> {
            const Value* v = vd.find(key);
            if (v && v->is_string()) return v->as_string();
            return std::nullopt;
        };
        auto clean = [&](const std::optional<std::string>& s) -> Value {
            if (!s) return Value();
            auto c = clean_html(s);
            return c ? Value(*c) : Value();
        };
        const Value* title_v = vd.find("title");
        Value title;
        if (require_title) {
            title = title_v && title_v->is_string() ? Value(unescape_html(title_v->as_string())) : Value();
        } else {
            title = title_v && title_v->is_string() ? Value(unescape_html(title_v->as_string())) : Value();
        }
        const Value* image_v = vd.find("image");
        std::optional<std::string> thumb;
        if (image_v && image_v->is_string()) {
            auto joined = urljoin_opt(base_url, proto_relative_url(image_v->as_string()));
            if (joined) thumb = *joined;
        }
        const Value* pubdate = vd.find("pubdate");
        const Value* duration_v = jwplayer_data.find("duration");
        if (!duration_v) duration_v = vd.find("duration");
        Value entry = Value::object({
            {"id", Value(this_video_id)},
            {"title", title},
            {"description", clean(get_str("description"))},
            {"thumbnail", thumb ? Value(*thumb) : Value()},
            {"timestamp", int_or_none(pubdate ? *pubdate : Value())
                              ? Value(static_cast<double>(*int_or_none(pubdate ? *pubdate : Value())))
                              : Value()},
            {"duration", float_or_none(duration_v ? *duration_v : Value())
                             ? Value(*float_or_none(duration_v ? *duration_v : Value()))
                             : Value()},
            {"subtitles", subtitles},
            {"alt_title", clean(get_str("subtitle"))},
            {"genre", clean(get_str("genre"))},
            {"channel", clean([&]() -> std::optional<std::string> {
                 auto d = dict_get(vd, {Value("category"), Value("channel")});
                 return d.is_string() ? std::optional<std::string>(d.as_string()) : std::nullopt;
             }())},
            {"season_number", int_or_none(vd.find("season") ? *vd.find("season") : Value())
                                  ? Value(static_cast<double>(*int_or_none(vd.find("season") ? *vd.find("season") : Value())))
                                  : Value()},
            {"episode_number", int_or_none(vd.find("episode") ? *vd.find("episode") : Value())
                                   ? Value(static_cast<double>(*int_or_none(vd.find("episode") ? *vd.find("episode") : Value())))
                                   : Value()},
            {"release_year", int_or_none(vd.find("releasedate") ? *vd.find("releasedate") : Value())
                                 ? Value(static_cast<double>(*int_or_none(vd.find("releasedate") ? *vd.find("releasedate") : Value())))
                                 : Value()},
            {"age_limit", int_or_none(vd.find("age_restriction") ? *vd.find("age_restriction") : Value())
                              ? Value(static_cast<double>(*int_or_none(vd.find("age_restriction") ? *vd.find("age_restriction") : Value())))
                              : Value()},
        });
        if (formats.size() == 1) {
            const Value* u = formats[0].find("url");
            if (u && u->is_string()) {
                PyRegex yt(R"(^(?:http|//).*(?:youtube\.com|youtu\.be)/.+)");
                std::smatch m;
                if (yt.search_match(u->as_string(), m)) {
                    entry.set("_type", Value("url_transparent"));
                    entry.set("url", Value(u->as_string()));
                    entries.as_array().push_back(entry);
                    continue;
                }
            }
        }
        entry.set("formats", Value(formats));
        entries.as_array().push_back(entry);
    }
    if (entries.as_array().size() == 1) return entries.as_array()[0];
    return playlist_result(entries);
}

Value extract_jwplayer_data(const std::string& webpage,
                            const std::optional<std::string>& video_id,
                            bool require_title,
                            const std::optional<std::string>& m3u8_id,
                            const std::optional<std::string>& mpd_id,
                            const std::optional<std::string>& base_url,
                            const ManifestExtractors& manifests, WarnFn2 warn) {
    Value data = find_jwplayer_data(webpage, video_id, warn);
    return parse_jwplayer_data(data, video_id, require_title, m3u8_id, mpd_id, base_url, manifests, warn);
}

// ---- m3u8 (HLS) ----

namespace {

std::vector<std::string> split_lines(const std::string& s) {
    std::vector<std::string> lines;
    size_t pos = 0;
    while (pos <= s.size()) {
        size_t nl = s.find('\n', pos);
        std::string line = s.substr(pos, nl == std::string::npos ? std::string::npos : nl - pos);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        lines.push_back(line);
        if (nl == std::string::npos) break;
        pos = nl + 1;
    }
    return lines;
}

Value opt_str(const std::optional<std::string>& s) {
    return s ? Value(*s) : Value();
}
Value opt_num(const std::optional<double>& d) {
    return d ? Value(*d) : Value();
}
Value opt_ll(const std::optional<long long>& v) {
    return v ? Value(static_cast<double>(*v)) : Value();
}
std::string join_id(const std::vector<std::optional<std::string>>& parts) {
    return join_nonempty(parts, "-");
}

}  // namespace

std::optional<double> parse_m3u8_vod_duration(
    const std::string& m3u8_doc, const std::optional<std::string>& video_id, WarnFn2 warn) {
    (void)video_id;
    (void)warn;
    if (m3u8_doc.find("#EXT-X-ENDLIST") == std::string::npos) return std::nullopt;
    double total = 0;
    for (const auto& line : split_lines(m3u8_doc)) {
        if (!starts_with(line, "#EXTINF:")) continue;
        std::string rest = line.substr(8);
        size_t comma = rest.find(',');
        std::string num = comma == std::string::npos ? rest : rest.substr(0, comma);
        try {
            total += std::stod(num);
        } catch (...) {
            // Python would raise here; treat a bad duration as 0 for this line.
        }
    }
    long long total_int = static_cast<long long>(total);
    return total_int == 0 ? std::nullopt : std::optional<double>(static_cast<double>(total_int));
}

std::pair<std::vector<Value>, Value> parse_m3u8_formats_and_subtitles(
    const std::string& m3u8_doc,
    const std::optional<std::string>& m3u8_url,
    const M3u8Opts& opts,
    const std::function<std::vector<std::optional<long long>>(const std::string&)>& split_indices,
    WarnFn2 warn) {
    (void)warn;
    std::vector<Value> formats;
    Value subtitles = Value::object({});
    bool has_drm = HlsFD::has_drm(m3u8_doc);
    std::string base = m3u8_url.value_or("");

    auto format_url = [&](const std::string& url) {
        if (starts_with(url, "http://") || starts_with(url, "https://")) return url;
        auto joined = urljoin(base, url);
        return joined.value_or(url);
    };
    // _extract_m3u8_playlist_indices
    auto playlist_indices = [&](const std::optional<std::string>& manifest_url,
                                const std::optional<std::string>& doc) {
        std::vector<std::optional<long long>> out;
        if (!opts.hls_split_discontinuity) {
            out.push_back(std::nullopt);
            return out;
        }
        if (doc) {
            long long count = 1;
            for (const auto& line : split_lines(*doc)) {
                if (starts_with(line, "#EXT-X-DISCONTINUITY")) ++count;
            }
            for (long long i = 0; i < count; ++i) out.push_back(i);
            return out;
        }
        if (manifest_url && split_indices) return split_indices(*manifest_url);
        out.push_back(std::nullopt);
        return out;
    };

    if (m3u8_doc.find("#EXT-X-TARGETDURATION") != std::string::npos) {
        // Media playlist: return as-is.
        std::string url;
        if (m3u8_url) {
            url = *m3u8_url;
        } else {
            std::vector<uint8_t> bytes(m3u8_doc.begin(), m3u8_doc.end());
            url = encode_data_uri(bytes, "application/x-mpegurl");
        }
        for (auto idx : playlist_indices(std::nullopt, m3u8_doc)) {
            Value f = Value::object({
                {"format_id", Value(join_id({opts.m3u8_id, idx ? std::optional<std::string>(std::to_string(*idx)) : std::nullopt}))},
                {"format_index", opt_ll(idx)},
                {"url", Value(url)},
                {"ext", opt_str(opts.ext)},
                {"protocol", Value(opts.entry_protocol)},
                {"preference", opt_num(opts.preference)},
                {"quality", opt_num(opts.quality)},
                {"has_drm", Value(has_drm)},
            });
            formats.push_back(f);
        }
        return {formats, subtitles};
    }

    std::map<std::string, std::vector<std::map<std::string, std::string>>> groups;
    std::map<std::string, std::string> last_stream_inf;

    auto extract_media = [&](const std::string& line) {
        // Python passes the whole line to parse_m3u8_attributes, whose
        // key pattern ([A-Z0-9-]+) skips the '#EXT-X-MEDIA:' prefix; the
        // C++ port's pattern would swallow it into the first key, so the
        // prefix is stripped here.
        auto media = parse_m3u8_attributes(line.substr(std::string("#EXT-X-MEDIA:").size()));
        auto get = [&](const char* k) -> std::optional<std::string> {
            auto it = media.find(k);
            return it == media.end() ? std::nullopt : std::optional<std::string>(it->second);
        };
        auto media_type = get("TYPE");
        auto group_id = get("GROUP-ID");
        auto name = get("NAME");
        if (!media_type || !group_id || !name) return;
        groups[*group_id].push_back(media);
        if (*media_type == "SUBTITLES") {
            auto uri = get("URI");
            if (!uri) return;
            std::string url = format_url(*uri);
            auto ext = determine_ext(url);
            std::string ext_s = ext.value_or("");
            Value sub = Value::object({{"url", Value(url)}, {"ext", Value(ext_s)}});
            if (ext_s == "m3u8") {
                sub.set("ext", Value("vtt"));
                sub.set("protocol", Value("m3u8_native"));
            }
            std::string lang = get("LANGUAGE").value_or("und");
            const Value* existing = subtitles.find(lang);
            if (existing) {
                Value arr = *existing;
                arr.as_array().push_back(sub);
                subtitles.set(lang, arr);
            } else {
                subtitles.set(lang, Value::array({sub}));
            }
        }
        if (*media_type != "VIDEO" && *media_type != "AUDIO") return;
        auto media_url = get("URI");
        if (!media_url) return;
        std::string manifest_url = format_url(*media_url);
        bool is_audio = *media_type == "AUDIO";
        auto def = get("DEFAULT");
        auto auto_sel = get("AUTOSELECT");
        bool is_alternate = (def && *def == "NO") || (auto_sel && *auto_sel == "NO");
        for (auto idx : playlist_indices(manifest_url, std::nullopt)) {
            Value f = Value::object({
                {"format_id", Value(join_id({opts.m3u8_id, group_id, name,
                                             idx ? std::optional<std::string>(std::to_string(*idx)) : std::nullopt}))},
                {"format_note", Value(*name)},
                {"format_index", opt_ll(idx)},
                {"url", Value(manifest_url)},
                {"manifest_url", opt_str(m3u8_url)},
                {"language", opt_str(get("LANGUAGE"))},
                {"ext", opt_str(opts.ext)},
                {"protocol", Value(opts.entry_protocol)},
                {"preference", opt_num(opts.preference)},
                {"quality", opt_num(opts.quality)},
                {"has_drm", Value(has_drm)},
                {"vcodec", is_audio ? Value("none") : Value()},
                {"source_preference", (is_audio && is_alternate) ? Value(-2.0) : Value()},
                {"_audio_group_id", (is_audio && !is_alternate) ? Value(*group_id) : Value()},
            });
            formats.push_back(f);
        }
    };

    auto build_stream_name = [&]() -> std::optional<std::string> {
        auto it = last_stream_inf.find("NAME");
        if (it != last_stream_inf.end()) return it->second;
        auto vg = last_stream_inf.find("VIDEO");
        if (vg == last_stream_inf.end()) return std::nullopt;
        auto git = groups.find(vg->second);
        if (git == groups.end()) return vg->second;
        if (git->second.empty()) return vg->second;
        auto name_it = git->second[0].find("NAME");
        if (name_it != git->second[0].end()) return name_it->second;
        return vg->second;
    };

    auto lines = split_lines(m3u8_doc);
    for (const auto& line : lines) {
        if (starts_with(line, "#EXT-X-MEDIA:")) extract_media(line);
    }
    for (const auto& line : lines) {
        if (starts_with(line, "#EXT-X-STREAM-INF:")) {
            last_stream_inf = parse_m3u8_attributes(line.substr(std::string("#EXT-X-STREAM-INF:").size()));
        } else if (!line.empty() && line[0] == '#' ) {
            continue;
        } else if (line.find_first_not_of(" \t\r") == std::string::npos) {
            continue;
        } else {
            std::string stream_line = line;
            size_t s = stream_line.find_first_not_of(" \t\r");
            size_t e = stream_line.find_last_not_of(" \t\r");
            stream_line = stream_line.substr(s, e - s + 1);
            auto get_inf = [&](const char* k) -> std::optional<std::string> {
                auto it = last_stream_inf.find(k);
                return it == last_stream_inf.end() ? std::nullopt : std::optional<std::string>(it->second);
            };
            auto bw = get_inf("AVERAGE-BANDWIDTH");
            if (!bw || bw->empty()) bw = get_inf("BANDWIDTH");
            auto tbr_v = float_or_none(bw ? Value(*bw) : Value(), 1000);
            std::string manifest_url = format_url(stream_line);
            for (auto idx : playlist_indices(manifest_url, std::nullopt)) {
                std::vector<std::optional<std::string>> fid_parts = {
                    opts.m3u8_id, std::nullopt,
                    idx ? std::optional<std::string>(std::to_string(*idx)) : std::nullopt};
                if (!opts.live) {
                    auto stream_name = build_stream_name();
                    if (stream_name) {
                        fid_parts[1] = stream_name;
                    } else {
                        long long fallback = tbr_v ? static_cast<long long>(*tbr_v)
                                                   : static_cast<long long>(formats.size());
                        fid_parts[1] = std::to_string(fallback);
                    }
                }
                Value f = Value::object({
                    {"format_id", Value(join_id(fid_parts))},
                    {"format_index", opt_ll(idx)},
                    {"url", Value(manifest_url)},
                    {"manifest_url", opt_str(m3u8_url)},
                    {"tbr", opt_num(tbr_v)},
                    {"ext", opt_str(opts.ext)},
                    {"fps", [&]() -> Value {
                         auto v = get_inf("FRAME-RATE");
                         if (!v) return Value();
                         auto d = float_or_none(Value(*v));
                         return d ? Value(*d) : Value();
                     }()},
                    {"protocol", Value(opts.entry_protocol)},
                    {"preference", opt_num(opts.preference)},
                    {"quality", opt_num(opts.quality)},
                    {"has_drm", Value(has_drm)},
                });
                auto yt_id = get_inf("YT-EXT-AUDIO-CONTENT-ID");
                if (yt_id) {
                    size_t dot = yt_id->find('.');
                    f.set("language", Value(dot == std::string::npos ? *yt_id : yt_id->substr(0, dot)));
                }
                auto resolution = get_inf("RESOLUTION");
                if (resolution) {
                    PyRegex res_rx(R"((?P<width>\d+)[xX](?P<height>\d+))");
                    std::smatch m;
                    if (res_rx.search_match(*resolution, m) && m.size() >= 3) {
                        f.set("width", Value(static_cast<double>(std::stoll(m[1].str()))));
                        f.set("height", Value(static_cast<double>(std::stoll(m[2].str()))));
                    }
                }
                {
                    PyRegex usp_rx(R"(audio.*?(?:%3D|=)(\d+)(?:-video.*?(?:%3D|=)(\d+))?)");
                    std::smatch m;
                    if (usp_rx.search_match(f.find("url")->as_string(), m) && m.size() >= 2) {
                        auto abr = float_or_none(Value(m[1].str()), 1000);
                        std::optional<double> vbr;
                        if (m.size() >= 3 && m[2].matched) vbr = float_or_none(Value(m[2].str()), 1000);
                        f.set("vbr", opt_num(vbr));
                        f.set("abr", opt_num(abr));
                    }
                }
                auto codecs = parse_codecs(get_inf("CODECS").value_or(""));
                if (codecs.present) {
                    if (codecs.vcodec) f.set("vcodec", Value(*codecs.vcodec));
                    if (codecs.acodec) f.set("acodec", Value(*codecs.acodec));
                    if (codecs.scodec) f.set("scodec", Value(*codecs.scodec));
                    if (codecs.dynamic_range) f.set("dynamic_range", Value(*codecs.dynamic_range));
                }
                auto audio_group_id = get_inf("AUDIO");
                const Value* vcodec_v = f.find("vcodec");
                std::string vcodec_s = (vcodec_v && vcodec_v->is_string()) ? vcodec_v->as_string() : "";
                if (audio_group_id && codecs.present && vcodec_s != "none") {
                    f.set("_audio_group_id", Value(*audio_group_id));
                    auto git = groups.find(*audio_group_id);
                    if (git != groups.end() && !git->second.empty()) {
                        auto uri_it = git->second[0].find("URI");
                        if (uri_it != git->second[0].end()) f.set("acodec", Value("none"));
                    }
                }
                if (!f.find("ext") || f.find("ext")->is_null()) {
                    f.set("ext", Value(vcodec_s == "none" ? "m4a" : "mp4"));
                }
                formats.push_back(f);
                auto progressive_uri = get_inf("PROGRESSIVE-URI");
                if (progressive_uri) {
                    Value http_f = f.deep_copy();
                    http_f.erase("manifest_url");
                    std::string fid = f.get_string("format_id");
                    size_t hls_pos = fid.find("hls-");
                    if (hls_pos != std::string::npos) fid.replace(hls_pos, 4, "http-");
                    http_f.set("format_id", Value(fid));
                    http_f.set("protocol", Value("http"));
                    http_f.set("url", Value(*progressive_uri));
                    formats.push_back(http_f);
                }
            }
            last_stream_inf.clear();
        }
    }

    // Audio-only formats that only carry a GROUP-ID get a source_preference
    // from the quality of the video formats grouped with them.
    {
        std::vector<const Value*> video_with_group;
        for (const auto& fmt : formats) {
            const Value* vc = fmt.find("vcodec");
            const Value* ag = fmt.find("_audio_group_id");
            if (vc && vc->is_string() && vc->as_string() != "none" && ag && ag->is_string()) {
                video_with_group.push_back(&fmt);
            }
        }
        std::sort(video_with_group.begin(), video_with_group.end(),
                  [](const Value* a, const Value* b) {
                      double ta = a->get_number("tbr", 0), tb = b->get_number("tbr", 0);
                      if (ta != tb) return ta < tb;
                      return a->get_number("width", 0) < b->get_number("width", 0);
                  });
        std::vector<std::string> audio_groups_by_quality;
        for (const Value* fmt : video_with_group) {
            std::string g = fmt->get_string("_audio_group_id");
            if (std::find(audio_groups_by_quality.begin(), audio_groups_by_quality.end(), g) ==
                audio_groups_by_quality.end()) {
                audio_groups_by_quality.push_back(g);
            }
        }
        std::map<std::string, std::string> audio_quality_map;
        if (audio_groups_by_quality.size() > 1) {
            audio_quality_map[audio_groups_by_quality.front()] = "low";
            audio_quality_map[audio_groups_by_quality.back()] = "high";
        }
        for (auto& fmt : formats) {
            const Value* ag = fmt.find("_audio_group_id");
            std::string gid = (ag && ag->is_string()) ? ag->as_string() : "";
            fmt.erase("_audio_group_id");
            if (audio_quality_map.empty() || gid.empty()) continue;
            const Value* vc = fmt.find("vcodec");
            if (!vc || !vc->is_string() || vc->as_string() != "none") continue;
            fmt.set("source_preference", Value(static_cast<double>(qualities_quality(audio_groups_by_quality, gid))));
            std::string note = fmt.get_string("format_note");
            std::string q = audio_quality_map.count(gid) ? audio_quality_map[gid] : "";
            fmt.set("format_note", Value(join_nonempty(
                {note.empty() ? std::nullopt : std::optional<std::string>(note),
                 q.empty() ? std::nullopt : std::optional<std::string>(q)}, ", ")));
        }
    }

    return {formats, subtitles};
}

std::pair<std::vector<Value>, Value> extract_m3u8_formats_and_subtitles(
    const WebpageFetcher& fetch, const std::string& m3u8_url,
    const std::optional<std::string>& video_id, const M3u8Opts& opts,
    const std::optional<std::string>& errnote, const std::optional<std::string>& data,
    const std::map<std::string, std::string>& headers,
    const std::map<std::string, std::string>& query, WarnFn2 warn) {
    if (m3u8_url.empty()) {
        if (errnote && *errnote == "false") return {{}, Value::object({})};
        std::string msg = errnote.value_or("Failed to obtain m3u8 URL");
        if (opts.fatal) throw ExtractorError(msg, false, "", video_id);
        warn_or_drop(warn, msg);
        return {{}, Value::object({})};
    }
    auto response = request_webpage(fetch, m3u8_url, video_id,
                                    errnote.value_or("Failed to download m3u8 information"),
                                    opts.fatal, data, headers, query);
    if (!response) return {{}, Value::object({})};
    if (response->content.size() < 7 || response->content.compare(0, 7, "#EXTM3U") != 0) {
        std::string msg = "Response data has no m3u header";
        if (opts.fatal) throw ExtractorError(msg, false, "", video_id);
        warn_or_drop(warn, msg);
        return {{}, Value::object({})};
    }
    std::string final_url = response->final_url.empty() ? m3u8_url : response->final_url;
    std::function<std::vector<std::optional<long long>>(const std::string&)> split_indices;
    if (opts.hls_split_discontinuity) {
        split_indices = [&](const std::string& manifest_url) {
            auto doc = download_webpage(fetch, manifest_url, video_id, std::nullopt, opts.fatal,
                                        data, headers, query);
            std::vector<std::optional<long long>> out;
            if (!doc) return out;
            long long count = 1;
            for (const auto& line : split_lines(*doc)) {
                if (starts_with(line, "#EXT-X-DISCONTINUITY")) ++count;
            }
            for (long long i = 0; i < count; ++i) out.push_back(i);
            return out;
        };
    }
    return parse_m3u8_formats_and_subtitles(response->content, final_url, opts, split_indices, warn);
}

std::vector<Value> extract_m3u8_formats(
    const WebpageFetcher& fetch, const std::string& m3u8_url,
    const std::optional<std::string>& video_id, const M3u8Opts& opts,
    const std::optional<std::string>& errnote, const std::optional<std::string>& data,
    const std::map<std::string, std::string>& headers,
    const std::map<std::string, std::string>& query, WarnFn2 warn) {
    auto [fmts, subs] = extract_m3u8_formats_and_subtitles(
        fetch, m3u8_url, video_id, opts, errnote, data, headers, query, warn);
    if (!subs.is_null() && subs.is_object() && !subs.as_object().empty()) {
        warn_or_drop(warn, "Ignoring subtitles in HLS playlist");
    }
    return fmts;
}

}  // namespace ytdlp
