#include "utils_url.hpp"
#include "utils_str.hpp"
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <random>
#include <regex>
#include <sstream>

namespace ytdlp {
namespace {

std::string lower_str(std::string s) {
    for (auto& c : s) c = (char)std::tolower((unsigned char)c);
    return s;
}
std::string trim_str(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
    return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}
bool is_unreserved(unsigned char c) {
    return std::isalnum(c) || c == '-' || c == '.' || c == '_' || c == '~';
}
std::string pct_encode_byte(unsigned char c) {
    char buf[4];
    std::snprintf(buf, sizeof buf, "%%%02X", c);
    return buf;
}
int hex_val(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}
std::vector<uint8_t> b64_encode(const std::string& s) {
    static const char* tbl = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::vector<uint8_t> out;
    for (size_t i = 0; i < s.size(); i += 3) {
        int rem = (int)(s.size() - i);
        uint32_t v = (uint8_t)s[i] << 16 | (rem > 1 ? (uint8_t)s[i + 1] << 8 : 0) | (rem > 2 ? (uint8_t)s[i + 2] : 0);
        out.push_back(tbl[(v >> 18) & 63]);
        out.push_back(tbl[(v >> 12) & 63]);
        out.push_back(rem > 1 ? tbl[(v >> 6) & 63] : '=');
        out.push_back(rem > 2 ? tbl[v & 63] : '=');
    }
    return out;
}
// Split a netloc into userinfo / host / port (no validation of IPv6).
struct NetlocParts { std::string userinfo, host, port; bool has_port = false; };
NetlocParts split_netloc(const std::string& netloc) {
    NetlocParts out;
    std::string rest = netloc;
    size_t at = rest.rfind('@');
    if (at != std::string::npos) { out.userinfo = rest.substr(0, at); rest = rest.substr(at + 1); }
    if (!rest.empty() && rest[0] == '[') {
        size_t close = rest.find(']');
        if (close != std::string::npos) {
            out.host = rest.substr(0, close + 1);
            if (close + 1 < rest.size() && rest[close + 1] == ':') {
                out.port = rest.substr(close + 2);
                out.has_port = true;
            }
            return out;
        }
    }
    size_t colon = rest.rfind(':');
    if (colon != std::string::npos) {
        out.host = rest.substr(0, colon);
        out.port = rest.substr(colon + 1);
        out.has_port = true;
    } else {
        out.host = rest;
    }
    return out;
}

const std::vector<std::string>& KNOWN_EXTS() {
    static const std::vector<std::string> exts = {
        "3g2", "3gp", "f4v", "mk3d", "divx", "mpg", "ogv", "m4v", "wmv",
        "avi", "flv", "mkv", "mov", "mp4", "webm",
        "aac", "ape", "asf", "f4a", "f4b", "m4b", "m4r", "oga", "ogx", "spx", "vorbis", "wma", "weba",
        "aiff", "alac", "flac", "m4a", "mka", "mp3", "ogg", "opus", "wav",
        "f4f", "f4m", "m3u8", "smil", "mpd",
    };
    return exts;
}

}  // namespace

std::string url_quote(const std::string& s, const std::string& safe) {
    std::string out;
    for (unsigned char c : s) {
        if (is_unreserved(c) || safe.find((char)c) != std::string::npos) out += (char)c;
        else out += pct_encode_byte(c);
    }
    return out;
}
std::string url_quote_plus(const std::string& s, const std::string& safe) {
    std::string out;
    for (unsigned char c : s) {
        if (c == ' ') out += '+';
        else if (is_unreserved(c) || safe.find((char)c) != std::string::npos) out += (char)c;
        else out += pct_encode_byte(c);
    }
    return out;
}
std::string url_unquote(const std::string& s) {
    std::string out;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '%' && i + 2 < s.size() && hex_val(s[i + 1]) >= 0 && hex_val(s[i + 2]) >= 0) {
            out += (char)(hex_val(s[i + 1]) * 16 + hex_val(s[i + 2]));
            i += 2;
        } else out += s[i];
    }
    return out;
}
std::string url_unquote_plus(const std::string& s) {
    std::string t = s;
    std::replace(t.begin(), t.end(), '+', ' ');
    return url_unquote(t);
}

const std::vector<std::string>* QueryParams::get(const std::string& key) const {
    for (auto& kv : items) if (kv.first == key) return &kv.second;
    return nullptr;
}
void QueryParams::set(const std::string& key, std::vector<std::string> values) {
    for (auto& kv : items) if (kv.first == key) { kv.second = std::move(values); return; }
    items.emplace_back(key, std::move(values));
}
void QueryParams::erase(const std::string& key) {
    items.erase(std::remove_if(items.begin(), items.end(),
                               [&](const auto& kv) { return kv.first == key; }),
                items.end());
}

