// Literal port of yt_dlp/webvtt.py
#include "webvtt.hpp"
#include <regex>
#include <sstream>

namespace ytdlp {

static long long floor_div(long long a, long long b) {
    long long q = a / b, r = a % b;
    if (r != 0 && ((r < 0) != (b < 0))) --q;
    return q;
}
static long long floor_mod(long long a, long long b) { return a - floor_div(a, b) * b; }

int64_t parse_ts_to_ticks(int64_t h, int64_t m, int64_t s, int64_t ms) {
    return 90 * (h * 3600000LL + m * 60000LL + s * 1000LL + ms);
}
std::string format_ts(int64_t ts) {
    long long msec_total = floor_div(ts + 45, 90);
    long long secs = floor_div(msec_total, 1000), msec = floor_mod(msec_total, 1000);
    long long mins = floor_div(secs, 60); secs = floor_mod(secs, 60);
    long long hrs = floor_div(mins, 60); mins = floor_mod(mins, 60);
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%02lld:%02lld:%02lld.%03lld", hrs, mins, secs, msec);
    return buf;
}
std::string json_escape(const std::string& s) {
    std::string o = "\"";
    for (unsigned char c : s) {
        switch (c) {
            case '"': o += "\\\""; break;
            case '\\': o += "\\\\"; break;
            case '\n': o += "\\n"; break;
            case '\r': o += "\\r"; break;
            case '\t': o += "\\t"; break;
            case '\b': o += "\\b"; break;
            case '\f': o += "\\f"; break;
            default:
                if (c < 0x20) { char b[8]; std::snprintf(b, sizeof(b), "\\u%04x", c); o += b; }
                else o += (char)c;
        }
    }
    o += "\""; return o;
}

// ---- _MatchParser ----
struct MatchParser {
    const std::string* data;
    size_t pos = 0;
    explicit MatchParser(const std::string& d) : data(&d) {}
    MatchParser(const std::string* d, size_t p) : data(d), pos(p) {}
    bool eof() const { return pos >= data->size(); }
    // regex match at pos; returns smatch (iterators into *data) or nullopt
    std::optional<std::smatch> match_re(const std::regex& re) const {
        std::smatch m;
        auto first = data->begin() + (long)pos, last = data->end();
        if (std::regex_search(first, last, m, re, std::regex_constants::match_continuous))
            return m;
        return std::nullopt;
    }
    std::optional<std::smatch> consume_re(const std::regex& re) {
        auto m = match_re(re);
        if (m) pos += m->length(0);
        return m;
    }
    bool consume_str(const std::string& s) {
        if (data->compare(pos, s.size(), s) == 0) { pos += s.size(); return true; }
        return false;
    }
    // _REGEX_NL: \r\n | \r | \n | $ (empty at EOF)
    bool consume_nl() {
        if (data->compare(pos, 2, "\r\n") == 0) { pos += 2; return true; }
        if (pos < data->size() && ((*data)[pos] == '\r' || (*data)[pos] == '\n')) { ++pos; return true; }
        if (pos >= data->size()) return true; // $ matches empty at EOF
        return false;
    }
    bool consume_blank() { // (?:\r\n|[\r\n])+
        size_t start = pos;
        while (true) {
            if (data->compare(pos, 2, "\r\n") == 0) { pos += 2; continue; }
            if (pos < data->size() && ((*data)[pos] == '\r' || (*data)[pos] == '\n')) { ++pos; continue; }
            break;
        }
        return pos > start;
    }
    void consume_opt_ws() {
        while (pos < data->size() && ((*data)[pos] == ' ' || (*data)[pos] == '\t')) ++pos;
    }
    MatchParser child() const { return MatchParser(data, pos); }
    void commit_from(const MatchParser& c) { pos = c.pos; }
    [[noreturn]] void fail() const {
        std::string near = data->substr(pos, 100);
        throw ParseError(pos, "'" + near + "'");
    }
};

static const std::regex& re_ts() {
    static const std::regex r(R"((?:([0-9]+):)?([0-9]{2}):([0-9]{2})\.([0-9]{3})?)");
    return r;
}
static const std::regex& re_magic() {
    static const std::regex r("(?:\xEF\xBB\xBF)?WEBVTT([ \t][^\r\n]*)?(?:\r\n|[\r\n])");
    return r;
}
static const std::regex& re_tsmap() { static const std::regex r("X-TIMESTAMP-MAP="); return r; }
static const std::regex& re_tsmap_local() { static const std::regex r("LOCAL:"); return r; }
static const std::regex& re_tsmap_mpegts() { static const std::regex r("MPEGTS:([0-9]+)"); return r; }
static const std::regex& re_tsmap_sep() { static const std::regex r("[ \t]*,[ \t]*"); return r; }
static const std::regex& re_meta() {
    static const std::regex r("(?:(?!-->)[^\r\n])+:(?:(?!-->)[^\r\n])+(?:\r\n|[\r\n])");
    return r;
}
static const std::regex& re_style() {
    static const std::regex r(R"(STYLE[ \t]*(?:\r\n|[\r\n])((?:(?!-->)[^\r\n])+(?:\r\n|[\r\n]))*(?:\r\n|[\r\n]))");
    return r;
}
static const std::regex& re_region() {
    static const std::regex r(R"(REGION[ \t]*((?:(?!-->)[^\r\n])+(?:\r\n|[\r\n]))*(?:\r\n|[\r\n]))");
    return r;
}
static const std::regex& re_comment() {
    static const std::regex r(R"(NOTE(?:\r\n|[ \t\r\n])((?:(?!-->)[^\r\n])+(?:\r\n|[\r\n]))*(?:\r\n|[\r\n]))");
    return r;
}
static const std::regex& re_cue_id() {
    static const std::regex r(R"(((?:(?!-->)[^\r\n])+)(?:\r\n|[\r\n]))");
    return r;
}
static const std::regex& re_arrow() { static const std::regex r(R"([ \t]+-->[ \t]+)"); return r; }
static const std::regex& re_settings() {
    static const std::regex r(R"([ \t]+((?:(?!-->)[^\r\n])+))");
    return r;
}
static const std::regex& re_payload() {
    static const std::regex r(R"([^\r\n]+(?:\r\n|[\r\n])?)");
    return r;
}

static int64_t group_int(const std::smatch& m, size_t i) {
    if (i >= m.size() || !m[i].matched) return 0;
    return std::stoll(m[i].str());
}
static std::optional<std::string> group_opt(const std::smatch& m, size_t i) {
    if (i >= m.size() || !m[i].matched) return std::nullopt;
    return m[i].str();
}
static int64_t parse_ts_match(const std::smatch& m) {
    return parse_ts_to_ticks(group_int(m, 1), group_int(m, 2), group_int(m, 3), group_int(m, 4));
}
static std::optional<int64_t> int_or_none_str(const std::string& s) {
    try { size_t n = 0; long long v = std::stoll(s, &n); if (n != s.size()) return std::nullopt; return v; }
    catch (...) { return std::nullopt; }
}

static std::pair<std::optional<int64_t>, std::optional<int64_t>>
parse_tsmap(MatchParser& parser) {
    MatchParser p = parser.child();
    std::optional<int64_t> local, mpegts;
    while (true) {
        auto m = p.consume_re(re_tsmap_local());
        if (m) {
            auto mt = p.consume_re(re_ts());
            if (!mt) p.fail();
            local = parse_ts_match(*mt);
        } else {
            auto mm = p.consume_re(re_tsmap_mpegts());
            if (mm) {
                mpegts = int_or_none_str(mm->str(1));
                if (!mpegts) p.fail();
            } else p.fail();
        }
        if (p.consume_re(re_tsmap_sep())) continue;
        if (p.consume_nl()) break;
        p.fail();
    }
    parser.commit_from(p);
    return {local, mpegts};
}

static Block parse_magic(MatchParser& parser) {
    MatchParser p = parser.child();
    auto m = p.consume_re(re_magic());
    if (!m) p.fail();
    auto extra = group_opt(*m, 1);
    std::optional<int64_t> local, mpegts;
    std::string meta;
    while (!p.consume_nl()) {
        if (p.consume_re(re_tsmap())) {
            auto pr = parse_tsmap(p);
            local = pr.first; mpegts = pr.second;
            continue;
        }
        auto mm = p.consume_re(re_meta());
        if (mm) { meta += mm->str(0); continue; }
        p.fail();
    }
    parser.commit_from(p);
    Block b; b.kind = BlockKind::Magic; b.extra = extra; b.local = local; b.mpegts = mpegts; b.meta = meta;
    return b;
}

static std::optional<Block> parse_raw_block(MatchParser& parser, const std::regex& re, BlockKind kind) {
    auto m = parser.match_re(re);
    if (!m) return std::nullopt;
    parser.pos += m->length(0);
    Block b; b.kind = kind; b.raw = m->str(0); return b;
}

static std::optional<Block> parse_cue(MatchParser& parser) {
    MatchParser p = parser.child();
    std::optional<std::string> id;
    auto mid = p.consume_re(re_cue_id());
    if (mid) id = mid->str(1);
    auto m0 = p.consume_re(re_ts());
    if (!m0) return std::nullopt;
    if (!p.consume_re(re_arrow())) return std::nullopt;
    auto m1 = p.consume_re(re_ts());
    if (!m1) return std::nullopt;
    auto m2 = p.consume_re(re_settings());
    p.consume_opt_ws();
    if (!p.consume_nl()) return std::nullopt;
    int64_t start = parse_ts_match(*m0), end = parse_ts_match(*m1);
    auto settings = m2 ? group_opt(*m2, 1) : std::nullopt;
    std::string text;
    while (true) {
        auto mp = p.consume_re(re_payload());
        if (!mp) break;
        text += mp->str(0);
    }
    parser.commit_from(p);
    Block b; b.kind = BlockKind::Cue; b.id = id; b.start = start; b.end = end;
    b.settings = settings; b.text = text; return b;
}

void Block::write_into(std::string& out) const {
    if (kind == BlockKind::Magic) {
        out += "WEBVTT";
        if (extra) out += *extra;
        out += "\n";
        if ((local && *local) || (mpegts && *mpegts)) {
            out += "X-TIMESTAMP-MAP=LOCAL:";
            out += format_ts(local ? *local : 0);
            out += ",MPEGTS:";
            out += std::to_string(mpegts ? *mpegts : 0);
            out += "\n";
        }
        if (!meta.empty()) out += meta;
        out += "\n";
        return;
    }
    if (kind == BlockKind::Cue) {
        if (id) { out += *id; out += "\n"; }
        out += format_ts(start); out += " --> "; out += format_ts(end);
        if (settings) { out += " "; out += *settings; }
        out += "\n"; out += text; out += "\n";
        return;
    }
    out += raw;
}

std::string Block::as_json() const {
    std::string o = "{";
    o += "\"id\":"; o += id ? json_escape(*id) : "null";
    o += ",\"start\":" + std::to_string(start);
    o += ",\"end\":" + std::to_string(end);
    o += ",\"text\":" + json_escape(text);
    o += ",\"settings\":"; o += settings ? json_escape(*settings) : "null";
    o += "}"; return o;
}

bool Block::hinges(const Block& o) const {
    if (text != o.text) return false;
    if (settings != o.settings) return false;
    return start <= end && end == o.start && o.start <= o.end;
}
bool Block::operator==(const Block& o) const {
    return kind == o.kind && id == o.id && start == o.start && end == o.end &&
           text == o.text && settings == o.settings;
}

// Minimal JSON object parser for CueBlock.as_json shape.
static std::string json_parse_string(const std::string& s, size_t& p) {
    // s[p] == '"'
    ++p; std::string o;
    while (p < s.size()) {
        char c = s[p++];
        if (c == '"') break;
        if (c == '\\' && p < s.size()) {
            char e = s[p++];
            switch (e) {
                case 'n': o += '\n'; break; case 'r': o += '\r'; break; case 't': o += '\t'; break;
                case 'b': o += '\b'; break; case 'f': o += '\f'; break; case '/': o += '/'; break;
                case '\\': o += '\\'; break; case '"': o += '"'; break;
                case 'u': {
                    unsigned cp = std::stoul(s.substr(p, 4), nullptr, 16); p += 4;
                    if (cp >= 0xD800 && cp <= 0xDBFF && p + 6 <= s.size() && s[p] == '\\' && s[p+1] == 'u') {
                        unsigned lo = std::stoul(s.substr(p + 2, 4), nullptr, 16); p += 6;
                        cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                    }
                    if (cp < 0x80) o += (char)cp;
                    else if (cp < 0x800) { o += (char)(0xC0 | (cp >> 6)); o += (char)(0x80 | (cp & 0x3F)); }
                    else if (cp < 0x10000) { o += (char)(0xE0 | (cp >> 12)); o += (char)(0x80 | ((cp >> 6) & 0x3F)); o += (char)(0x80 | (cp & 0x3F)); }
                    else { o += (char)(0xF0 | (cp >> 18)); o += (char)(0x80 | ((cp >> 12) & 0x3F)); o += (char)(0x80 | ((cp >> 6) & 0x3F)); o += (char)(0x80 | (cp & 0x3F)); }
                    break;
                }
                default: o += e; break;
            }
        } else o += c;
    }
    return o;
}
Block Block::from_json(const std::string& json) {
    Block b; b.kind = BlockKind::Cue;
    size_t p = 0;
    auto skip = [&]{ while (p < json.size() && (json[p]==' '||json[p]=='\n'||json[p]=='\t'||json[p]=='\r')) ++p; };
    skip(); if (p < json.size() && json[p] == '{') ++p;
    while (p < json.size()) {
        skip(); if (p < json.size() && json[p] == '}') break;
        std::string key = json_parse_string(json, p);
        skip(); if (p < json.size() && json[p] == ':') ++p; skip();
        if (p < json.size() && json[p] == '"') {
            std::string v = json_parse_string(json, p);
            if (key == "id") b.id = v; else if (key == "text") b.text = v; else if (key == "settings") b.settings = v;
        } else if (json.compare(p, 4, "null") == 0) {
            p += 4;
            if (key == "id") b.id = std::nullopt; else if (key == "settings") b.settings = std::nullopt;
        } else {
            size_t e = json.find_first_of(",}", p);
            long long v = std::stoll(json.substr(p, e - p));
            if (key == "start") b.start = v; else if (key == "end") b.end = v;
            p = e;
        }
        skip(); if (p < json.size() && json[p] == ',') { ++p; continue; }
        break;
    }
    return b;
}

std::vector<Block> parse_fragment(const std::string& frag) {
    MatchParser parser(frag);
    std::vector<Block> out;
    out.push_back(parse_magic(parser));
    while (!parser.eof()) {
        if (parser.consume_blank()) continue;
        auto b = parse_raw_block(parser, re_region(), BlockKind::Region);
        if (b) { out.push_back(*b); continue; }
        b = parse_raw_block(parser, re_style(), BlockKind::Style);
        if (b) { out.push_back(*b); continue; }
        b = parse_raw_block(parser, re_comment(), BlockKind::Comment);
        if (b) { out.push_back(*b); continue; }
        break;
    }
    while (!parser.eof()) {
        if (parser.consume_blank()) continue;
        auto b = parse_raw_block(parser, re_comment(), BlockKind::Comment);
        if (b) { out.push_back(*b); continue; }
        auto c = parse_cue(parser);
        if (c) { out.push_back(*c); continue; }
        parser.fail();
    }
    return out;
}
std::vector<Block> parse_fragment_bytes(const std::vector<uint8_t>& frag) {
    return parse_fragment(std::string(frag.begin(), frag.end()));
}

} // namespace ytdlp
