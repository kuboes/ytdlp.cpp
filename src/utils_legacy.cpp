// See utils_legacy.hpp for the porting notes.
#include "utils_legacy.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <random>
#include <stdexcept>
#include <system_error>

#include <openssl/evp.h>
#include <openssl/hmac.h>
#include <sys/utsname.h>

#include "cookies.hpp"
#include "utils_str.hpp"

namespace ytdlp {
namespace fs = std::filesystem;

// ---- _deprecated.py ----

std::vector<int> bytes_to_intlist(const std::vector<uint8_t>& bs) {
    std::vector<int> out;
    out.reserve(bs.size());
    for (uint8_t b : bs) out.push_back(b);
    return out;
}

std::vector<uint8_t> intlist_to_bytes(const std::vector<int>& xs) {
    std::vector<uint8_t> out;
    out.reserve(xs.size());
    for (int x : xs) out.push_back(static_cast<uint8_t>(x));
    return out;
}

// json.dumps with Python defaults: separators (', ', ': '),
// ensure_ascii=True (non-ASCII -> \uXXXX, surrogate pairs above BMP).
static void append_python_json_string(std::string& out, const std::string& s) {
    static const char* kHex = "0123456789abcdef";
    out += '"';
    size_t i = 0;
    auto append_u = [&](unsigned cp) {
        out += "\\u";
        out += kHex[(cp >> 12) & 0xF];
        out += kHex[(cp >> 8) & 0xF];
        out += kHex[(cp >> 4) & 0xF];
        out += kHex[cp & 0xF];
    };
    while (i < s.size()) {
        unsigned char c = static_cast<unsigned char>(s[i]);
        if (c < 0x80) {
            switch (c) {
                case '"': out += "\\\""; break;
                case '\\': out += "\\\\"; break;
                case '\b': out += "\\b"; break;
                case '\f': out += "\\f"; break;
                case '\n': out += "\\n"; break;
                case '\r': out += "\\r"; break;
                case '\t': out += "\\t"; break;
                default:
                    if (c < 0x20) append_u(c);
                    else out += static_cast<char>(c);
            }
            ++i;
            continue;
        }
        // Decode one UTF-8 code point, then \uXXXX (surrogate pair if needed).
        unsigned cp = 0;
        int extra = 0;
        if ((c & 0xE0) == 0xC0) { cp = c & 0x1F; extra = 1; }
        else if ((c & 0xF0) == 0xE0) { cp = c & 0x0F; extra = 2; }
        else if ((c & 0xF8) == 0xF0) { cp = c & 0x07; extra = 3; }
        else { append_u(0xFFFD); ++i; continue; }
        bool ok = true;
        for (int k = 1; k <= extra; ++k) {
            if (i + k >= s.size() ||
                (static_cast<unsigned char>(s[i + k]) & 0xC0) != 0x80) { ok = false; break; }
            cp = (cp << 6) | (static_cast<unsigned char>(s[i + k]) & 0x3F);
        }
        if (!ok) { append_u(0xFFFD); ++i; continue; }
        i += (size_t)extra + 1;
        if (cp >= 0x10000) {
            unsigned v = cp - 0x10000;
            append_u(0xD800 + (v >> 10));
            append_u(0xDC00 + (v & 0x3FF));
        } else {
            append_u(cp);
        }
    }
    out += '"';
}

static std::string python_json_dumps(const Value& v) {
    switch (v.type()) {
        case Value::Type::Null: return "null";
        case Value::Type::Bool: return v.as_bool() ? "true" : "false";
        case Value::Type::Number: {
            double d = v.as_number();
            if (d == (long long)d) return std::to_string((long long)d);
            char buf[40];
            std::snprintf(buf, sizeof(buf), "%.17g", d);
            return buf;
        }
        case Value::Type::String: {
            std::string out;
            append_python_json_string(out, v.as_string());
            return out;
        }
        case Value::Type::Array: {
            std::string out = "[";
            bool first = true;
            for (const auto& el : v.as_array()) {
                if (!first) out += ", ";
                first = false;
                out += python_json_dumps(el);
            }
            return out + "]";
        }
        case Value::Type::Object: {
            std::string out = "{";
            bool first = true;
            for (const auto& kv : v.as_object()) {
                if (!first) out += ", ";
                first = false;
                append_python_json_string(out, kv.first);
                out += ": ";
                out += python_json_dumps(kv.second);
            }
            return out + "}";
        }
    }
    return "null";
}

std::string jwt_encode_hs256(const Value& payload, const std::string& key,
                             const Value& headers) {
    Value header_data = Value::object({{"alg", Value("HS256")}, {"typ", Value("JWT")}});
    if (headers.is_object() && !headers.as_object().empty()) {
        bool has_alg = headers.find("alg") != nullptr, has_typ = headers.find("typ") != nullptr;
        if (has_alg && has_typ) header_data = headers;
        else {
            for (auto& kv : headers.as_object()) header_data.set(kv.first, kv.second);
        }
    }
    // Standard base64 WITH padding (base64.b64encode), unlike jwt_encode.
    std::string header_json = python_json_dumps(header_data);
    std::string payload_json = python_json_dumps(payload);
    std::string header_b64 = base64_encode_bytes(
        std::vector<uint8_t>(header_json.begin(), header_json.end()));
    std::string payload_b64 = base64_encode_bytes(
        std::vector<uint8_t>(payload_json.begin(), payload_json.end()));
    std::string msg = header_b64 + "." + payload_b64;
    unsigned char sig[EVP_MAX_MD_SIZE];
    unsigned int sig_len = 0;
    HMAC(EVP_sha256(), key.data(), (int)key.size(),
         reinterpret_cast<const unsigned char*>(msg.data()), msg.size(), sig, &sig_len);
    std::string sig_b64 = base64_encode_bytes(std::vector<uint8_t>(sig, sig + sig_len));
    return msg + "." + sig_b64;
}

bool make_dir(const std::string& path,
              const std::function<void(const std::string&)>& to_screen) {
    // make_parent_dirs(path): makedirs(dirname(path), exist_ok=True).
    std::error_code ec;
    fs::path parent = fs::path(path).parent_path();
    if (!parent.empty()) {
        fs::create_directories(parent, ec);
        if (ec) {
            if (to_screen)
                to_screen("Unable to create directory: " + ec.message());
            return false;
        }
    }
    return true;
}

int number_of_digits(long long number) {
    return (int)std::to_string(number).size();
}

std::string random_uuidv4() {
    std::random_device rd;
    std::mt19937_64 gen(rd());
    std::uniform_int_distribution<unsigned long long> dist;
    unsigned long long hi = dist(gen), lo = dist(gen);
    // version 4 (bits 12-15 of time_hi) and variant (bits 6-7 of clock_seq_hi).
    hi = (hi & 0xFFFFFFFFFFFF0FFFULL) | 0x0000000000004000ULL;
    lo = (lo & 0x3FFFFFFFFFFFFFFFULL) | 0x8000000000000000ULL;
    char buf[40];
    std::snprintf(buf, sizeof(buf),
                  "%08llx-%04llx-%04llx-%04llx-%012llx",
                  (unsigned long long)(hi >> 32),
                  (unsigned long long)((hi >> 16) & 0xFFFF),
                  (unsigned long long)(hi & 0xFFFF),
                  (unsigned long long)(lo >> 48),
                  (unsigned long long)(lo & 0xFFFFFFFFFFFFULL));
    return buf;
}

std::string encode_argument(const std::string& s) { return s; }

unsigned long long bytes_to_long(const std::vector<uint8_t>& s) {
    if (s.size() > 8)
        throw std::overflow_error("bytes_to_long: more than 8 bytes");
    unsigned long long n = 0;
    for (uint8_t b : s) n = (n << 8) | b;
    return n;
}

std::vector<uint8_t> long_to_bytes(unsigned long long n, int blocksize) {
    if (n == 0)
        return blocksize > 0 ? std::vector<uint8_t>((size_t)blocksize, 0)
                             : std::vector<uint8_t>{0};
    std::vector<uint8_t> out;
    while (n > 0) {
        out.push_back(static_cast<uint8_t>(n & 0xFF));
        n >>= 8;
    }
    std::reverse(out.begin(), out.end());
    if (blocksize > 0) {
        size_t rem = out.size() % (size_t)blocksize;
        if (rem != 0) out.insert(out.begin(), (size_t)blocksize - rem, 0);
    }
    return out;
}

// ---- _legacy.py ----

long long decode_base(const std::string& value, const std::string& digits) {
    return decode_base_n(value, 0, digits);
}

std::string platform_name() {
    struct utsname u;
    if (uname(&u) != 0) return "unknown";
    return std::string(u.sysname) + "-" + u.release + "-" + u.machine;
}

std::string get_subprocess_encoding() { return "UTF-8"; }

Value traverse_dict(const Value& dictn, const TravPath& keys, bool casesense) {
    TraverseOptions opts;
    opts.casesense = casesense;
    opts.traverse_string = true;
    // is_user_input=True has no C++ equivalent; TraverseOptions covers
    // the casesense / traverse_string parts.
    return traverse_obj(dictn, keys, opts);
}

std::map<std::string, PluginClass> load_plugins(PluginSystem& system, const std::string& name,
                                                const std::string& suffix,
                                                std::map<std::string, PluginClass>& ns) {
    (void)suffix;  // the suffix comes from the spec registered in `system`
    auto ret = system.load_plugins(name);
    for (const auto& [k, v] : ret) ns[k] = v;
    return ret;
}

void register_socks_protocols() {}

std::map<std::string, std::string> handle_youtubedl_headers(
    const std::map<std::string, std::string>& headers) {
    bool has_marker = false;
    for (const auto& [k, v] : headers) {
        (void)v;
        if (k == "Youtubedl-no-compression") has_marker = true;
    }
    if (!has_marker) return headers;
    std::map<std::string, std::string> out;
    for (const auto& [k, v] : headers) {
        std::string lower = k;
        std::transform(lower.begin(), lower.end(), lower.begin(),
                       [](unsigned char c) { return std::tolower(c); });
        if (lower == "accept-encoding") continue;
        if (k == "Youtubedl-no-compression") continue;
        out[k] = v;
    }
    return out;
}

std::string request_to_url(const std::string& url) { return url; }

std::string encode_filename(const std::string& s, bool) { return s; }
std::string decode_filename(const std::string& b, bool) { return b; }
std::string decode_argument(const std::string& b) { return b; }

std::optional<std::string> decode_option(const std::optional<std::string>& optval) {
    return optval;
}

std::string error_to_compat_str(const std::exception& err) { return err.what(); }

}  // namespace ytdlp