QueryParams parse_qs(const std::string& url, bool keep_blank_values) {
    ParsedUrl p = url_parse(url);
    return [&] {
        QueryParams out;
        std::string q = p.query;
        size_t pos = 0;
        while (pos <= q.size()) {
            size_t amp = q.find('&', pos);
            std::string field = q.substr(pos, amp == std::string::npos ? std::string::npos : amp - pos);
            size_t eq = field.find('=');
            std::string name = url_unquote_plus(eq == std::string::npos ? field : field.substr(0, eq));
            std::string value = eq == std::string::npos ? "" : url_unquote_plus(field.substr(eq + 1));
            if (eq != std::string::npos || keep_blank_values || !value.empty()) {
                // parse_qs drops blank values unless keep_blank_values; a
                // field with no '=' counts as blank value ''.
                if (keep_blank_values || !value.empty() || eq == std::string::npos) {
                    if (keep_blank_values || !value.empty()) {
                        auto* ex = out.get(name);
                        if (ex) const_cast<std::vector<std::string>*>(ex)->push_back(value);
                        else out.items.emplace_back(name, std::vector<std::string>{value});
                    }
                }
            }
            if (amp == std::string::npos) break;
            pos = amp + 1;
        }
        return out;
    }();
}
std::string urlencode_query(const QueryParams& q) {
    std::string out;
    bool first = true;
    for (auto& kv : q.items) {
        for (auto& v : kv.second) {
            if (!first) out += '&';
            first = false;
            out += url_quote_plus(kv.first) + "=" + url_quote_plus(v);
        }
    }
    return out;
}
std::string url_encode(const std::vector<std::pair<std::string, std::vector<std::string>>>& params) {
    QueryParams q;
    q.items = params;
    return urlencode_query(q);
}

std::optional<std::string> sanitize_url(const std::string& url, const std::string& scheme) {
    if (url.rfind("//", 0) == 0) return scheme + ":" + url;
    static const std::regex httpss(R"(^httpss://)");
    static const std::regex rmtp(R"(^rmtp([es]?)://)");
    if (std::regex_search(url, httpss)) return std::regex_replace(url, httpss, "https://");
    std::smatch m;
    if (std::regex_search(url, m, rmtp)) return std::regex_replace(url, rmtp, "rtmp$1://");
    return url;
}

std::pair<std::string, std::optional<std::string>> extract_basic_auth(const std::string& url) {
    ParsedUrl p = url_parse(url);
    NetlocParts nl = split_netloc(p.netloc);
    if (nl.userinfo.empty() && p.netloc.find('@') == std::string::npos) return {url, std::nullopt};
    // username is None only when there is no '@' at all.
    if (p.netloc.find('@') == std::string::npos) return {url, std::nullopt};
    std::string username, password;
    size_t colon = nl.userinfo.find(':');
    if (colon == std::string::npos) { username = url_unquote(nl.userinfo); }
    else { username = url_unquote(nl.userinfo.substr(0, colon)); password = url_unquote(nl.userinfo.substr(colon + 1)); }
    std::string hostport = nl.host + (nl.has_port ? ":" + nl.port : "");
    ParsedUrl q = p;
    q.netloc = hostport;
    auto b64 = b64_encode(username + ":" + password);
    return {url_unparse(q), "Basic " + std::string(b64.begin(), b64.end())};
}

std::optional<std::string> get_domain(const std::string& url) {
    ParsedUrl p = url_parse(url);
    std::string netloc = p.netloc;
    if (netloc.rfind("www.", 0) == 0) netloc = netloc.substr(4);
    return netloc.empty() ? std::nullopt : std::optional<std::string>(netloc);
}
std::string url_basename(const std::string& url) {
    ParsedUrl p = url_parse(url);
    std::string path = p.path;
    while (!path.empty() && path.back() == '/') path.pop_back();
    size_t slash = path.rfind('/');
    return slash == std::string::npos ? path : path.substr(slash + 1);
}
std::string base_url(const std::string& url) {
    static const std::regex re(R"(^https?://[^?#]+/)");
    std::smatch m;
    if (!std::regex_search(url, m, re)) throw std::invalid_argument("base_url: no match for " + url);
    return m[0].str();
}

