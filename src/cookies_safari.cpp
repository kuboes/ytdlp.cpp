// Port of yt_dlp/cookies.py: DataParser + Safari binarycookies parsing.
#include "cookies.hpp"

#include <cmath>
#include <cstring>
#include <fstream>

namespace ytdlp {

// ---- DataParser --------------------------------------------------------------
Bytes DataParser::read_bytes(size_t n) {
    if (cursor_ + n > data_.size()) throw ParserError("reached end of input");
    Bytes out(data_.begin() + (long)cursor_, data_.begin() + (long)(cursor_ + n));
    cursor_ += n;
    return out;
}
void DataParser::expect_bytes(const Bytes& expected, const std::string& message) {
    Bytes v = read_bytes(expected.size());
    if (v != expected) {
        throw ParserError("unexpected value (" + message + ")");
    }
}
static uint32_t unpack_u32(const Bytes& b, bool be) {
    if (be) return ((uint32_t)b[0] << 24) | ((uint32_t)b[1] << 16) | ((uint32_t)b[2] << 8) | b[3];
    return (uint32_t)b[0] | ((uint32_t)b[1] << 8) | ((uint32_t)b[2] << 16) | ((uint32_t)b[3] << 24);
}
static double unpack_f64(const Bytes& b, bool be) {
    uint64_t v = 0;
    if (be) { for (int i = 0; i < 8; ++i) v = (v << 8) | b[i]; }
    else { for (int i = 7; i >= 0; --i) v = (v << 8) | b[i]; }
    double d; std::memcpy(&d, &v, 8); return d;
}
uint32_t DataParser::read_uint(bool big_endian) { return unpack_u32(read_bytes(4), big_endian); }
double DataParser::read_double(bool big_endian) { return unpack_f64(read_bytes(8), big_endian); }
std::string DataParser::read_cstring() {
    Bytes buf;
    while (true) {
        Bytes c = read_bytes(1);
        if (c[0] == 0) {
            std::string s = bytes_to_string(buf);
            if (!is_valid_utf8(s)) throw std::invalid_argument("utf-8 decode failed");
            return s;
        }
        buf.push_back(c[0]);
    }
}
void DataParser::skip(int64_t n, const std::string& description) {
    if (n > 0) {
        Bytes skipped = read_bytes((size_t)n);
        (void)skipped; (void)description;
    } else if (n < 0) {
        throw ParserError("invalid skip of " + std::to_string(n) + " bytes");
    }
}
void DataParser::skip_to(size_t offset, const std::string& description) {
    skip((int64_t)offset - (int64_t)cursor_, description);
}
void DataParser::skip_to_end(const std::string& description) { skip_to(data_.size(), description); }

int64_t mac_absolute_time_to_posix(double timestamp) {
    // 2001-01-01 00:00 UTC == 978307200 Unix time
    return (int64_t)(978307200.0 + timestamp);
}

// ---- Safari -------------------------------------------------------------------
static std::pair<std::vector<uint32_t>, size_t> parse_safari_cookies_header(
    const Bytes& data, const Logger& logger) {
    DataParser p(data, logger);
    p.expect_bytes(Bytes{'c', 'o', 'o', 'k'}, "database signature");
    uint32_t n_pages = p.read_uint(true);
    std::vector<uint32_t> sizes;
    for (uint32_t i = 0; i < n_pages; ++i) sizes.push_back(p.read_uint(true));
    return {sizes, p.cursor()};
}

static size_t parse_safari_cookies_record(const Bytes& data, YoutubeDLCookieJar& jar,
                                          const Logger& logger) {
    DataParser p(data, logger);
    uint32_t record_size = p.read_uint();
    p.skip(4, "unknown record field 1");
    uint32_t flags = p.read_uint();
    bool is_secure = (flags & 0x0001) != 0;
    p.skip(4, "unknown record field 2");
    uint32_t domain_offset = p.read_uint();
    uint32_t name_offset = p.read_uint();
    uint32_t path_offset = p.read_uint();
    uint32_t value_offset = p.read_uint();
    p.skip(8, "unknown record field 3");
    int64_t expiration = mac_absolute_time_to_posix(p.read_double());
    (void)mac_absolute_time_to_posix(p.read_double());  // creation date, unused
    std::string domain, name, path, value;
    try {
        p.skip_to(domain_offset); domain = p.read_cstring();
        p.skip_to(name_offset); name = p.read_cstring();
        p.skip_to(path_offset); path = p.read_cstring();
        p.skip_to(value_offset); value = p.read_cstring();
    } catch (const std::invalid_argument&) {  // UnicodeDecodeError in Python
        logger.warning("failed to parse Safari cookie because UTF-8 decoding failed", true);
        return record_size;
    }
    p.skip_to(record_size, "space at the end of the record");
    Cookie cookie;
    cookie.name = name; cookie.value = value; cookie.domain = domain;
    cookie.domain_specified = !domain.empty();
    cookie.domain_initial_dot = !domain.empty() && domain[0] == '.';
    cookie.path = path; cookie.path_specified = !path.empty();
    cookie.secure = is_secure; cookie.expires = expiration; cookie.discard = false;
    jar.set_cookie(cookie);
    return record_size;
}

static void parse_safari_cookies_page(const Bytes& data, YoutubeDLCookieJar& jar,
                                      const Logger& logger) {
    DataParser p(data, logger);
    p.expect_bytes(Bytes{0x00, 0x00, 0x01, 0x00}, "page signature");
    uint32_t n = p.read_uint();
    std::vector<uint32_t> offsets;
    for (uint32_t i = 0; i < n; ++i) offsets.push_back(p.read_uint());
    if (n == 0) {
        logger.debug("a cookies page of size " + std::to_string(data.size()) + " has no cookies");
        return;
    }
    p.skip_to(offsets[0], "unknown page header field");
    for (size_t i = 0; i < offsets.size(); ++i) {
        p.skip_to(offsets[i], "space between records");
        Bytes rest(data.begin() + (long)offsets[i], data.end());
        size_t record_length = parse_safari_cookies_record(rest, jar, logger);
        p.read_bytes(record_length);
    }
    p.skip_to_end("space in between pages");
}

YoutubeDLCookieJar parse_safari_cookies(const Bytes& data, const Logger& logger) {
    YoutubeDLCookieJar jar;
    auto [page_sizes, body_start] = parse_safari_cookies_header(data, logger);
    Bytes body(data.begin() + (long)body_start, data.end());
    DataParser p(body, logger);
    for (uint32_t page_size : page_sizes) {
        parse_safari_cookies_page(p.read_bytes(page_size), jar, logger);
    }
    p.skip_to_end("footer");
    return jar;
}

YoutubeDLCookieJar extract_safari_cookies(std::optional<std::string> profile,
                                          const Logger& logger) {
#if defined(__APPLE__)
    std::string cookies_path;
    if (profile) {
        cookies_path = expand_path(*profile);
        std::ifstream f(cookies_path, std::ios::binary);
        if (!f) throw std::runtime_error("custom safari cookies database not found");
    } else {
        cookies_path = expand_path("~/Library/Cookies/Cookies.binarycookies");
        std::ifstream f(cookies_path, std::ios::binary);
        if (!f) {
            logger.debug("Trying secondary cookie location");
            cookies_path = expand_path(
                "~/Library/Containers/com.apple.Safari/Data/Library/Cookies/Cookies.binarycookies");
            std::ifstream f2(cookies_path, std::ios::binary);
            if (!f2) throw std::runtime_error("could not find safari cookies database");
        }
    }
    std::ifstream in(cookies_path, std::ios::binary);
    Bytes data((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    auto jar = parse_safari_cookies(data, logger);
    logger.info("Extracted " + std::to_string(jar.size()) + " cookies from safari");
    return jar;
#else
    // DEVIATION: Python raises ValueError(f'unsupported platform: {sys.platform}')
    // on non-darwin. This VM is Linux, so extraction is unavailable here.
    (void)profile; (void)logger;
    throw std::runtime_error("unsupported platform: linux");
#endif
}

}  // namespace ytdlp
