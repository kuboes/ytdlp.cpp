// Port of yt_dlp/utils/networking.py (303 lines). See the header for
// the deliberate differences from Python.
#include "utils_networking.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <random>
#include <regex>
#include <stdexcept>

namespace ytdlp {
namespace {

// ---------- small helpers ----------

std::string to_lower_ascii(std::string s) {
    for (char& c : s) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return s;
}

bool is_ascii_letter(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }

// Python str.title(), ASCII-only approximation.
std::string title_ascii(const std::string& s) {
    std::string out = s;
    bool prev_is_letter = false;
    for (size_t i = 0; i < out.size(); ++i) {
        unsigned char c = static_cast<unsigned char>(out[i]);
        if (is_ascii_letter(out[i])) {
            if (prev_is_letter) {
                if (c >= 'A' && c <= 'Z') out[i] = static_cast<char>(c - 'A' + 'a');
            } else {
                if (c >= 'a' && c <= 'z') out[i] = static_cast<char>(c - 'a' + 'A');
            }
            prev_is_letter = true;
        } else {
            prev_is_letter = false;
        }
    }
    return out;
}

std::string strip_ascii(const std::string& s) {
    const char* ws = " \t\n\r\f\v";
    size_t b = s.find_first_not_of(ws);
    if (b == std::string::npos) return "";
    size_t e = s.find_last_not_of(ws);
    return s.substr(b, e - b + 1);
}

// ---------- UTF-8 helpers (for IDNA / percent-encoding) ----------

// Decode one UTF-8 code point at i; advances i. Returns false on bad input.
bool utf8_decode(const std::string& s, size_t& i, uint32_t& cp) {
    unsigned char c = static_cast<unsigned char>(s[i]);
    if (c < 0x80) {
        cp = c;
        ++i;
        return true;
    }
    int extra;
    uint32_t val;
    if ((c & 0xE0) == 0xC0) {
        extra = 1;
        val = c & 0x1F;
    } else if ((c & 0xF0) == 0xE0) {
        extra = 2;
        val = c & 0x0F;
    } else if ((c & 0xF8) == 0xF0) {
        extra = 3;
        val = c & 0x07;
    } else {
        return false;
    }
    if (i + static_cast<size_t>(extra) >= s.size()) return false;
    for (int k = 1; k <= extra; ++k) {
        unsigned char cc = static_cast<unsigned char>(s[i + k]);
        if ((cc & 0xC0) != 0x80) return false;
        val = (val << 6) | (cc & 0x3F);
    }
    i += extra + 1;
    cp = val;
    return true;
}

void utf8_encode(std::string& out, uint32_t cp) {
    if (cp < 0x80) {
        out += static_cast<char>(cp);
    } else if (cp < 0x800) {
        out += static_cast<char>(0xC0 | (cp >> 6));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    } else if (cp < 0x10000) {
        out += static_cast<char>(0xE0 | (cp >> 12));
        out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    } else {
        out += static_cast<char>(0xF0 | (cp >> 18));
        out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
        out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    }
}

std::vector<uint32_t> utf8_to_codepoints(const std::string& s) {
    std::vector<uint32_t> out;
    size_t i = 0;
    while (i < s.size()) {
        uint32_t cp = 0;
        if (!utf8_decode(s, i, cp)) {
            // Invalid UTF-8: keep the byte as-is (latin-1 style fallback).
            cp = static_cast<unsigned char>(s[i]);
            ++i;
        }
        out.push_back(cp);
    }
    return out;
}

// Nameprep case folding, ASCII + Latin-1 only (Python does full
// NFKC + case folding; see header).
uint32_t nameprep_fold(uint32_t cp) {
    if (cp >= 'A' && cp <= 'Z') return cp + 32;
    if (cp >= 0xC0 && cp <= 0xDE && cp != 0xD7) return cp + 32;  // À-Þ except ×
    return cp;
}

// ---------- Punycode (RFC 3492) ----------

constexpr int kPunyBase = 36, kPunyTmin = 1, kPunyTmax = 26, kPunySkew = 38,
              kPunyDamp = 700, kPunyInitialBias = 72, kPunyInitialN = 128;

char puny_encode_digit(int d) {
    return static_cast<char>(d < 26 ? 'a' + d : '0' + (d - 26));
}

int puny_adapt(int delta, int numpoints, bool firsttime) {
    delta = firsttime ? delta / kPunyDamp : delta / 2;
    delta += delta / numpoints;
    int k = 0;
    while (delta > ((kPunyBase - kPunyTmin) * kPunyTmax) / 2) {
        delta /= (kPunyBase - kPunyTmin);
        k += kPunyBase;
    }
    return k + ((kPunyBase - kPunyTmin + 1) * delta) / (delta + kPunySkew);
}

std::string punycode_encode(const std::vector<uint32_t>& input) {
    std::string output;
    for (uint32_t cp : input) {
        if (cp < 0x80) output += static_cast<char>(cp);
    }
    size_t b = output.size();  // number of basic code points
    size_t h = b;
    if (b > 0 && h < input.size()) output += '-';
    int n = kPunyInitialN;
    int delta = 0;
    int bias = kPunyInitialBias;
    while (h < input.size()) {
        // Find the smallest code point >= n.
        uint32_t m = 0xFFFFFFFF;
        for (uint32_t cp : input) {
            if (cp >= static_cast<uint32_t>(n) && cp < m) m = cp;
        }
        delta += static_cast<int>((m - static_cast<uint32_t>(n)) * (h + 1));
        n = static_cast<int>(m);
        for (uint32_t cp : input) {
            if (cp < static_cast<uint32_t>(n)) {
                ++delta;
            } else if (cp == static_cast<uint32_t>(n)) {
                int q = delta;
                for (int k = kPunyBase;; k += kPunyBase) {
                    int t = k <= bias ? kPunyTmin : (k >= bias + kPunyTmax ? kPunyTmax : k - bias);
                    if (q < t) break;
                    output += puny_encode_digit(t + (q - t) % (kPunyBase - t));
                    q = (q - t) / (kPunyBase - t);
                }
                output += puny_encode_digit(q);
                bias = puny_adapt(delta, static_cast<int>(h) + 1, h == b);
                delta = 0;
                ++h;
            }
        }
        ++delta;
        ++n;
    }
    return output;
}

// One label of str.encode('idna') (CPython encodings/idna.py ToASCII).
// Throws std::runtime_error ("label empty or too long") like Python's
// UnicodeError for empty / over-long labels.
std::string idna_label(const std::string& label) {
    bool all_ascii = true;
    for (unsigned char c : label) {
        if (c >= 0x80) all_ascii = false;
    }
    if (all_ascii) {
        if (label.empty() || label.size() > 63) {
            throw std::runtime_error("label empty or too long");
        }
        return label;
    }
    std::vector<uint32_t> cps = utf8_to_codepoints(label);
    for (uint32_t& cp : cps) cp = nameprep_fold(cp);
    bool now_ascii = true;
    for (uint32_t cp : cps) {
        if (cp >= 0x80) now_ascii = false;
    }
    std::string out;
    if (now_ascii) {
        for (uint32_t cp : cps) out += static_cast<char>(cp);
    } else {
        out = "xn--" + punycode_encode(cps);
    }
    if (out.empty() || out.size() > 63) {
        throw std::runtime_error("label empty or too long");
    }
    return out;
}

std::string idna_encode(const std::string& netloc) {
    if (netloc.empty()) return netloc;
    std::string out;
    size_t start = 0;
    while (true) {
        size_t dot = netloc.find('.', start);
        std::string label = netloc.substr(start, dot == std::string::npos
                                                      ? std::string::npos
                                                      : dot - start);
        bool last = dot == std::string::npos;
        if (label.empty()) {
            if (!last) throw std::runtime_error("label empty or too long");
            // Trailing empty label (root): kept as-is.
        } else {
            out += idna_label(label);
        }
        if (last) break;
        out += '.';
        start = dot + 1;
    }
    return out;
}

// ---------- URL parsing (urllib.parse.urlsplit / urlparse / urlunsplit) ----------

// _splittype: ^([^/:]+):(.*)$ -- scheme is lowercased.
bool split_type(const std::string& url, std::string& scheme, std::string& rest) {
    size_t colon = url.find(':');
    if (colon == std::string::npos) return false;
    std::string before = url.substr(0, colon);
    if (before.empty()) return false;
    for (char c : before) {
        if (c == '/' || c == ':') return false;
    }
    scheme = to_lower_ascii(before);
    rest = url.substr(colon + 1);
    return true;
}

struct UrlParts {
    std::string scheme, netloc, path, params, query, fragment;
};

// urlsplit, then _splitparams on the path (urlparse).
UrlParts urlparse(const std::string& raw_url) {
    // urlsplit strips \t \r \n anywhere.
    std::string url;
    for (char c : raw_url) {
        if (c != '\t' && c != '\r' && c != '\n') url += c;
    }
    UrlParts p;
    std::string rest = url;
    std::string scheme;
    if (split_type(url, scheme, rest)) {
        p.scheme = scheme;
    } else {
        rest = url;
    }
    if (rest.size() >= 2 && rest[0] == '/' && rest[1] == '/') {
        size_t end = rest.find_first_of("/?#", 2);
        p.netloc = rest.substr(2, end == std::string::npos ? std::string::npos : end - 2);
        rest = end == std::string::npos ? "" : rest.substr(end);
    }
    std::string path = rest;
    if (true) {
        size_t hash = path.find('#');
        if (hash != std::string::npos) {
            p.fragment = path.substr(hash + 1);
            path = path.substr(0, hash);
        }
        size_t q = path.find('?');
        if (q != std::string::npos) {
            p.query = path.substr(q + 1);
            path = path.substr(0, q);
        }
    }
    // _splitparams: first ';' after the last '/'.
    size_t slash = path.rfind('/');
    size_t semi = std::string::npos;
    if (slash != std::string::npos) {
        semi = path.find(';', slash);
    } else {
        semi = path.find(';');
    }
    if (semi != std::string::npos) {
        p.params = path.substr(semi + 1);
        p.path = path.substr(0, semi);
    } else {
        p.path = path;
    }
    return p;
}

bool uses_netloc(const std::string& scheme) {
    static const char* kSchemes[] = {"", "ftp", "http", "gopher", "nntp", "telnet", "imap",
                                     "wais", "file", "mms", "https", "shttp", "snews",
                                     "prospero", "rtsp", "rtspu", "rsync", "svn", "svn+ssh",
                                     "git", "git+ssh", "ws", "wss"};
    for (const char* s : kSchemes) {
        if (scheme == s) return true;
    }
    return false;
}

std::string urlunsplit(const UrlParts& p) {
    std::string url = p.path;
    if (!p.params.empty()) url += ";" + p.params;
    if (!p.netloc.empty() ||
        (!p.scheme.empty() && uses_netloc(p.scheme) && url.compare(0, 2, "//") != 0)) {
        if (!url.empty() && url[0] != '/') url = "/" + url;
        url = "//" + p.netloc + url;
    }
    if (!p.scheme.empty()) url = p.scheme + ":" + url;
    if (!p.query.empty()) url += "?" + p.query;
    if (!p.fragment.empty()) url += "#" + p.fragment;
    return url;
}

// hostname / port of a parsed URL (urllib.parse .hostname / .port).
// hostname is lowercased; port is nullopt when absent.
std::pair<std::string, std::optional<int>> split_hostname_port(const std::string& netloc) {
    std::string hostport = netloc;
    size_t at = hostport.rfind('@');
    if (at != std::string::npos) hostport = hostport.substr(at + 1);
    std::string hostname;
    std::optional<int> port;
    if (!hostport.empty() && hostport[0] == '[') {
        size_t close = hostport.find(']');
        if (close == std::string::npos) {
            hostname = hostport;  // invalid IPv6; Python raises, we keep it raw
        } else {
            hostname = hostport.substr(0, close + 1);
            if (close + 1 < hostport.size() && hostport[close + 1] == ':') {
                std::string ps = hostport.substr(close + 2);
                if (!ps.empty()) {
                    port = std::stoi(ps);  // may throw; Python raises ValueError too
                }
            }
        }
    } else {
        size_t colon = hostport.rfind(':');
        if (colon != std::string::npos) {
            std::string ps = hostport.substr(colon + 1);
            bool all_digits = !ps.empty();
            for (char c : ps) {
                if (!std::isdigit(static_cast<unsigned char>(c))) all_digits = false;
            }
            if (all_digits) {
                port = std::stoi(ps);
                hostname = hostport.substr(0, colon);
            } else if (ps.empty()) {
                hostname = hostport.substr(0, colon);
            } else {
                // .port raises ValueError in Python for a non-numeric port.
                throw std::invalid_argument("Port could not be cast to integer value as '" + ps + "'");
            }
        } else {
            hostname = hostport;
        }
    }
    // Strip IPv6 brackets for .hostname.
    if (hostname.size() >= 2 && hostname.front() == '[' && hostname.back() == ']') {
        hostname = hostname.substr(1, hostname.size() - 2);
    }
    return {to_lower_ascii(hostname), port};
}

int default_port(const std::string& scheme) {
    if (scheme == "http") return 80;
    if (scheme == "https") return 443;
    return -1;
}

// urllib.request._splitport(host): ^(.*):([0-9]*)$.
std::pair<std::string, std::optional<std::string>> splitport(const std::string& host) {
    static const std::regex kRe("^(.*):([0-9]*)$");
    std::smatch m;
    if (std::regex_match(host, m, kRe)) {
        std::string port = m[2].str();
        if (!port.empty()) return {m[1].str(), port};
    }
    return {host, std::nullopt};
}

}  // namespace

ParsedUrl url_parse(const std::string& raw_url) {
    UrlParts p = urlparse(raw_url);
    return ParsedUrl{p.scheme, p.netloc, p.path, p.params, p.query, p.fragment};
}
std::string url_unparse(const ParsedUrl& p) {
    UrlParts q{p.scheme, p.netloc, p.path, p.params, p.query, p.fragment};
    return urlunsplit(q);
}
std::string idna_encode_netloc(const std::string& netloc) {
    return idna_encode(netloc);
}

// ---------- HTTPHeaderDict ----------

std::string HTTPHeaderDict::title_case(const std::string& key) { return title_ascii(key); }

HTTPHeaderDict::HTTPHeaderDict(const std::vector<std::pair<std::string, std::string>>& items) {
    update(items);
}

HTTPHeaderDict::HTTPHeaderDict(const std::map<std::string, std::string>& items) { update(items); }

int HTTPHeaderDict::find(const std::string& canonical) const {
    for (size_t i = 0; i < entries_.size(); ++i) {
        if (entries_[i].first == canonical) return static_cast<int>(i);
    }
    return -1;
}

std::vector<std::pair<std::string, std::string>> HTTPHeaderDict::sensitive() const {
    std::vector<std::pair<std::string, std::string>> out;
    for (const auto& e : entries_) {
        std::string orig = e.first;
        for (const auto& o : original_keys_) {
            if (o.first == e.first) orig = o.second;
        }
        out.emplace_back(orig, e.second);
    }
    return out;
}

bool HTTPHeaderDict::contains(const std::string& key) const {
    return find(title_case(key)) >= 0;
}

std::optional<std::string> HTTPHeaderDict::get(const std::string& key) const {
    int i = find(title_case(key));
    if (i < 0) return std::nullopt;
    return entries_[static_cast<size_t>(i)].second;
}

std::string HTTPHeaderDict::get(const std::string& key, const std::string& default_value) const {
    auto v = get(key);
    return v.has_value() ? *v : default_value;
}

std::string HTTPHeaderDict::operator[](const std::string& key) const {
    int i = find(title_case(key));
    if (i < 0) throw std::out_of_range("header not present: " + key);
    return entries_[static_cast<size_t>(i)].second;
}

void HTTPHeaderDict::set(const std::string& key, const std::string& value) {
    std::string canon = title_case(key);
    std::string v = strip_ascii(value);
    int i = find(canon);
    if (i >= 0) {
        entries_[static_cast<size_t>(i)].second = v;
        for (auto& o : original_keys_) {
            if (o.first == canon) o.second = key;
        }
    } else {
        entries_.emplace_back(canon, v);
        original_keys_.emplace_back(canon, key);
    }
}

void HTTPHeaderDict::erase(const std::string& key) {
    std::string canon = title_case(key);
    int i = find(canon);
    if (i < 0) throw std::out_of_range("header not present: " + key);
    entries_.erase(entries_.begin() + i);
    for (auto it = original_keys_.begin(); it != original_keys_.end(); ++it) {
        if (it->first == canon) {
            original_keys_.erase(it);
            break;
        }
    }
}

std::optional<std::string> HTTPHeaderDict::pop(const std::string& key) {
    std::string canon = title_case(key);
    int i = find(canon);
    if (i < 0) return std::nullopt;
    std::string v = entries_[static_cast<size_t>(i)].second;
    entries_.erase(entries_.begin() + i);
    for (auto it = original_keys_.begin(); it != original_keys_.end(); ++it) {
        if (it->first == canon) {
            original_keys_.erase(it);
            break;
        }
    }
    return v;
}

std::string HTTPHeaderDict::pop(const std::string& key, const std::string& default_value) {
    auto v = pop(key);
    return v.has_value() ? *v : default_value;
}

std::pair<std::string, std::string> HTTPHeaderDict::popitem() {
    if (entries_.empty()) throw std::out_of_range("popitem(): empty HTTPHeaderDict");
    auto kv = sensitive().back();
    std::string canon = entries_.back().first;
    entries_.pop_back();
    for (auto it = original_keys_.begin(); it != original_keys_.end(); ++it) {
        if (it->first == canon) {
            original_keys_.erase(it);
            break;
        }
    }
    return kv;
}

std::string HTTPHeaderDict::setdefault(const std::string& key, const std::string& default_value) {
    std::string canon = title_case(key);
    if (find(canon) >= 0) return (*this)[key];
    // Python title-cases the key first, then assigns with the titled key,
    // so the sensitive spelling is the titled one.
    std::string v = default_value.empty() ? "" : default_value;
    set(canon, v);
    return (*this)[key];
}

void HTTPHeaderDict::clear() {
    entries_.clear();
    original_keys_.clear();
}

HTTPHeaderDict HTTPHeaderDict::copy() const {
    HTTPHeaderDict out;
    out.entries_ = entries_;
    out.original_keys_ = original_keys_;
    return out;
}

void HTTPHeaderDict::update(const HTTPHeaderDict& other) {
    for (const auto& kv : other.sensitive()) set(kv.first, kv.second);
}

void HTTPHeaderDict::update(const std::map<std::string, std::string>& other) {
    for (const auto& kv : other) set(kv.first, kv.second);
}

void HTTPHeaderDict::update(const std::vector<std::pair<std::string, std::string>>& items) {
    for (const auto& kv : items) set(kv.first, kv.second);
}

HTTPHeaderDict HTTPHeaderDict::operator|(const HTTPHeaderDict& other) const {
    HTTPHeaderDict out = copy();
    out.update(other);
    return out;
}

HTTPHeaderDict HTTPHeaderDict::operator|(const std::map<std::string, std::string>& other) const {
    HTTPHeaderDict out = copy();
    out.update(other);
    return out;
}

HTTPHeaderDict& HTTPHeaderDict::operator|=(const HTTPHeaderDict& other) {
    update(other);
    return *this;
}

HTTPHeaderDict& HTTPHeaderDict::operator|=(const std::map<std::string, std::string>& other) {
    update(other);
    return *this;
}

HTTPHeaderDict operator|(const std::map<std::string, std::string>& lhs, const HTTPHeaderDict& rhs) {
    HTTPHeaderDict out(lhs);
    out.update(rhs);
    return out;
}

// ---------- random_user_agent / std_headers ----------

std::string random_user_agent() {
    static const char* kTmpl =
        "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) "
        "Chrome/%d.0.0.0 Safari/537.36";
    static thread_local std::mt19937 rng(std::random_device{}());
    std::uniform_int_distribution<int> dist(152, 158);
    char buf[256];
    std::snprintf(buf, sizeof(buf), kTmpl, dist(rng));
    return buf;
}

HTTPHeaderDict std_headers() {
    return HTTPHeaderDict(std::vector<std::pair<std::string, std::string>>{
        {"User-Agent", random_user_agent()},
        {"Accept", "text/html,application/xhtml+xml,application/xml;q=0.9,*/*;q=0.8"},
        {"Accept-Language", "en-us,en;q=0.5"},
        {"Sec-Fetch-Mode", "navigate"},
    });
}

// ---------- clean_proxies / clean_headers ----------

std::optional<std::string> parse_proxy_scheme(const std::string& proxy) {
    // urllib.request._parse_proxy, scheme only.
    std::string scheme, rest;
    if (!split_type(proxy, scheme, rest)) {
        return std::nullopt;  // authority form, no scheme
    }
    if (rest.empty() || rest[0] != '/') {
        return std::nullopt;  // _splittype matched but no '//': authority
    }
    if (rest.size() < 2 || rest[1] != '/') {
        throw std::invalid_argument("proxy URL with no authority: '" + proxy + "'");
    }
    return scheme;
}

namespace {
std::string remove_start(const std::string& s, const std::string& start) {
    if (s.compare(0, start.size(), start) == 0) return s.substr(start.size());
    return s;
}
}  // namespace

void clean_proxies(std::map<std::string, std::optional<std::string>>& proxies,
                   HTTPHeaderDict& headers) {
    std::optional<std::string> req_proxy = headers.pop("Ytdl-Request-Proxy");
    if (req_proxy.has_value() && !req_proxy->empty()) {
        proxies.clear();
        proxies["all"] = req_proxy;
    }
    for (auto& kv : proxies) {
        const std::string& proxy_key = kv.first;
        std::optional<std::string>& proxy_url = kv.second;
        if (proxy_url.has_value() && *proxy_url == "__noproxy__") {
            proxy_url = std::nullopt;
            continue;
        }
        if (proxy_key == "no") continue;
        if (!proxy_url.has_value()) continue;
        std::optional<std::string> proxy_scheme;
        try {
            proxy_scheme = parse_proxy_scheme(*proxy_url);
        } catch (const std::invalid_argument&) {
            continue;  // ignore invalid proxy URLs
        }
        if (!proxy_scheme.has_value()) {
            proxy_url = "http://" + remove_start(*proxy_url, "//");
        }
        if (proxy_scheme.has_value() && *proxy_scheme == "socks5") {
            size_t pos = proxy_url->find("://");
            proxy_url = "socks5h" + proxy_url->substr(pos);
        } else if (proxy_scheme.has_value() && *proxy_scheme == "socks") {
            size_t pos = proxy_url->find("://");
            proxy_url = "socks4" + proxy_url->substr(pos);
        }
    }
}

void clean_headers(HTTPHeaderDict& headers) {
    if (headers.contains("Youtubedl-No-Compression")) {
        headers.erase("Youtubedl-No-Compression");
        headers.set("Accept-Encoding", "identity");
    }
    headers.pop("Ytdl-socks-proxy");
}

// ---------- URL helpers ----------

std::string remove_dot_segments(const std::string& path) {
    if (path.find("/.") == std::string::npos && path.compare(0, 1, ".") != 0) {
        return path;
    }
    std::vector<std::string> output;
    std::vector<std::string> segments;
    size_t start = 0;
    while (true) {
        size_t slash = path.find('/', start);
        if (slash == std::string::npos) {
            segments.push_back(path.substr(start));
            break;
        }
        segments.push_back(path.substr(start, slash - start));
        start = slash + 1;
    }
    for (const std::string& s : segments) {
        if (s == ".") {
            continue;
        } else if (s == "..") {
            if (!output.empty()) {
                output.pop_back();
                if (output.empty()) output.emplace_back("");
            }
        } else {
            output.push_back(s);
        }
    }
    if (!segments.empty() && (segments.back() == "." || segments.back() == "..")) {
        output.emplace_back("");
    }
    std::string out;
    for (size_t i = 0; i < output.size(); ++i) {
        if (i) out += '/';
        out += output[i];
    }
    return out;
}

std::string escape_rfc3986(const std::string& s) {
    // urllib.parse.quote(s, safe="% /;:@&=+$,!~*'()?#[]"); alphanumerics
    // and "_.-~" are always safe.
    static const std::string kSafe = "%/;:@&=+$,!~*'()?#[]";
    static const char* kHex = "0123456789ABCDEF";
    std::string out;
    for (size_t i = 0; i < s.size();) {
        unsigned char c = static_cast<unsigned char>(s[i]);
        bool safe = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                    (c >= '0' && c <= '9') || c == '_' || c == '.' || c == '-' || c == '~' ||
                    kSafe.find(static_cast<char>(c)) != std::string::npos;
        if (safe) {
            out += static_cast<char>(c);
            ++i;
        } else {
            out += '%';
            out += kHex[c >> 4];
            out += kHex[c & 0xF];
            ++i;
        }
    }
    return out;
}

std::string normalize_url(const std::string& url) {
    UrlParts parsed = urlparse(url);
    std::string path = remove_dot_segments(parsed.path);
    if (parsed.scheme == "file" && path.compare(0, 2, "//") == 0 &&
        parsed.path.compare(0, 2, "//") != 0) {
        // Strip leading slashes, keep one.
        size_t first = path.find_first_not_of('/');
        path = "/" + (first == std::string::npos ? "" : path.substr(first));
    }
    UrlParts normalized = parsed;
    normalized.netloc = idna_encode(parsed.netloc);
    normalized.path = escape_rfc3986(path);
    normalized.params = escape_rfc3986(parsed.params);
    normalized.query = escape_rfc3986(parsed.query);
    normalized.fragment = escape_rfc3986(parsed.fragment);
    std::string out = urlunsplit(normalized);
    if (normalized.scheme == "file" && normalized.netloc.empty() &&
        normalized.path.compare(0, 2, "//") == 0 &&
        out.compare(7, normalized.path.size(), normalized.path) != 0) {
        size_t pos = out.find("file:");
        if (pos != std::string::npos) out.replace(pos, 5, "file://");
    }
    return out;
}

// ---------- select_proxy / proxy_bypass ----------

bool proxy_bypass_environment(const std::string& hostport, const std::string& no_proxy) {
    if (no_proxy == "*") return true;
    std::string host = to_lower_ascii(hostport);
    auto [hostonly, port] = splitport(host);
    (void)port;
    size_t start = 0;
    while (true) {
        size_t comma = no_proxy.find(',', start);
        std::string name = no_proxy.substr(start, comma == std::string::npos
                                                       ? std::string::npos
                                                       : comma - start);
        name = strip_ascii(name);
        if (!name.empty()) {
            size_t dot = name.find_first_not_of('.');
            name = dot == std::string::npos ? "" : name.substr(dot);
            name = to_lower_ascii(name);
            if (hostonly == name || host == name) return true;
            std::string dotted = "." + name;
            if (hostonly.size() >= dotted.size() &&
                hostonly.compare(hostonly.size() - dotted.size(), dotted.size(), dotted) == 0) {
                return true;
            }
            if (host.size() >= dotted.size() &&
                host.compare(host.size() - dotted.size(), dotted.size(), dotted) == 0) {
                return true;
            }
        }
        if (comma == std::string::npos) break;
        start = comma + 1;
    }
    return false;
}

std::optional<std::string> select_proxy(
    const std::string& url,
    const std::map<std::string, std::optional<std::string>>& proxies) {
    UrlParts parts = urlparse(url);
    auto [hostname, port] = split_hostname_port(parts.netloc);
    std::string hostport = hostname;
    if (port.has_value()) hostport += ":" + std::to_string(*port);
    auto no_it = proxies.find("no");
    if (no_it != proxies.end()) {
        if (!no_it->second.has_value()) {
            // Python raises AttributeError here (None.split).
            throw std::invalid_argument("select_proxy: proxies['no'] is None");
        }
        if (proxy_bypass_environment(hostport, *no_it->second)) return std::nullopt;
        // proxy_bypass(): system settings (macOS/Windows only); always
        // False on Linux.
    }
    std::string scheme = parts.scheme.empty() ? "http" : parts.scheme;
    auto it = proxies.find(scheme);
    if (it != proxies.end() && it->second.has_value()) return it->second;
    auto all_it = proxies.find("all");
    if (all_it != proxies.end() && all_it->second.has_value()) return all_it->second;
    return std::nullopt;
}

bool should_strip_sensitive_headers(const std::string& old_url, const std::string& new_url) {
    UrlParts old_p = urlparse(old_url);
    UrlParts new_p = urlparse(new_url);
    auto [old_host, old_port_opt] = split_hostname_port(old_p.netloc);
    auto [new_host, new_port_opt] = split_hostname_port(new_p.netloc);
    int old_port = old_port_opt.has_value() ? *old_port_opt : default_port(old_p.scheme);
    int new_port = new_port_opt.has_value() ? *new_port_opt : default_port(new_p.scheme);
    if (old_host != new_host) return true;
    if (old_p.scheme != new_p.scheme &&
        !(old_p.scheme == "http" && new_p.scheme == "https")) {
        return true;
    }
    if (old_port != new_port &&
        !(old_port == default_port("http") && new_port == default_port("https"))) {
        return true;
    }
    return false;
}

}  // namespace ytdlp