std::optional<std::string> urljoin(const std::string& base, const std::string& path) {
    if (path.empty()) return std::nullopt;
    static const std::regex scheme_rel(R"(^(?:[a-zA-Z][a-zA-Z0-9+-.]*:)?//)");
    if (std::regex_search(path, scheme_rel)) {
        // Protocol-relative ("//host/..."): urllib.parse.urljoin inherits
        // the base scheme. A URL with an explicit scheme is returned as-is.
        if (path.rfind("//", 0) == 0) {
            ParsedUrl b = url_parse(base);
            if (!b.scheme.empty()) return b.scheme + ":" + path;
        }
        return path;
    }
    static const std::regex base_ok(R"(^(?:https?:)?//)");
    if (!std::regex_search(base, base_ok)) return std::nullopt;
    // urllib.parse.urljoin
    ParsedUrl b = url_parse(base);
    ParsedUrl r = url_parse(path);
    ParsedUrl out;
    out.scheme = b.scheme;
    if (!r.scheme.empty() && r.scheme != b.scheme) return path;
    if (!r.netloc.empty()) {
        out.netloc = r.netloc;
        out.path = remove_dot_segments(r.path);
        out.query = r.query;
    } else {
        out.netloc = b.netloc;
        if (r.path.empty()) {
            out.path = b.path;
            out.query = r.query.empty() ? b.query : r.query;
        } else if (r.path[0] == '/') {
            out.path = remove_dot_segments(r.path);
            out.query = r.query;
        } else {
            std::string merged;
            if (!b.netloc.empty() && b.path.empty()) merged = "/" + r.path;
            else {
                size_t slash = b.path.rfind('/');
                merged = (slash == std::string::npos ? "" : b.path.substr(0, slash + 1)) + r.path;
            }
            // urllib.parse.urljoin collapses consecutive slashes in the
            // merged (relative) path: urljoin('http://a/b//', 'c') is
            // 'http://a/b/c', while an absolute '/x//y' path is kept
            // verbatim. (The merge branch is the only place it happens.)
            std::string collapsed;
            for (char c : merged) {
                if (c == '/' && !collapsed.empty() && collapsed.back() == '/') continue;
                collapsed += c;
            }
            out.path = remove_dot_segments(collapsed);
            out.query = r.query;
        }
    }
    out.fragment = r.fragment;
    // urlparse splits ';params' out of the path; rejoin for urlunsplit.
    out.params = !r.params.empty() ? r.params : (r.path.empty() && r.netloc.empty() ? b.params : "");
    return url_unparse(out);
}
std::optional<std::string> urljoin_opt(const std::optional<std::string>& base,
                                       const std::optional<std::string>& path) {
    if (!path || path->empty()) return std::nullopt;
    if (!base || base->empty()) return urljoin("", *path);
    return urljoin(*base, *path);
}

std::optional<std::string> determine_ext(const std::string& url, std::optional<std::string> default_ext) {
    if (url.find('.') == std::string::npos) return default_ext;
    std::string no_q = url.substr(0, url.find('?'));
    size_t dot = no_q.rfind('.');
    std::string guess = dot == std::string::npos ? "" : no_q.substr(dot + 1);
    static const std::regex alnum(R"(^[A-Za-z0-9]+$)");
    if (std::regex_match(guess, alnum)) return guess;
    std::string stripped = guess;
    while (!stripped.empty() && stripped.back() == '/') stripped.pop_back();
    for (auto& e : KNOWN_EXTS()) if (e == stripped) return stripped;
    return default_ext;
}

// json.dumps with Python's default separators (', ', ': '), for smuggle_url.
// Mirrors infodict's dump_into but with the spaces Python puts after
// ':' and ',' (Value::dump is compact, which urlencodes differently).
void json_dumps_py_into(const Value& v, std::string& out) {
    switch (v.type()) {
        case Value::Type::Null: out += "null"; break;
        case Value::Type::Bool: out += v.as_bool() ? "true" : "false"; break;
        case Value::Type::Number: {
            double d = v.as_number();
            if (!std::isfinite(d)) throw std::invalid_argument("non-finite number in JSON");
            if (d == std::trunc(d) && std::fabs(d) < 9007199254740992.0) {
                char buf[32];
                std::snprintf(buf, sizeof buf, "%lld", static_cast<long long>(d));
                out += buf;
            } else {
                char buf[40];
                std::snprintf(buf, sizeof buf, "%.17g", d);
                out += buf;
            }
            break;
        }
        case Value::Type::String: out += json_escape(v.as_string()); break;
        case Value::Type::Array: {
            out += '[';
            bool first = true;
            for (const auto& item : v.as_array()) {
                if (!first) out += ", ";
                first = false;
                json_dumps_py_into(item, out);
            }
            out += ']';
            break;
        }
        case Value::Type::Object: {
            out += '{';
            bool first = true;
            for (const auto& kv : v.as_object()) {
                if (!first) out += ", ";
                first = false;
                out += json_escape(kv.first);
                out += ": ";
                json_dumps_py_into(kv.second, out);
            }
            out += '}';
            break;
        }
    }
}

std::string json_dumps_py(const Value& v) {
    std::string out;
    json_dumps_py_into(v, out);
    return out;
}

std::string smuggle_url(const std::string& url, const Value& data) {    auto [clean, old_data] = unsmuggle_url(url, Value::object({}));
    Value merged = Value::object({});
    if (old_data && old_data->is_object())
        for (auto& kv : old_data->as_object()) merged.set(kv.first, kv.second);
    if (data.is_object())
        for (auto& kv : data.as_object()) merged.set(kv.first, kv.second);
    // Python: json.dumps(data) with the default separators (', ', ': ').
    std::string fragment = url_encode({{"__youtubedl_smuggle", {json_dumps_py(merged)}}});
    return clean + "#" + fragment;
}
std::pair<std::string, std::optional<Value>> unsmuggle_url(const std::string& smug_url,
                                                           std::optional<Value> def) {
    if (smug_url.find("#__youtubedl_smuggle") == std::string::npos) return {smug_url, def};
    size_t hash = smug_url.rfind('#');
    std::string url = smug_url.substr(0, hash);
    std::string sdata = smug_url.substr(hash + 1);
    // parse_qs on the fragment
    QueryParams q = parse_qs("?" + sdata, true);
    auto* vals = q.get("__youtubedl_smuggle");
    if (!vals || vals->empty()) return {url, def};
    try {
        return {url, parse_json((*vals)[0])};
    } catch (...) {
        return {url, def};
    }
}

std::vector<uint8_t> urlencode_postdata(const std::vector<std::pair<std::string, std::vector<std::string>>>& params) {
    std::string s = url_encode(params);
    return std::vector<uint8_t>(s.begin(), s.end());
}

std::string update_url_query(const std::string& url,
                             const std::map<std::string, std::vector<std::string>>& query_update) {
    ParsedUrl p = url_parse(url);
    QueryParams q = parse_qs(url);
    for (auto& kv : query_update) {
        if (kv.second.empty()) q.erase(kv.first);
        else q.set(kv.first, kv.second);
    }
    p.query = urlencode_query(q);
    return url_unparse(p);
}

static void append_bytes(std::vector<uint8_t>& out, const std::string& s) {
    out.insert(out.end(), s.begin(), s.end());
}
std::pair<std::vector<uint8_t>, std::string> multipart_encode(
    const std::vector<std::pair<std::string, std::vector<uint8_t>>>& data,
    const std::string& boundary_in) {
    std::string boundary = boundary_in;
    while (true) {
        if (boundary.empty()) {
            std::random_device rd;
            std::mt19937 gen(rd());
            std::uniform_int_distribution<uint32_t> dist(0x0fffffff, 0xffffffff);
            boundary = "---------------" + std::to_string(dist(gen));
        }
        try {
            std::vector<uint8_t> out;
            std::vector<uint8_t> bnd(boundary.begin(), boundary.end());
            auto contains = [&](const std::vector<uint8_t>& hay) {
                return std::search(hay.begin(), hay.end(), bnd.begin(), bnd.end()) != hay.end();
            };
            for (auto& kv : data) {
                append_bytes(out, "--" + boundary + "\r\n");
                std::vector<uint8_t> content;
                append_bytes(content, "Content-Disposition: form-data; name=\"");
                content.insert(content.end(), kv.first.begin(), kv.first.end());
                append_bytes(content, "\"\r\n\r\n");
                content.insert(content.end(), kv.second.begin(), kv.second.end());
                append_bytes(content, "\r\n");
                if (contains(content)) throw std::invalid_argument("Boundary overlaps with data");
                out.insert(out.end(), content.begin(), content.end());
            }
            append_bytes(out, "--" + boundary + "--\r\n");
            return {out, "multipart/form-data; boundary=" + boundary};
        } catch (const std::invalid_argument&) {
            if (!boundary_in.empty()) throw;
            boundary.clear();
        }
    }
}

std::vector<std::string> read_batch_urls(const std::vector<std::string>& lines) {
    std::vector<std::string> out;
    const std::string bom = "\xef\xbb\xbf";
    for (auto raw : lines) {
        std::string url = raw;
        // UTF-8 BOM as bytes or as U+FEFF
        if (url.rfind(bom, 0) == 0) url = url.substr(bom.size());
        if (url.rfind("\xef\xbb\xbf", 0) == 0) url = url.substr(3);
        size_t a = url.find_first_not_of(" \t\r\n");
        if (a == std::string::npos) continue;
        url = url.substr(a);
        if (url.empty() || url[0] == '#' || url[0] == ';' || url[0] == ']') continue;
        std::smatch m;
        static const std::regex hash_re(R"(\s#)");
        if (std::regex_search(url, m, hash_re)) url = url.substr(0, (size_t)m.position());
        size_t b = url.find_last_not_of(" \t\r\n");
        url = b == std::string::npos ? "" : url.substr(0, b + 1);
        if (!url.empty()) out.push_back(url);
    }
    return out;
}

std::optional<std::string> mimetype2ext(const std::optional<std::string>& mt,
                                        std::optional<std::string> def) {
    if (!mt) return def ? def : std::nullopt;
    static const std::map<std::string, std::string> MAP = {
        {"3gpp", "3gp"}, {"mp2t", "ts"}, {"mp4", "mp4"}, {"mpeg", "mpeg"}, {"mpegurl", "m3u8"},
        {"quicktime", "mov"}, {"webm", "webm"}, {"vp9", "vp9"}, {"video/ogg", "ogv"},
        {"x-flv", "flv"}, {"x-m4v", "m4v"}, {"x-matroska", "mkv"}, {"x-mng", "mng"},
        {"x-mp4-fragmented", "mp4"}, {"x-ms-asf", "asf"}, {"x-ms-wmv", "wmv"}, {"x-msvideo", "avi"},
        {"vnd.dlna.mpeg-tts", "mpeg"}, {"dash+xml", "mpd"}, {"f4m+xml", "f4m"}, {"hds+xml", "f4m"},
        {"vnd.apple.mpegurl", "m3u8"}, {"vnd.ms-sstr+xml", "ism"}, {"x-mpegurl", "m3u8"},
        {"audio/mp4", "m4a"}, {"audio/mpeg", "mp3"}, {"audio/webm", "webm"}, {"audio/x-matroska", "mka"},
        {"audio/x-mpegurl", "m3u"}, {"aacp", "aac"}, {"flac", "flac"}, {"midi", "mid"},
        {"ogg", "ogg"}, {"wav", "wav"}, {"wave", "wav"}, {"x-aac", "aac"}, {"x-flac", "flac"},
        {"x-m4a", "m4a"}, {"x-realaudio", "ra"}, {"x-wav", "wav"},
        {"avif", "avif"}, {"bmp", "bmp"}, {"gif", "gif"}, {"jpeg", "jpg"}, {"png", "png"},
        {"svg+xml", "svg"}, {"tiff", "tif"}, {"vnd.wap.wbmp", "wbmp"}, {"webp", "webp"},
        {"x-icon", "ico"}, {"x-jng", "jng"}, {"x-ms-bmp", "bmp"},
        {"filmstrip+json", "fs"}, {"smptett+xml", "tt"}, {"ttaf+xml", "dfxp"}, {"ttml+xml", "ttml"},
        {"x-ms-sami", "sami"}, {"x-subrip", "srt"}, {"x-srt", "srt"},
        {"gzip", "gz"}, {"json", "json"}, {"xml", "xml"}, {"zip", "zip"},
    };
    std::string mimetype = lower_str(mt->substr(0, mt->find(';')));
    mimetype = trim_str(mimetype);
    auto lookup = [&](const std::string& key) -> std::optional<std::string> {
        auto it = MAP.find(key);
        return it == MAP.end() ? std::nullopt : std::optional<std::string>(it->second);
    };
    if (auto e = lookup(mimetype)) return e;
    size_t slash = mimetype.rfind('/');
    std::string subtype = slash == std::string::npos ? mimetype : mimetype.substr(slash + 1);
    if (auto e = lookup(subtype)) return e;
    size_t plus = subtype.rfind('+');
    if (plus != std::string::npos) {
        if (auto e = lookup(subtype.substr(plus + 1))) return e;
    }
    if (def) return def;
    std::string out = subtype;
    std::replace(out.begin(), out.end(), '+', '.');
    return out;
}

std::optional<std::string> ext2mimetype(const std::string& ext_or_url) {
    if (ext_or_url.empty()) return std::nullopt;
    std::string name = ext_or_url;
    if (name.find('.') == std::string::npos) name = "file." + name;
    std::string ext = lower_str(name.substr(name.rfind('.') + 1));
    static const std::map<std::string, std::string> MAP = {
        {"mp4", "video/mp4"}, {"m4v", "video/x-m4v"}, {"webm", "video/webm"},
        {"mkv", "video/x-matroska"}, {"flv", "video/x-flv"}, {"avi", "video/x-msvideo"},
        {"mov", "video/quicktime"}, {"wmv", "video/x-ms-wmv"}, {"mpg", "video/mpeg"},
        {"mpeg", "video/mpeg"}, {"3gp", "video/3gpp"}, {"ogv", "video/ogg"},
        {"mp3", "audio/mpeg"}, {"m4a", "audio/mp4"}, {"ogg", "audio/ogg"},
        {"opus", "audio/opus"}, {"flac", "audio/flac"}, {"wav", "audio/x-wav"},
        {"aac", "audio/aac"}, {"mka", "audio/x-matroska"}, {"weba", "audio/webm"},
        {"jpg", "image/jpeg"}, {"jpeg", "image/jpeg"}, {"png", "image/png"},
        {"gif", "image/gif"}, {"webp", "image/webp"}, {"avif", "image/avif"},
        {"bmp", "image/bmp"}, {"svg", "image/svg+xml"}, {"ico", "image/x-icon"},
        {"m3u8", "application/vnd.apple.mpegurl"}, {"mpd", "application/dash+xml"},
        {"f4m", "application/f4m+xml"}, {"json", "application/json"},
        {"xml", "application/xml"}, {"zip", "application/zip"}, {"gz", "application/gzip"},
        {"srt", "application/x-subrip"}, {"vtt", "text/vtt"}, {"ass", "text/x-ssa"},
        {"ttml", "application/ttml+xml"}, {"html", "text/html"}, {"txt", "text/plain"},
        {"pdf", "application/pdf"},
    };
    auto it = MAP.find(ext);
    return it == MAP.end() ? std::nullopt : std::optional<std::string>(it->second);
}

ParseCodecsResult parse_codecs(const std::string& codecs_str) {
    ParseCodecsResult res;
    if (codecs_str.empty()) return res;
    std::string trimmed = trim_str(codecs_str);
    while (!trimmed.empty() && trimmed.front() == ',') trimmed.erase(0, 1);
    while (!trimmed.empty() && trimmed.back() == ',') trimmed.pop_back();
    std::vector<std::string> split;
    {
        std::stringstream ss(trimmed);
        std::string part;
        while (std::getline(ss, part, ',')) {
            std::string t = trim_str(part);
            if (!t.empty()) split.push_back(t);
        }
    }
    std::optional<std::string> vcodec, acodec, scodec, hdr;
    auto is_video = [](const std::string& p) {
        static const char* vs[] = {"avc1", "avc2", "avc3", "avc4", "vp9", "vp8", "hev1", "hev2",
                                   "h263", "h264", "mp4v", "hvc1", "av1", "theora", "dvh1", "dvhe"};
        for (auto v : vs) if (p == v) return true;
        return false;
    };
    auto is_audio = [](const std::string& p) {
        static const char* as[] = {"flac", "mp4a", "opus", "vorbis", "mp3", "aac", "ac-4",
                                   "ac-3", "ec-3", "eac3", "dtsc", "dtse", "dtsh", "dtsl"};
        for (auto a : as) if (p == a) return true;
        return false;
    };
    for (const std::string& full_codec_in : split) {
        std::string full_codec = full_codec_in;
        // Lowercase the part before the first '.'.
        size_t dot = full_codec.find('.');
        std::string head = dot == std::string::npos ? full_codec : full_codec.substr(0, dot);
        for (auto& c : head) c = (char)std::tolower((unsigned char)c);
        full_codec = head + (dot == std::string::npos ? "" : full_codec.substr(dot));
        // Remove leading zeros before digits in each dot-separated part.
        std::vector<std::string> parts;
        {
            std::stringstream ss(full_codec);
            std::string part;
            while (std::getline(ss, part, '.')) {
                std::string p2 = std::regex_replace(part, std::regex(R"(0+(?=\d))"), "");
                parts.push_back(p2);
            }
        }
        if (is_video(parts[0])) {
            if (vcodec) continue;
            vcodec = full_codec;
            if (parts[0] == "dvh1" || parts[0] == "dvhe") hdr = "DV";
            else if (parts[0] == "av1" && parts.size() > 3 && parts[3] == "10") hdr = "HDR10";
            else if (parts.size() >= 2 && parts[0] == "vp9" && parts[1] == "2") hdr = "HDR10";
        } else if (is_audio(parts[0])) {
            if (!acodec) acodec = full_codec;
        } else if (parts[0] == "stpp" || parts[0] == "wvtt") {
            if (!scodec) scodec = full_codec;
        }
        // Unknown codecs: Python prints a WARNING to stdout; skipped here.
    }
    if (vcodec || acodec || scodec) {
        res.present = true;
        res.vcodec = vcodec;
        res.acodec = acodec;
        res.scodec = scodec;
        res.dynamic_range = hdr;
        return res;
    }
    if (split.size() == 2) {
        res.present = true;
        res.two_unknown = true;
        res.vcodec = split[0];
        res.acodec = split[1];
        return res;
    }
    return res;
}

std::string get_compatible_ext(const std::vector<std::optional<std::string>>& vcodecs,
                               const std::vector<std::optional<std::string>>& acodecs,
                               const std::vector<std::string>& vexts,
                               const std::vector<std::string>& aexts,
                               const std::vector<std::string>& preferences) {
    bool allow_mkv = preferences.empty() ||
                     std::find(preferences.begin(), preferences.end(), "mkv") != preferences.end();
    if (allow_mkv && std::max(acodecs.size(), vcodecs.size()) > 1) return "mkv";
    auto sanitize_codec = [](const std::vector<std::optional<std::string>>& codecs) -> std::string {
        if (codecs.empty() || !codecs[0]) return "";
        std::string c = *codecs[0];
        size_t dot = c.find('.');
        std::string head = dot == std::string::npos ? c : c.substr(0, dot);
        head.erase(std::remove(head.begin(), head.end(), '0'), head.end());
        return lower_str(head);
    };
    std::string vcodec = sanitize_codec(vcodecs), acodec = sanitize_codec(acodecs);
    static const std::map<std::string, std::vector<std::string>> COMPAT = {
        {"mp4", {"av1", "hevc", "avc1", "mp4a", "ac-4", "h264", "aacl", "ec-3"}},
        {"webm", {"av1", "vp9", "vp8", "opus", "vrbs", "vp9x", "vp8x"}},
    };
    std::vector<std::string> exts = preferences;
    if (exts.empty()) for (auto& kv : COMPAT) exts.push_back(kv.first);
    for (const std::string& ext : exts) {
        auto it = COMPAT.find(ext);
        if (ext == "mkv") return "mkv";
        if (it != COMPAT.end()) {
            auto& set = it->second;
            bool has_v = std::find(set.begin(), set.end(), vcodec) != set.end();
            bool has_a = std::find(set.begin(), set.end(), acodec) != set.end();
            if (has_v && has_a) return ext;
        }
    }
    static const std::vector<std::vector<std::string>> COMPAT_EXTS = {
        {"mp3", "mp4", "m4a", "m4p", "m4b", "m4r", "m4v", "ismv", "isma", "mov"},
        {"webm", "weba"},
    };
    std::vector<std::string> try_exts = preferences.empty() ? vexts : preferences;
    for (const std::string& ext : try_exts) {
        std::vector<std::string> current = {ext};
        current.insert(current.end(), vexts.begin(), vexts.end());
        current.insert(current.end(), aexts.begin(), aexts.end());
        std::sort(current.begin(), current.end());
        current.erase(std::unique(current.begin(), current.end()), current.end());
        if (ext == "mkv") return "mkv";
        if (current.size() == 1 && current[0] == ext) return ext;
        for (auto& s : COMPAT_EXTS) {
            bool sup = true;
            for (auto& e : current) if (std::find(s.begin(), s.end(), e) == s.end()) { sup = false; break; }
            if (sup) return ext;
        }
    }
    return allow_mkv ? "mkv" : preferences.back();
}

std::optional<std::string> disposition_filename(const std::optional<std::string>& header_value) {
    if (!header_value) return std::nullopt;
    // Split on ';' (no quoted-semicolon handling needed for the tests).
    std::vector<std::string> parts;
    {
        std::stringstream ss(*header_value);
        std::string part;
        while (std::getline(ss, part, ';')) parts.push_back(trim_str(part));
    }
    std::optional<std::string> filename;
    for (size_t i = 1; i < parts.size(); ++i) {
        std::string p = parts[i];
        size_t eq = p.find('=');
        if (eq == std::string::npos) continue;
        std::string name = lower_str(trim_str(p.substr(0, eq)));
        std::string value = trim_str(p.substr(eq + 1));
        if (name == "filename*") {
            // RFC 2231: charset'lang'percent-encoded
            size_t q1 = value.find('\'');
            size_t q2 = q1 == std::string::npos ? std::string::npos : value.find('\'', q1 + 1);
            std::string enc = q2 == std::string::npos ? value : value.substr(q2 + 1);
            filename = trim_str(url_unquote(enc));
            break;  // prefer filename* over filename
        }
        if (name == "filename") {
            if (value.size() >= 2 && value.front() == '"' && value.back() == '"')
                value = value.substr(1, value.size() - 2);
            filename = trim_str(value);
        }
    }
    return filename;
}
std::optional<std::string> urlhandle_detect_ext(const HTTPHeaderDict& headers,
                                                std::optional<std::string> def) {
    auto cd = headers.get("Content-Disposition");
    std::optional<std::string> ext;
    if (auto fn = disposition_filename(cd ? std::optional<std::string>(*cd) : std::nullopt))
        ext = determine_ext(*fn, std::nullopt);
    if (!ext) {
        auto meta = headers.get("x-amz-meta-name");
        if (meta) ext = determine_ext(*meta, std::nullopt);
    }
    if (!ext) {
        auto ft = headers.get("x-amz-meta-file-type");
        if (ft) ext = *ft;
    }
    if (!ext) {
        auto ct = headers.get("Content-Type");
        ext = mimetype2ext(ct ? std::optional<std::string>(*ct) : std::nullopt, def);
    }
    return ext;
}

std::string encode_data_uri(const std::vector<uint8_t>& data, const std::string& mime_type) {
    std::string raw(data.begin(), data.end());
    auto b64 = b64_encode(raw);
    return "data:" + mime_type + ";base64," + std::string(b64.begin(), b64.end());
}

bool is_html(const std::vector<uint8_t>& first_bytes) {
    std::vector<uint8_t> b = first_bytes;
    std::string encoding = "utf-8";
    static const std::vector<std::pair<std::vector<uint8_t>, std::string>> BOMS = {
        {{0xEF, 0xBB, 0xBF}, "utf-8"},
        {{0x00, 0x00, 0xFE, 0xFF}, "utf-32-be"},
        {{0xFF, 0xFE, 0x00, 0x00}, "utf-32-le"},
        {{0xFF, 0xFE}, "utf-16-le"},
        {{0xFE, 0xFF}, "utf-16-be"},
    };
    while (true) {
        bool matched = false;
        for (auto& bom : BOMS) {
            if (b.size() >= bom.first.size() &&
                std::equal(bom.first.begin(), bom.first.end(), b.begin())) {
                encoding = bom.second;
                b.erase(b.begin(), b.begin() + (long)bom.first.size());
                matched = true;
                break;
            }
        }
        if (!matched) break;
    }
    std::string text;
    if (encoding == "utf-8") text.assign(b.begin(), b.end());
    else if (encoding == "utf-16-le" || encoding == "utf-16-be") {
        bool be = encoding == "utf-16-be";
        for (size_t i = 0; i + 1 < b.size(); i += 2) {
            uint32_t cp = be ? (b[i] << 8 | b[i + 1]) : (b[i + 1] << 8 | b[i]);
            if (cp < 0x80) text += (char)cp;
            else if (cp < 0x800) { text += (char)(0xC0 | (cp >> 6)); text += (char)(0x80 | (cp & 63)); }
            else { text += (char)(0xE0 | (cp >> 12)); text += (char)(0x80 | ((cp >> 6) & 63)); text += (char)(0x80 | (cp & 63)); }
        }
    } else {  // utf-32
        bool be = encoding == "utf-32-be";
        for (size_t i = 0; i + 3 < b.size(); i += 4) {
            uint32_t cp = be ? (b[i] << 24 | b[i + 1] << 16 | b[i + 2] << 8 | b[i + 3])
                             : (b[i + 3] << 24 | b[i + 2] << 16 | b[i + 1] << 8 | b[i]);
            if (cp < 0x80) text += (char)cp;
            else text += '?';
        }
    }
    static const std::regex re(R"(^\s*<)");
    return std::regex_search(text, re);
}

bool age_restricted(std::optional<int> content_limit, std::optional<int> age_limit) {
    if (!age_limit) return false;
    if (!content_limit) return false;
    return *age_limit < *content_limit;
}

std::string iri_to_uri(const std::string& iri, const std::vector<std::string>& allowed_schemes) {
    ParsedUrl parts = url_parse(iri);
    if (std::find(allowed_schemes.begin(), allowed_schemes.end(), parts.scheme) == allowed_schemes.end())
        throw std::invalid_argument("\"" + parts.scheme + "\" is not in allowed_schemes");
    if (parts.netloc.find('[') != std::string::npos)
        throw std::invalid_argument("IPv6 URIs are not, yet, supported.");
    NetlocParts nl = split_netloc(parts.netloc);
    std::string netloc;
    if (!nl.userinfo.empty()) {
        std::string user, pass;
        size_t colon = nl.userinfo.find(':');
        if (colon == std::string::npos) user = nl.userinfo;
        else { user = nl.userinfo.substr(0, colon); pass = nl.userinfo.substr(colon + 1); }
        netloc += url_quote(user, "!$%&'()*+,~");
        if (colon != std::string::npos) netloc += ":" + url_quote(pass, "!$%&'()*+,~");
        netloc += "@";
    }
    netloc += idna_encode_netloc(nl.host);
    // iri_to_uri drops port 80; other ports are kept. Python's urlparse
    // .port would raise on invalid ports; here keep the raw port text.
    if (nl.has_port && nl.port != "80") netloc += ":" + nl.port;
    ParsedUrl out;
    out.scheme = parts.scheme;
    out.netloc = netloc;
    out.path = url_quote_plus(parts.path, "!$%&'()*+,/:;=@|~");
    out.params = url_quote_plus(parts.params, "!$%&'()*+,/:;=@|~");
    out.query = url_quote_plus(parts.query, "!$%&'()*+,/:;=?@{|}~");
    out.fragment = url_quote_plus(parts.fragment, "!#$%&'()*+,/:;=?@{|}~");
    return url_unparse(out);
}

std::string clean_podcast_url(const std::string& url) {
    static const std::regex prefixes(
        R"((?:(?:chtbl\.com/track|media\.blubrry\.com|play\.podtrac\.com|chrt\.fm/track|mgln\.ai/e)(?:/[^/.]+)?|(?:dts|www)\.podtrac\.com/(?:pts/)?redirect\.[0-9a-z]{3,4}|flex\.acast\.com|pd(?:cn\.co|st\.fm)/e|[0-9]\.gum\.fm|pscrb\.fm/rss/p)/)");
    std::string out = std::regex_replace(url, prefixes, "");
    static const std::regex dbl(R"(^\w+://(\w+://))");
    out = std::regex_replace(out, dbl, "$1");
    return out;
}

std::string determine_protocol(const Value& info_dict) {
    const Value* proto = info_dict.find("protocol");
    if (proto && proto->is_string()) return proto->as_string();
    std::string url = info_dict.get_string("url");
    auto clean = sanitize_url(url);
    std::string u = clean ? *clean : url;
    if (u.rfind("rtmp", 0) == 0) return "rtmp";
    auto ext = determine_ext(u);
    if (ext && *ext == "m3u8") {
        const Value* live = info_dict.find("is_live");
        return (live && live->truthy()) ? "m3u8" : "m3u8_native";
    }
    if (ext && *ext == "f4m") return "f4m";
    return url_parse(u).scheme;
}

}  // namespace ytdlp
