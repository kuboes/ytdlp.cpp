#include "utils_misc.hpp"
#include "traversal.hpp"
#include "utils_errors.hpp"
#include "utils_parse.hpp"
#include "utils_str.hpp"
#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cmath>
#include <stdexcept>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <regex>
#include <sstream>
#include <unistd.h>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/types.h>
#include <sys/wait.h>
#if defined(__linux__)
#include <sys/prctl.h>
#endif

namespace ytdlp {
namespace {

// ---- UTF-8 code point helpers ----
bool utf8_decode(const std::string& s, size_t& i, uint32_t& cp) {
    unsigned char c = (unsigned char)s[i];
    if (c < 0x80) { cp = c; ++i; return true; }
    int len = (c & 0xE0) == 0xC0 ? 2 : (c & 0xF0) == 0xE0 ? 3 : (c & 0xF8) == 0xF0 ? 4 : 0;
    if (!len || i + (size_t)len > s.size()) return false;
    cp = c & (0x7F >> len);
    for (int k = 1; k < len; ++k) {
        unsigned char cc = (unsigned char)s[i + k];
        if ((cc & 0xC0) != 0x80) return false;
        cp = (cp << 6) | (cc & 0x3F);
    }
    i += len;
    return true;
}
void utf8_encode(std::string& out, uint32_t cp) {
    if (cp < 0x80) out += (char)cp;
    else if (cp < 0x800) { out += (char)(0xC0 | (cp >> 6)); out += (char)(0x80 | (cp & 63)); }
    else if (cp < 0x10000) { out += (char)(0xE0 | (cp >> 12)); out += (char)(0x80 | ((cp >> 6) & 63)); out += (char)(0x80 | (cp & 63)); }
    else { out += (char)(0xF0 | (cp >> 18)); out += (char)(0x80 | ((cp >> 12) & 63)); out += (char)(0x80 | ((cp >> 6) & 63)); out += (char)(0x80 | (cp & 63)); }
}
std::vector<uint32_t> to_cps(const std::string& s) {
    std::vector<uint32_t> out;
    size_t i = 0;
    while (i < s.size()) {
        uint32_t cp;
        if (utf8_decode(s, i, cp)) out.push_back(cp);
        else { out.push_back((unsigned char)s[i]); ++i; }
    }
    return out;
}
std::string from_cps(const std::vector<uint32_t>& cps) {
    std::string out;
    for (uint32_t cp : cps) utf8_encode(out, cp);
    return out;
}
// Minimal NFKC: fullwidth ASCII (FF01-FF5E) -> ASCII, fullwidth space -> space.
uint32_t nfkc_min(uint32_t cp) {
    if (cp == 0x3000) return ' ';
    if (cp >= 0xFF01 && cp <= 0xFF5E) return cp - 0xFEE0;
    return cp;
}
// Combining-mark ranges (Unicode category M) — approximation used only for
// the restricted sanitize_filename branch.
bool is_combining_mark(uint32_t cp) {
    static const std::pair<uint32_t, uint32_t> ranges[] = {
        {0x0300, 0x036F}, {0x0483, 0x0489}, {0x0591, 0x05BD}, {0x05BF, 0x05BF},
        {0x05C1, 0x05C2}, {0x05C4, 0x05C5}, {0x05C7, 0x05C7}, {0x0610, 0x061A},
        {0x064B, 0x065F}, {0x0670, 0x0670}, {0x06D6, 0x06DC}, {0x06DF, 0x06E4},
        {0x06E7, 0x06E8}, {0x06EA, 0x06ED}, {0x0711, 0x0711}, {0x0730, 0x074A},
        {0x07A6, 0x07B0}, {0x07EB, 0x07F3}, {0x0816, 0x0819}, {0x081B, 0x0823},
        {0x0825, 0x0827}, {0x0829, 0x082D}, {0x0859, 0x085B}, {0x08E3, 0x0902},
        {0x093A, 0x093A}, {0x093C, 0x093C}, {0x0941, 0x0948}, {0x094D, 0x094D},
        {0x0951, 0x0957}, {0x0962, 0x0963}, {0x0981, 0x0981}, {0x09BC, 0x09BC},
        {0x09C1, 0x09C4}, {0x09CD, 0x09CD}, {0x09E2, 0x09E3}, {0x0A01, 0x0A02},
        {0x0A3C, 0x0A3C}, {0x0A41, 0x0A42}, {0x0A47, 0x0A48}, {0x0A4B, 0x0A4D},
        {0x0A51, 0x0A51}, {0x0A70, 0x0A71}, {0x0A75, 0x0A75}, {0x0A81, 0x0A82},
        {0x0ABC, 0x0ABC}, {0x0AC1, 0x0AC5}, {0x0AC7, 0x0AC8}, {0x0ACD, 0x0ACD},
        {0x0AE2, 0x0AE3}, {0x0B01, 0x0B01}, {0x0B3C, 0x0B3C}, {0x0B3F, 0x0B3F},
        {0x0B41, 0x0B44}, {0x0B4D, 0x0B4D}, {0x0B56, 0x0B56}, {0x0B62, 0x0B63},
        {0x0B82, 0x0B82}, {0x0BC0, 0x0BC0}, {0x0BCD, 0x0BCD}, {0x0C00, 0x0C00},
        {0x0C3E, 0x0C40}, {0x0C46, 0x0C48}, {0x0C4A, 0x0C4D}, {0x0C55, 0x0C56},
        {0x0C62, 0x0C63}, {0x0C81, 0x0C81}, {0x0CBC, 0x0CBC}, {0x0CBF, 0x0CBF},
        {0x0CC6, 0x0CC6}, {0x0CCC, 0x0CCD}, {0x0CE2, 0x0CE3}, {0x0D01, 0x0D01},
        {0x0D3B, 0x0D3C}, {0x0D41, 0x0D44}, {0x0D4D, 0x0D4D}, {0x0D62, 0x0D63},
        {0x0DCA, 0x0DCA}, {0x0DD2, 0x0DD4}, {0x0DD6, 0x0DD6}, {0x0E31, 0x0E31},
        {0x0E34, 0x0E3A}, {0x0E47, 0x0E4E}, {0x0EB1, 0x0EB1}, {0x0EB4, 0x0EB9},
        {0x0EBB, 0x0EBC}, {0x0EC8, 0x0ECD}, {0x0F18, 0x0F19}, {0x0F35, 0x0F35},
        {0x0F37, 0x0F37}, {0x0F39, 0x0F39}, {0x0F71, 0x0F7E}, {0x0F80, 0x0F84},
        {0x0F86, 0x0F87}, {0x0F8D, 0x0F97}, {0x0F99, 0x0FBC}, {0x0FC6, 0x0FC6},
        {0x102D, 0x1030}, {0x1032, 0x1037}, {0x1039, 0x103A}, {0x103D, 0x103E},
        {0x1058, 0x1059}, {0x105E, 0x1060}, {0x1071, 0x1074}, {0x1082, 0x1082},
        {0x1085, 0x1086}, {0x108D, 0x108D}, {0x109D, 0x109D}, {0x1160, 0x11FF},
        {0x135D, 0x135F}, {0x1712, 0x1714}, {0x1732, 0x1734}, {0x1752, 0x1753},
        {0x1772, 0x1773}, {0x17B4, 0x17B5}, {0x17B7, 0x17BD}, {0x17C6, 0x17C6},
        {0x17C9, 0x17D3}, {0x17DD, 0x17DD}, {0x180B, 0x180E}, {0x18A9, 0x18A9},
        {0x1920, 0x1922}, {0x1927, 0x1928}, {0x1932, 0x1932}, {0x1939, 0x193B},
        {0x1A17, 0x1A18}, {0x1A1B, 0x1A1B}, {0x1A56, 0x1A56}, {0x1A58, 0x1A5E},
        {0x1A60, 0x1A60}, {0x1A62, 0x1A62}, {0x1A65, 0x1A6C}, {0x1A73, 0x1A7C},
        {0x1A7F, 0x1A7F}, {0x1AB0, 0x1AC0}, {0x1B00, 0x1B03}, {0x1B34, 0x1B34},
        {0x1B36, 0x1B3A}, {0x1B3C, 0x1B3C}, {0x1B42, 0x1B42}, {0x1B6B, 0x1B73},
        {0x1B80, 0x1B81}, {0x1BA2, 0x1BA5}, {0x1BA8, 0x1BA9}, {0x1BAB, 0x1BAD},
        {0x1BE6, 0x1BE6}, {0x1BE8, 0x1BE9}, {0x1BED, 0x1BED}, {0x1BEF, 0x1BF1},
        {0x1C2C, 0x1C33}, {0x1C36, 0x1C37}, {0x1CD0, 0x1CD2}, {0x1CD4, 0x1CE0},
        {0x1CE2, 0x1CE8}, {0x1CED, 0x1CED}, {0x1CF4, 0x1CF4}, {0x1CF8, 0x1CF9},
        {0x1DC0, 0x1DF5}, {0x1DFC, 0x1DFF}, {0x200B, 0x200F}, {0x202A, 0x202E},
        {0x2060, 0x2064}, {0x20D0, 0x20F0}, {0x2CEF, 0x2CF1}, {0x2D7F, 0x2D7F},
        {0x2DE0, 0x2DFF}, {0x302A, 0x302D}, {0x3099, 0x309A}, {0xA66F, 0xA672},
        {0xA674, 0xA67D}, {0xA69E, 0xA69F}, {0xA6F0, 0xA6F1}, {0xA802, 0xA802},
        {0xA806, 0xA806}, {0xA80B, 0xA80B}, {0xA825, 0xA826}, {0xA8C4, 0xA8C4},
        {0xA8E0, 0xA8F1}, {0xA926, 0xA92D}, {0xA947, 0xA951}, {0xA980, 0xA982},
        {0xA9B3, 0xA9B3}, {0xA9B6, 0xA9B9}, {0xA9BC, 0xA9BC}, {0xA9E5, 0xA9E5},
        {0xAA29, 0xAA2E}, {0xAA31, 0xAA32}, {0xAA35, 0xAA36}, {0xAA43, 0xAA43},
        {0xAA4C, 0xAA4C}, {0xAA7C, 0xAA7C}, {0xAAB0, 0xAAB0}, {0xAAB2, 0xAAB4},
        {0xAAB7, 0xAAB8}, {0xAABE, 0xAABF}, {0xAAC1, 0xAAC1}, {0xAAEC, 0xAAED},
        {0xAAF6, 0xAAF6}, {0xABE5, 0xABE5}, {0xABE8, 0xABE8}, {0xABED, 0xABED},
        {0xFB1E, 0xFB1E}, {0xFE00, 0xFE0F}, {0xFE20, 0xFE2F}, {0xFEFF, 0xFEFF},
        {0xFFF9, 0xFFFB}, {0x101FD, 0x101FD}, {0x102E0, 0x102E0}, {0x10376, 0x1037A},
        {0x10A01, 0x10A03}, {0x10A05, 0x10A06}, {0x10A0C, 0x10A0F}, {0x10A38, 0x10A3A},
        {0x10A3F, 0x10A3F}, {0x10AE5, 0x10AE6}, {0x11001, 0x11001}, {0x11038, 0x11046},
        {0x1107F, 0x11081}, {0x110B3, 0x110B6}, {0x110B9, 0x110BA}, {0x11100, 0x11102},
        {0x11173, 0x11173}, {0x11180, 0x11181}, {0x111B6, 0x111BE}, {0x111CA, 0x111CC},
        {0x1122F, 0x11231}, {0x11234, 0x11234}, {0x11236, 0x11237}, {0x112DF, 0x112DF},
        {0x112E3, 0x112EA}, {0x11300, 0x11301}, {0x1133C, 0x1133C}, {0x11340, 0x11340},
        {0x11366, 0x1136C}, {0x11370, 0x11374}, {0x11438, 0x1143F}, {0x11442, 0x11444},
        {0x11446, 0x11446}, {0x114B3, 0x114B8}, {0x114BA, 0x114BA}, {0x114BF, 0x114C0},
        {0x114C2, 0x114C3}, {0x115B2, 0x115B5}, {0x115BC, 0x115BD}, {0x115BF, 0x115C0},
        {0x115DC, 0x115DD}, {0x11633, 0x1163A}, {0x1163D, 0x1163D}, {0x1163F, 0x11640},
        {0x116AB, 0x116AB}, {0x116AD, 0x116AD}, {0x116B0, 0x116B5}, {0x116B7, 0x116B7},
        {0x1171D, 0x1171F}, {0x11722, 0x11725}, {0x11727, 0x1172B}, {0x11C30, 0x11C36},
        {0x11C38, 0x11C3D}, {0x11C3F, 0x11C3F}, {0x11C92, 0x11CA7}, {0x11CAA, 0x11CB0},
        {0x11CB2, 0x11CB3}, {0x11CB5, 0x11CB6}, {0x16AF0, 0x16AF4}, {0x16B30, 0x16B36},
        {0x16F8F, 0x16F92}, {0x1BC9D, 0x1BC9E}, {0x1BCA0, 0x1BCA3}, {0x1D167, 0x1D169},
        {0x1D173, 0x1D182}, {0x1D185, 0x1D18B}, {0x1D1AA, 0x1D1AD}, {0x1D242, 0x1D244},
        {0x1DA00, 0x1DA36}, {0x1DA3B, 0x1DA6C}, {0x1DA75, 0x1DA75}, {0x1DA84, 0x1DA84},
        {0x1DA9B, 0x1DA9F}, {0x1DAA1, 0x1DAAF}, {0x1E8D0, 0x1E8D6}, {0x1E944, 0x1E94A},
        {0xE0100, 0xE01EF},
    };
    for (auto& r : ranges) if (cp >= r.first && cp <= r.second) return true;
    return false;
}
bool is_space_cp(uint32_t cp) {
    return cp == ' ' || cp == '\t' || cp == '\n' || cp == '\r' || cp == 0x0B || cp == 0x0C ||
           cp == 0x85 || cp == 0xA0 || (cp >= 0x2000 && cp <= 0x200A) || cp == 0x2028 || cp == 0x2029 ||
           cp == 0x202F || cp == 0x205F || cp == 0x3000;
}
std::optional<std::string> accent_replace(uint32_t cp) {
    static const std::map<uint32_t, std::string> M = {
        {0xC2, "A"}, {0xC3, "A"}, {0xC4, "A"}, {0xC0, "A"}, {0xC1, "A"}, {0xC5, "A"},
        {0xC6, "AE"}, {0xC7, "C"}, {0xC8, "E"}, {0xC9, "E"}, {0xCA, "E"}, {0xCB, "E"},
        {0xCC, "I"}, {0xCD, "I"}, {0xCE, "I"}, {0xCF, "I"}, {0xD0, "D"}, {0xD1, "N"},
        {0xD2, "O"}, {0xD3, "O"}, {0xD4, "O"}, {0xD5, "O"}, {0xD6, "O"}, {0x150, "O"},
        {0xD8, "O"}, {0x152, "OE"}, {0xD9, "U"}, {0xDA, "U"}, {0xDB, "U"}, {0xDC, "U"},
        {0x170, "U"}, {0xDD, "Y"}, {0xDE, "TH"}, {0xDF, "ss"},
        {0xE0, "a"}, {0xE1, "a"}, {0xE2, "a"}, {0xE3, "a"}, {0xE4, "a"}, {0xE5, "a"},
        {0xE6, "ae"}, {0xE7, "c"}, {0xE8, "e"}, {0xE9, "e"}, {0xEA, "e"}, {0xEB, "e"},
        {0xEC, "i"}, {0xED, "i"}, {0xEE, "i"}, {0xEF, "i"}, {0xF0, "o"}, {0xF1, "n"},
        {0xF2, "o"}, {0xF3, "o"}, {0xF4, "o"}, {0xF5, "o"}, {0xF6, "o"}, {0x151, "o"},
        {0xF8, "o"}, {0x153, "oe"}, {0xF9, "u"}, {0xFA, "u"}, {0xFB, "u"}, {0xFC, "u"},
        {0x171, "u"}, {0xFD, "y"}, {0xFE, "th"}, {0xFF, "y"},
    };
    auto it = M.find(cp);
    return it == M.end() ? std::nullopt : std::optional<std::string>(it->second);
}
std::string trim_str(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
    return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}
std::string lower_str(std::string s) {
    for (auto& c : s) c = (char)std::tolower((unsigned char)c);
    return s;
}
// Replace '\0'-placeholder runs: (\0X)(?:(?=\1)..)+ -> \1
std::string dedup_substitutes(const std::string& s) {
    std::string out;
    size_t i = 0;
    while (i < s.size()) {
        if (s[i] == '\0' && i + 1 < s.size()) {
            std::string unit = s.substr(i, 2);
            out += unit;
            i += 2;
            while (i + 1 < s.size() && s.substr(i, 2) == unit) i += 2;
        } else {
            out += s[i++];
        }
    }
    return out;
}
// Strip leading/trailing substitute units + [ _-] runs (Python's STRIP_RE).
std::string strip_substitutes(const std::string& s) {
    size_t start = 0, end = s.size();
    // Leading: \0. then (?:\0.|[ _-])*
    if (start + 1 < end && s[start] == '\0') {
        start += 2;
        while (start < end) {
            if (start + 1 < end && s[start] == '\0') start += 2;
            else if (s[start] == ' ' || s[start] == '_' || s[start] == '-') start += 1;
            else break;
        }
    }
    // Trailing: (?:\0.|[ _-])* then \0. at the very end.
    if (end >= 2 && s[end - 2] == '\0') {
        size_t pos = end - 2;
        while (pos > start) {
            if (pos >= 2 && s[pos - 2] == '\0') pos -= 2;
            else if (s[pos - 1] == ' ' || s[pos - 1] == '_' || s[pos - 1] == '-') pos -= 1;
            else break;
        }
        end = pos;
    }
    if (start > end) start = end;
    return s.substr(start, end - start);
}

}  // namespace

std::string sanitize_filename(const std::string& s, bool restricted, std::optional<bool> is_id) {
    if (s.empty()) return "";
    std::string work = s;
    if (restricted && (!is_id.has_value() || !*is_id)) {
        std::vector<uint32_t> cps = to_cps(work);
        for (auto& cp : cps) cp = nfkc_min(cp);
        work = from_cps(cps);
    }
    // Handle timestamps: [0-9]+(?::[0-9]+)+ -> ':' becomes '_'
    {
        static const std::regex ts_re(R"([0-9]+(?::[0-9]+)+)");
        std::string out;
        size_t pos = 0;
        for (auto it = std::sregex_iterator(work.begin(), work.end(), ts_re); it != std::sregex_iterator(); ++it) {
            auto m = *it;
            out += work.substr(pos, (size_t)m.position() - pos);
            std::string seg = m.str();
            std::replace(seg.begin(), seg.end(), ':', '_');
            out += seg;
            pos = (size_t)m.position() + m.length();
        }
        out += work.substr(pos);
        work = out;
    }
    std::string result;
    auto cps = to_cps(work);
    bool is_id_default = !is_id.has_value();
    for (uint32_t ch : cps) {
        auto append_cp = [&](uint32_t c) { utf8_encode(result, c); };
        if (restricted) {
            if (auto a = accent_replace(ch)) { result += *a; continue; }
        }
        if (!restricted && ch == '\n') { result += '\0'; result += ' '; continue; }
        if (is_id_default && !restricted &&
            (ch == '"' || ch == '*' || ch == ':' || ch == '<' || ch == '>' || ch == '?' || ch == '|' ||
             ch == '/' || ch == '\\')) {
            if (ch == '/') { utf8_encode(result, 0x29F8); continue; }
            if (ch == '\\') { utf8_encode(result, 0x29F9); continue; }
            utf8_encode(result, ch + 0xFEE0);
            continue;
        }
        if (ch == '?' || ch < 32 || ch == 127) continue;
        if (ch == '"') { if (!restricted) result += '\''; continue; }
        if (ch == ':') {
            result += '\0';
            result += restricted ? '_' : ' ';
            result += '\0';
            result += '-';
            continue;
        }
        if (ch == '\\' || ch == '/' || ch == '|' || ch == '*' || ch == '<' || ch == '>') {
            result += '\0';
            result += '_';
            continue;
        }
        if (restricted && (ch == '!' || ch == '&' || ch == '\'' || ch == '(' || ch == ')' || ch == '[' ||
                           ch == ']' || ch == '{' || ch == '}' || ch == '$' || ch == ';' || ch == '`' ||
                           ch == '^' || ch == ',' || ch == '#' || is_space_cp(ch) || ch > 127)) {
            if (is_combining_mark(ch)) continue;
            result += '\0';
            result += '_';
            continue;
        }
        append_cp(ch);
    }
    if (is_id_default) {
        result = dedup_substitutes(result);
        result = strip_substitutes(result);
    }
    // Remove the placeholder NULs.
    result.erase(std::remove(result.begin(), result.end(), '\0'), result.end());
    if (result.empty()) result = "_";
    if (!is_id.has_value() || !*is_id) {
        // is_id False runs this block; is_id True and NO_DEFAULT do not.
        if (is_id.has_value() && !*is_id) {
            while (result.find("__") != std::string::npos)
                result = std::regex_replace(result, std::regex("__"), "_");
            size_t a = result.find_first_not_of('_'), b = result.find_last_not_of('_');
            result = a == std::string::npos ? "" : result.substr(a, b - a + 1);
            if (restricted && result.rfind("-_", 0) == 0) result = result.substr(2);
            if (!result.empty() && result[0] == '-') result = "_" + result.substr(1);
            size_t dot = result.find_first_not_of('.');
            result = dot == std::string::npos ? "" : result.substr(dot);
            if (result.empty()) result = "_";
        }
    }
    return result;
}

std::vector<std::string> sanitize_path_parts(const std::vector<std::string>& parts) {
    std::vector<std::string> out;
    for (const std::string& part : parts) {
        if (part.empty() || part == ".") continue;
        if (part == "..") {
            if (!out.empty() && out.back() != "..") out.pop_back();
            else out.push_back("..");
            continue;
        }
        std::string p = part;
        // Replace invalid chars and a trailing space/dot with '#'.
        static const std::regex bad(R"([/<>:\"\\|?*])");
        p = std::regex_replace(p, bad, "#");
        if (!p.empty() && (p.back() == ' ' || p.back() == '.')) p.back() = '#';
        out.push_back(p);
    }
    return out;
}

std::string sanitize_path(const std::string& s, bool force, bool windows) {
    if (!windows) {
        if (!force) return s;
        std::string root = (!s.empty() && s[0] == '/') ? "/" : "";
        std::vector<std::string> parts;
        std::stringstream ss(s);
        std::string seg;
        while (std::getline(ss, seg, '/')) parts.push_back(seg);
        auto clean = sanitize_path_parts(parts);
        std::string path;
        for (size_t i = 0; i < clean.size(); ++i) { if (i) path += "/"; path += clean[i]; }
        std::string out = root + path;
        return (root.empty() && path.empty()) ? "." : out;
    }
    std::string normed = s;
    std::replace(normed.begin(), normed.end(), '/', '\\');
    std::string root;
    std::vector<std::string> parts;
    auto split_bs = [](const std::string& t) {
        std::vector<std::string> v;
        std::stringstream ss(t);
        std::string seg;
        while (std::getline(ss, seg, '\\')) v.push_back(seg);
        // getline drops a trailing empty segment; keep it for fidelity
        if (!t.empty() && t.back() == '\\') v.push_back("");
        return v;
    };
    if (normed.rfind("\\\\", 0) == 0) {
        auto all = split_bs(normed);
        root = all.size() > 0 ? all[0] : "";
        for (size_t i = 1; i < 4 && i < all.size(); ++i) root += "\\" + all[i];
        root += "\\";
        parts.assign(all.begin() + std::min<size_t>(4, all.size()), all.end());
    } else if (normed.size() >= 2 && normed[1] == ':') {
        size_t offset = (normed.size() >= 3 && normed[2] == '\\') ? 3 : 2;
        root = normed.substr(0, offset);
        parts = split_bs(normed.substr(offset));
    } else {
        root = (!normed.empty() && normed[0] == '\\') ? "\\" : "";
        parts = split_bs(normed);
    }
    auto clean = sanitize_path_parts(parts);
    std::string path;
    for (size_t i = 0; i < clean.size(); ++i) { if (i) path += "\\"; path += clean[i]; }
    std::string out = root + path;
    return (root.empty() && path.empty()) ? "." : out;
}

UnsafeExtensionError::UnsafeExtensionError(const std::string& extension)
    : std::runtime_error("unsafe file extension: '" + extension + "'"), extension(extension) {}
bool UnsafeExtensionError::enabled = true;
std::string UnsafeExtensionError::sanitize_extension(const std::string& extension, bool prepend,
                                                     const std::vector<std::string>& allowed_exts) {
    if (!enabled) return extension;
    if (extension.find('/') != std::string::npos || extension.find('\\') != std::string::npos)
        throw UnsafeExtensionError(extension);
    std::string ext = extension;
    if (!prepend) {
        size_t dot = ext.rfind('.');
        std::string last = dot == std::string::npos ? ext : ext.substr(dot + 1);
        if (last == "bin") { ext = "unknown_video"; last = "unknown_video"; }
        static const std::vector<std::string>& ALLOWED = []() -> const std::vector<std::string>& {
            static const std::vector<std::string> v = {
                "description", "json", "meta", "orig", "part", "temp", "uncut", "unknown_video", "ytdl",
                "3g2", "3gp", "f4v", "mk3d", "divx", "mpg", "ogv", "m4v", "wmv", "avi", "flv", "mkv", "mov", "mp4", "webm",
                "asx", "ismv", "m2t", "m2ts", "m2v", "m4s", "mng", "mp2v", "mp4v", "mpe", "mpeg", "mpeg1", "mpeg2", "mpeg4",
                "mxf", "ogm", "qt", "rm", "swf", "ts", "vid", "vob", "vp9",
                "aac", "ape", "asf", "f4a", "f4b", "m4b", "m4r", "oga", "ogx", "spx", "vorbis", "wma", "weba",
                "aiff", "alac", "flac", "m4a", "mka", "mp3", "ogg", "opus", "wav",
                "3ga", "ac3", "adts", "aif", "au", "dts", "isma", "it", "mid", "mod", "mpga", "mp1", "mp2", "mp4a",
                "mpa", "ra", "shn", "xm",
                "jpg", "png", "webp", "avif", "bmp", "gif", "heic", "ico", "image", "jfif", "jng", "jpe", "jpeg",
                "jxl", "svg", "tif", "tiff", "wbmp",
                "srt", "vtt", "ass", "lrc", "dfxp", "fs", "ismt", "json3", "sami", "scc", "srv1", "srv2", "srv3",
                "ssa", "tt", "ttml", "xml",
                "f4f", "f4m", "m3u8", "smil", "mpd", "mhtml", "ism", "m3u", "sbv",
            };
            return v;
        }();
        const std::vector<std::string>& allowed = allowed_exts.empty() ? ALLOWED : allowed_exts;
        std::string low = lower_str(last);
        if (std::find(allowed.begin(), allowed.end(), low) == allowed.end())
            throw UnsafeExtensionError(extension);
    }
    return ext;
}

static std::string change_extension(bool prepend, const std::string& filename, const std::string& ext,
                                    const std::optional<std::string>& expected_real_ext) {
    size_t dot = filename.rfind('.');
    std::string name = filename, real_ext;
    // os.path.splitext: the dot must not be the first char.
    if (dot != std::string::npos && dot != 0) { name = filename.substr(0, dot); real_ext = filename.substr(dot); }
    else { name = filename; real_ext = ""; }
    if (!expected_real_ext || (real_ext.size() > 1 && real_ext.substr(1) == *expected_real_ext)) {
        if (prepend && !real_ext.empty()) {
            UnsafeExtensionError::sanitize_extension(ext, true);
            return name + "." + ext + real_ext;
        }
        // fall through to the plain form below with the stripped name
        std::string base = name;
        return base + "." + UnsafeExtensionError::sanitize_extension(ext);
    }
    return filename + "." + UnsafeExtensionError::sanitize_extension(ext);
}
std::string prepend_extension(const std::string& filename, const std::string& ext,
                              const std::optional<std::string>& expected_real_ext) {
    return change_extension(true, filename, ext, expected_real_ext);
}
std::string replace_extension(const std::string& filename, const std::string& ext,
                              const std::optional<std::string>& expected_real_ext) {
    return change_extension(false, filename, ext, expected_real_ext);
}
std::string subtitles_filename(const std::string& filename, const std::string& sub_lang,
                               const std::string& sub_format,
                               const std::optional<std::string>& expected_real_ext) {
    return replace_extension(filename, sub_lang + "." + sub_format, expected_real_ext);
}

// expand_path is defined in cache.cpp (os.path.expanduser + expandvars,
// POSIX only); utils_misc.hpp declares it. Do not redefine it here.

std::vector<Value> ordered_set_values(const std::vector<Value>& items) {
    std::vector<Value> out;
    for (const Value& v : items) {
        bool seen = false;
        for (const Value& o : out) if (o.dump() == v.dump()) { seen = true; break; }
        if (!seen) out.push_back(v);
    }
    return out;
}

Value merge_dicts(const std::vector<Value>& dicts) {
    Value merged = Value::object({});
    for (const Value& d : dicts) {
        if (!d.is_object()) continue;
        for (auto& kv : d.as_object()) {
            const Value* cur = merged.find(kv.first);
            bool first = (kv.second.is_null() == false && cur == nullptr);
            bool empty_str = kv.second.is_string() && cur && cur->is_string() && cur->as_string().empty();
            if (first || empty_str) merged.set(kv.first, kv.second);
        }
    }
    return merged;
}
Value filter_dict(const Value& dct, const std::function<bool(const std::string&, const Value&)>& cond) {
    Value out = Value::object({});
    if (!dct.is_object()) return out;
    for (auto& kv : dct.as_object()) {
        bool keep = cond ? cond(kv.first, kv.second) : !kv.second.is_null();
        if (keep) out.set(kv.first, kv.second);
    }
    return out;
}
Value variadic(const Value& x, const std::string& blocked) {
    if (x.is_array()) return x;
    if (blocked == "dict" && x.is_string()) return x;
    if (blocked == "dict" && x.is_object()) return Value::array({x});
    return Value::array({x});
}
std::optional<Value> try_call(const std::function<std::optional<Value>()>& fn,
                              const std::optional<std::string>& expected_type) {
    std::optional<Value> r;
    try {
        r = fn();
    } catch (...) {
        return std::nullopt;
    }
    if (!r) return std::nullopt;
    if (!expected_type) return r;
    const std::string& t = *expected_type;
    bool integral = r->is_number() && r->as_number() == std::trunc(r->as_number());
    bool ok = (t == "str" && r->is_string()) || (t == "int" && integral) ||
              (t == "float" && r->is_number() && !integral) || (t == "bool" && r->is_bool()) ||
              (t == "dict" && r->is_object()) || (t == "list" && r->is_array());
    return ok ? r : std::nullopt;
}
Value variadic(const Value& x) {
    if (x.is_array()) return x;
    return Value::array({x});
}
std::optional<Value> try_get(const Value& src,
                             const std::function<std::optional<Value>(const Value&)>& getter) {
    if (!getter) return std::nullopt;
    try {
        return getter(src);
    } catch (...) {
        return std::nullopt;
    }
}
std::string join_nonempty(const std::vector<std::optional<std::string>>& values, const std::string& delim) {
    std::string out;
    for (auto& v : values) {
        if (!v || v->empty()) continue;
        if (!out.empty()) out += delim;
        out += *v;
    }
    return out;
}
std::string format_field(const Value& obj, const Value& field, const std::string& templ,
                         const std::optional<Value>& ignore, const std::string& def) {
    Value val = traverse_obj(obj, variadic(field));
    bool is_ignored;
    if (!ignore.has_value()) is_ignored = val.is_null() || (val.is_bool() && !val.as_bool()) ||
                                          (val.is_string() && val.as_string().empty()) ||
                                          (val.is_number() && val.as_number() == 0) ||
                                          (val.is_array() && val.as_array().empty());
    else is_ignored = val.dump() == ignore->dump();
    if (is_ignored) return def;
    // template is '%s' style; only %s is supported (Python uses % formatting).
    std::string vstr = val.is_string() ? val.as_string() : val.dump();
    std::string out = templ;
    size_t p = out.find("%s");
    if (p != std::string::npos) out.replace(p, 2, vstr);
    return out;
}

std::string render_table(const std::vector<std::string>& header_row,
                         const std::vector<std::vector<std::string>>& data,
                         const std::string& delim, int extra_gap, bool hide_empty) {
    auto width = [](const std::string& s) {
        // Strip terminal sequences (approximated: ESC[...m) and tabs.
        static const std::regex esc("\x1b\\[[0-9;]*m");
        std::string t = std::regex_replace(s, esc, "");
        t.erase(std::remove(t.begin(), t.end(), '\t'), t.end());
        return (long)t.size();
    };
    auto max_lens = [&](const std::vector<std::vector<std::string>>& table) {
        std::vector<long> lens;
        if (table.empty()) return lens;
        size_t cols = 0;
        for (auto& row : table) cols = std::max(cols, row.size());
        for (size_t c = 0; c < cols; ++c) {
            long m = 0;
            for (auto& row : table) if (c < row.size()) m = std::max(m, width(row[c]));
            lens.push_back(m);
        }
        return lens;
    };
    std::vector<long> hide = hide_empty ? max_lens(data) : std::vector<long>{};
    auto filter_row = [&](const std::vector<std::string>& row) {
        if (!hide_empty) return row;
        std::vector<std::string> out;
        for (size_t i = 0; i < row.size(); ++i)
            if (i >= hide.size() || hide[i] > 0) out.push_back(row[i]);
        return out;
    };
    std::vector<std::string> header = filter_row(header_row);
    std::vector<std::vector<std::string>> rows;
    for (auto& r : data) rows.push_back(filter_row(r));
    std::vector<std::vector<std::string>> table;
    table.push_back(header);
    for (auto& r : rows) table.push_back(r);
    std::vector<long> lens = max_lens(table);
    int gap = extra_gap + 1;
    std::vector<std::vector<std::string>> out_table = table;
    if (!delim.empty()) {
        std::vector<std::string> drow;
        for (size_t i = 0; i < lens.size(); ++i) {
            std::string cell;
            for (long k = 0; k < lens[i] + gap; ++k) cell += delim;
            drow.push_back(cell);
        }
        if (!drow.empty()) {
            size_t cut = (size_t)gap * delim.size();
            if (cut < drow.back().size()) drow.back().resize(drow.back().size() - cut);
            else drow.back().clear();
        }
        out_table.insert(out_table.begin() + 1, drow);
    }
    std::string out;
    for (size_t ri = 0; ri < out_table.size(); ++ri) {
        auto& row = out_table[ri];
        std::string line;
        for (size_t ci = 0; ci < row.size(); ++ci) {
            std::string text = row[ci];
            long w = width(text);
            long pad = (ci < lens.size() ? lens[ci] : 0) - w + gap;
            size_t tab = text.find('\t');
            if (tab != std::string::npos) {
                // Right-align the part after \t within the column width.
                std::string before = text.substr(0, tab), after = text.substr(tab + 1);
                long after_w = width(after);
                long spaces = (ci < lens.size() ? lens[ci] : 0) - (long)before.size() - after_w;
                if (spaces < 0) spaces = 0;
                line += before + std::string((size_t)spaces, ' ') + after + std::string((size_t)gap, ' ');
            } else {
                line += text + std::string(pad < 0 ? 0 : (size_t)pad, ' ');
            }
        }
        while (!line.empty() && line.back() == ' ') line.pop_back();
        out += line;
        if (ri + 1 < out_table.size()) out += '\n';
    }
    return out;
}


// ---- match_str ----
namespace {
bool value_is_number(const Value& v) { return v.is_number(); }

std::optional<double> numeric_comparison_value(const std::string& s) {
    // int(comparison_value)
    try {
        std::string t = s;
        size_t a = t.find_first_not_of(" \t\r\n"), b = t.find_last_not_of(" \t\r\n");
        t = a == std::string::npos ? "" : t.substr(a, b - a + 1);
        size_t used = 0;
        long long n = std::stoll(t, &used, 10);
        if (used == t.size()) return (double)n;
    } catch (...) {}
    if (auto r = parse_filesize(s)) return (double)*r;
    if (auto r = parse_filesize(s + "B")) return (double)*r;
    return parse_duration(s);
}

bool apply_op(const std::string& op, const Value& actual, const Value& comp) {
    if (op == "=") return actual.dump() == comp.dump();
    if (op == "<=" || op == "<" || op == ">=" || op == ">") {
        if (!actual.is_number() || !comp.is_number()) return false;
        double a = actual.as_number(), b = comp.as_number();
        if (op == "<=") return a <= b;
        if (op == "<") return a < b;
        if (op == ">=") return a >= b;
        return a > b;
    }
    if (!actual.is_string() || !comp.is_string()) return false;
    const std::string& a = actual.as_string();
    const std::string& b = comp.as_string();
    if (op == "*=") return a.find(b) != std::string::npos;
    if (op == "^=") return a.rfind(b, 0) == 0;
    if (op == "$=") return a.size() >= b.size() && a.compare(a.size() - b.size(), b.size(), b) == 0;
    if (op == "~=") {
        try {
            // std::regex has no inline (?i); a leading (?i) is the only
            // inline flag yt-dlp's match strings use in practice.
            std::regex_constants::syntax_option_type flags = std::regex_constants::ECMAScript;
            std::string pat = b;
            if (pat.rfind("(?i)", 0) == 0) {
                pat = pat.substr(4);
                flags |= std::regex_constants::icase;
            }
            return std::regex_search(a, std::regex(pat, flags));
        } catch (...) { return false; }
    }
    return false;
}

bool match_one(const std::string& filter_part, const Value& dct,
               const std::function<bool(const std::string&)>& is_incomplete) {
    static const std::regex bin_re(
        R"(([a-z_]+)\s*(!\s*)?(\*=|\^=|\$=|~=|<=|<|>=|>|=)(\s*\?)?\s*(?:(["'])(.+?)\5|(.+?)))");
    std::smatch m;
    std::string part = filter_part;
    size_t a = part.find_first_not_of(" \t"), b = part.find_last_not_of(" \t");
    part = a == std::string::npos ? "" : part.substr(a, b - a + 1);
    if (std::regex_match(part, m, bin_re)) {
        std::string key = m[1].str();
        bool negated = m[2].matched;
        std::string op = m[3].str();
        bool none_inclusive = m[4].matched;
        std::string comp_str;
        if (m[5].matched) {
            comp_str = m[6].str();
            std::string q = m[5].str();
            std::string from = "\\" + q;
            size_t p = 0;
            while ((p = comp_str.find(from, p)) != std::string::npos) { comp_str.replace(p, 2, q); p += 1; }
        } else {
            comp_str = m[7].str();
        }
        const Value* actual_p = dct.is_object() ? dct.find(key) : nullptr;
        bool actual_missing = actual_p == nullptr || actual_p->is_null();
        std::optional<double> numeric;
        if (!actual_missing && actual_p->is_number()) numeric = numeric_comparison_value(comp_str);
        static const std::set<std::string> STRING_OPS = {"*=", "^=", "$=", "~="};
        if (numeric && STRING_OPS.count(op)) throw std::invalid_argument("Operator " + op + " only supports string values!");
        if (actual_missing) return is_incomplete(key) || none_inclusive;
        Value comp = numeric ? Value(*numeric) : Value(comp_str);
        bool res = apply_op(op, *actual_p, comp);
        return negated ? !res : res;
    }
    static const std::regex unary_re(R"((!?)\s*([a-z_]+))");
    if (std::regex_match(part, m, unary_re)) {
        bool negated = m[1].matched && m[1].str() == "!";
        std::string key = m[2].str();
        const Value* actual_p = dct.is_object() ? dct.find(key) : nullptr;
        bool actual_missing = actual_p == nullptr || actual_p->is_null();
        if (is_incomplete(key) && actual_missing) return true;
        bool res;
        if (actual_p && actual_p->is_bool()) res = negated ? !actual_p->as_bool() : actual_p->as_bool();
        else res = negated ? actual_missing : !actual_missing;
        return res;
    }
    throw std::invalid_argument("Invalid filter part '" + filter_part + "'");
}

// Split on unescaped '&' (Python: re.split(r'(?<!\\)&', ...)).
std::vector<std::string> split_filter(const std::string& s) {
    std::vector<std::string> out;
    std::string cur;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '&' && (i == 0 || s[i - 1] != '\\')) { out.push_back(cur); cur.clear(); }
        else cur += s[i];
    }
    out.push_back(cur);
    return out;
}
}  // namespace

bool match_str(const std::string& filter_str, const Value& dct, bool incomplete) {
    auto is_inc = [incomplete](const std::string&) { return incomplete; };
    for (auto part : split_filter(filter_str)) {
        std::string p = part;
        size_t pos = 0;
        while ((pos = p.find("\\&", pos)) != std::string::npos) { p.replace(pos, 2, "&"); pos += 1; }
        if (!match_one(p, dct, is_inc)) return false;
    }
    return true;
}
bool match_str(const std::string& filter_str, const Value& dct, const std::set<std::string>& incomplete) {
    auto is_inc = [&](const std::string& k) { return incomplete.count(k) > 0; };
    for (auto part : split_filter(filter_str)) {
        std::string p = part;
        size_t pos = 0;
        while ((pos = p.find("\\&", pos)) != std::string::npos) { p.replace(pos, 2, "&"); pos += 1; }
        if (!match_one(p, dct, is_inc)) return false;
    }
    return true;
}

std::tuple<std::optional<long long>, std::optional<long long>, std::optional<long long>>
parse_http_range(const std::string& range) {
    if (range.empty()) return {std::nullopt, std::nullopt, std::nullopt};
    static const std::regex re(R"(bytes[ =](\d+)-(\d+)?(?:/(\d+))?)");
    std::smatch m;
    if (!std::regex_search(range, m, re)) return {std::nullopt, std::nullopt, std::nullopt};
    std::optional<long long> start = std::stoll(m[1].str());
    std::optional<long long> end = m[2].matched ? std::optional<long long>(std::stoll(m[2].str())) : std::nullopt;
    std::optional<long long> total = m[3].matched ? std::optional<long long>(std::stoll(m[3].str())) : std::nullopt;
    return {start, end, total};
}

std::pair<std::optional<std::string>, size_t> determine_file_encoding(const std::vector<uint8_t>& data) {
    static const std::vector<std::pair<std::vector<uint8_t>, std::string>> BOMS = {
        {{0xEF, 0xBB, 0xBF}, "utf-8"},
        {{0x00, 0x00, 0xFE, 0xFF}, "utf-32-be"},
        {{0xFF, 0xFE, 0x00, 0x00}, "utf-32-le"},
        {{0xFF, 0xFE}, "utf-16-le"},
        {{0xFE, 0xFF}, "utf-16-be"},
    };
    for (auto& bom : BOMS) {
        if (data.size() >= bom.first.size() &&
            std::equal(bom.first.begin(), bom.first.end(), data.begin()))
            return {bom.second, bom.first.size()};
    }
    std::vector<uint8_t> stripped;
    for (uint8_t b : data) if (b != 0) stripped.push_back(b);
    std::string text(stripped.begin(), stripped.end());
    // Python: re.match(rb'(?m)^#\s*coding\s*:\s*(\S+)\s*$', data) — std::regex
    // has no (?m), so scan line by line with regex_match instead.
    static const std::regex line_re(R"(^#\s*coding\s*:\s*(\S+)\s*$)");
    size_t pos = 0;
    while (pos <= text.size()) {
        size_t nl = text.find('\n', pos);
        std::string line = text.substr(pos, nl == std::string::npos ? std::string::npos : nl - pos);
        std::smatch m;
        if (std::regex_match(line, m, line_re)) return {m[1].str(), 0};
        if (nl == std::string::npos) break;
        pos = nl + 1;
    }
    return {std::nullopt, 0};
}

static std::string value_to_cli_str(const Value& v) {
    if (v.is_string()) return v.as_string();
    if (v.is_bool()) return v.as_bool() ? "True" : "False";
    if (v.is_number()) {
        double d = v.as_number();
        if (d == std::trunc(d) && std::fabs(d) < 9e15) return std::to_string((long long)d);
        char buf[64];
        std::snprintf(buf, sizeof buf, "%.17g", d);
        return buf;
    }
    return v.dump();
}
std::vector<std::string> cli_option(const Value& params, const std::string& command_option,
                                    const std::string& param,
                                    const std::optional<std::string>& separator) {
    const Value* v = params.is_object() ? params.find(param) : nullptr;
    if (!v || v->is_null()) return {};
    if (!separator) return {command_option, value_to_cli_str(*v)};
    return {command_option + *separator + value_to_cli_str(*v)};
}
std::vector<std::string> cli_bool_option(const Value& params, const std::string& command_option,
                                         const std::string& param, const std::string& true_value,
                                         const std::string& false_value,
                                         const std::optional<std::string>& separator) {
    const Value* v = params.is_object() ? params.find(param) : nullptr;
    if (!v || v->is_null()) return {};
    // cli_option on {True: true_value, False: false_value} with param=True/False.
    Value tmp = Value::object({});
    tmp.set(v->as_bool() ? "True" : "False", v->as_bool() ? Value(true_value) : Value(false_value));
    return cli_option(tmp, command_option, v->as_bool() ? "True" : "False", separator);
}
std::vector<std::string> cli_valueless_option(const Value& params, const std::string& command_option,
                                              const std::string& param, const Value& expected_value) {
    const Value* v = params.is_object() ? params.find(param) : nullptr;
    if (v && v->dump() == expected_value.dump()) return {command_option};
    return {};
}
std::vector<std::string> cli_configuration_args(const Value& argdict,
                                                const std::vector<Value>& keys,
                                                const std::vector<std::string>& def,
                                                bool use_compat) {
    if (argdict.is_array()) {
        if (use_compat) {
            std::vector<std::string> out;
            for (auto& v : argdict.as_array()) out.push_back(value_to_cli_str(v));
            return out;
        }
        return def;
    }
    if (argdict.is_null()) return def;
    for (const Value& key_list : keys) {
        std::vector<Value> key_items = variadic(key_list).as_array();
        std::vector<Value> arg_list;
        for (const Value& k : key_items) {
            if (!k.is_string()) continue;
            std::string low = k.as_string();
            for (auto& c : low) c = (char)std::tolower((unsigned char)c);
            const Value* v = argdict.find(low);
            if (v && !v->is_null()) arg_list.push_back(*v);
        }
        if (!arg_list.empty()) {
            std::vector<std::string> out;
            for (auto& args : arg_list)
                if (args.is_array()) for (auto& a : args.as_array()) out.push_back(value_to_cli_str(a));
            return out;
        }
    }
    return def;
}

// detect_exe_version is defined in jsruntime.cpp (with the Python default
// pattern when version_re is empty); utils_misc.hpp declares it.

static std::optional<std::string> run_exe_output(const std::string& exe,
                                                 const std::vector<std::string>& args) {
    int pipefd[2];
    if (pipe(pipefd) != 0) return std::nullopt;
    pid_t pid = fork();
    if (pid < 0) { close(pipefd[0]); close(pipefd[1]); return std::nullopt; }
    if (pid == 0) {
        dup2(pipefd[1], STDOUT_FILENO);
        dup2(pipefd[1], STDERR_FILENO);
        close(pipefd[0]);
        close(pipefd[1]);
        std::vector<const char*> argv;
        argv.push_back(exe.c_str());
        for (auto& a : args) argv.push_back(a.c_str());
        argv.push_back(nullptr);
        execvp(exe.c_str(), const_cast<char* const*>(argv.data()));
        _exit(127);
    }
    close(pipefd[1]);
    std::string out;
    char buf[4096];
    ssize_t n;
    while ((n = read(pipefd[0], buf, sizeof buf)) > 0) out.append(buf, (size_t)n);
    close(pipefd[0]);
    int status = 0;
    waitpid(pid, &status, 0);
    if (!WIFEXITED(status)) return std::nullopt;
    if (WEXITSTATUS(status) == 127) return std::nullopt;
    return out;
}
std::string check_executable(const std::string& exe, const std::vector<std::string>& args) {
    // Popen.run raises OSError only when the binary cannot be started.
    // Detect that via a fork/exec probe that ignores the exit code.
    int pipefd[2];
    if (pipe(pipefd) != 0) return "";
    pid_t pid = fork();
    if (pid < 0) { close(pipefd[0]); close(pipefd[1]); return ""; }
    if (pid == 0) {
        int devnull = open("/dev/null", O_WRONLY);
        if (devnull >= 0) { dup2(devnull, STDOUT_FILENO); dup2(devnull, STDERR_FILENO); }
        close(pipefd[0]);
        close(pipefd[1]);
        std::vector<const char*> argv;
        argv.push_back(exe.c_str());
        for (auto& a : args) argv.push_back(a.c_str());
        argv.push_back(nullptr);
        execvp(exe.c_str(), const_cast<char* const*>(argv.data()));
        _exit(127);
    }
    close(pipefd[0]);
    close(pipefd[1]);
    int status = 0;
    waitpid(pid, &status, 0);
    if (!WIFEXITED(status) || WEXITSTATUS(status) == 127) return "";
    return exe;
}
std::optional<std::string> get_exe_version(const std::string& exe,
                                           const std::vector<std::string>& args,
                                           const std::string& version_re,
                                           const std::vector<std::string>& unrecognized) {
    auto out = run_exe_output(exe, args);
    if (!out) return std::nullopt;
    if (out->empty()) return std::string("");  // Python: `out and detect...` is ''
    return detect_exe_version(*out, version_re, unrecognized.empty() ? "present" : unrecognized[0]);
}

std::string shell_quote_args(const std::vector<std::string>& args) {
    return args_to_str(args);
}

// ---- LazyList ----
LazyList::LazyList(Generator gen, bool reverse) : state_(std::make_shared<State>()) {
    state_->gen = std::move(gen);
    state_->reversed = reverse;
}
LazyList::LazyList(std::vector<Value> items, bool reverse) : state_(std::make_shared<State>()) {
    size_t idx = 0;
    std::vector<Value> copy = items;
    state_->gen = [copy, idx]() mutable -> std::optional<Value> {
        if (idx >= copy.size()) return std::nullopt;
        return copy[idx++];
    };
    state_->reversed = reverse;
}
LazyList LazyList::reversed() const {
    LazyList out(*this);
    out.state_ = state_;
    // __reversed__ shares iterable+cache but flips the flag on a new object
    // that shares state; emulate by copying the shared state pointer and
    // toggling via a fresh State sharing the same gen/cache.
    auto ns = std::make_shared<State>(*state_);
    ns->reversed = !state_->reversed;
    out.state_ = ns;
    return out;
}
LazyList LazyList::copy() const {
    LazyList out(*this);
    out.state_ = std::make_shared<State>(*state_);
    return out;
}
void LazyList::pull(long long n) {
    while (n > 0 && !state_->exhausted) {
        auto v = state_->gen();
        if (!v) { state_->exhausted = true; break; }
        state_->cache.push_back(*v);
        --n;
    }
}
void LazyList::exhaust_state() {
    if (state_->exhausted) return;
    while (true) {
        auto v = state_->gen();
        if (!v) break;
        state_->cache.push_back(*v);
    }
    state_->exhausted = true;
}
std::vector<Value> LazyList::exhaust() {
    exhaust_state();
    if (!state_->reversed) return state_->cache;
    return std::vector<Value>(state_->cache.rbegin(), state_->cache.rend());
}
std::vector<Value> LazyList::cache() const { return state_->cache; }

// Python list slicing on a vector.
static std::vector<Value> py_slice(const std::vector<Value>& v, std::optional<long long> start,
                                   std::optional<long long> stop, long long step) {
    long long n = (long long)v.size();
    auto norm = [&](std::optional<long long> idx, long long def) {
        long long i = idx.has_value() ? *idx : def;
        if (i < 0) i += n;
        return i;
    };
    std::vector<Value> out;
    if (step > 0) {
        long long s = norm(start, 0), e = norm(stop, n);
        if (s < 0) s = 0;
        if (e > n) e = n;
        for (long long i = s; i < e; i += step) out.push_back(v[(size_t)i]);
    } else {
        long long s = norm(start, n - 1), e = norm(stop, -n - 1);
        if (s >= n) s = n - 1;
        if (e < -1) e = -1;
        for (long long i = s; i > e; i += step) out.push_back(v[(size_t)i]);
    }
    return out;
}
Value LazyList::at(long long idx) {
    if (state_->reversed) idx = reverse_index(idx);
    bool need_exhaust = idx < 0;
    if (!need_exhaust) {
        long long n = idx + 1 - (long long)state_->cache.size();
        if (n > 0) pull(n);
        if (idx < 0 || idx >= (long long)state_->cache.size()) throw std::out_of_range("LazyList index out of range");
        return state_->cache[(size_t)idx];
    }
    exhaust_state();
    long long n = (long long)state_->cache.size();
    long long i = idx < 0 ? idx + n : idx;
    if (i < 0 || i >= n) throw std::out_of_range("LazyList index out of range");
    return state_->cache[(size_t)i];
}
std::vector<Value> LazyList::slice(std::optional<long long> start, std::optional<long long> stop, long long step) {
    std::optional<long long> s = start, e = stop;
    long long st = step;
    if (state_->reversed) {
        s = start.has_value() ? std::optional<long long>(reverse_index(*start)) : std::nullopt;
        e = stop.has_value() ? std::optional<long long>(reverse_index(*stop)) : std::nullopt;
        st = -step;
    }
    bool need_exhaust = (s.has_value() && *s < 0) || (e.has_value() && *e < 0) ||
                        (!s.has_value() && st < 0) || (!e.has_value() && st > 0);
    if (need_exhaust) {
        exhaust_state();
        return py_slice(state_->cache, s, e, st);
    }
    long long need = std::max(s.value_or(0), e.value_or(0)) + 1 - (long long)state_->cache.size();
    if (need > 0) pull(need);
    return py_slice(state_->cache, s, e, st);
}
size_t LazyList::size() {
    exhaust_state();
    return state_->cache.size();
}
bool LazyList::empty() {
    try {
        (void)at(state_->reversed ? -1 : 0);
        return false;
    } catch (...) {
        return true;
    }
}
std::vector<Value> LazyList::to_vector() {
    if (state_->reversed) return exhaust();
    exhaust_state();
    return state_->cache;
}

// ---- PagedList ----
PagedList::PagedList(PageFunc pagefunc, long long pagesize, bool use_cache)
    : pagefunc_(std::move(pagefunc)), pagesize_(pagesize), use_cache_(use_cache) {}
std::vector<Value> PagedList::getpage(long long pagenum) {
    auto it = cache_.find(pagenum);
    if (it != cache_.end()) return it->second;
    std::vector<Value> page;
    if (pagecount_ < 0 || pagenum <= pagecount_) page = pagefunc_(pagenum);
    if (use_cache_) cache_[pagenum] = page;
    return page;
}
std::vector<Value> PagedList::getslice(long long start, std::optional<long long> end) {
    if (end && start >= *end) return {};
    return getslice_impl(start, end);
}
Value PagedList::at(long long idx) {
    if (idx < 0) throw std::invalid_argument("indices must be non-negative integers");
    auto entries = getslice(idx, idx + 1);
    if (entries.empty()) throw std::out_of_range("PagedList index out of range");
    return entries[0];
}
bool PagedList::empty() { return getslice(0, 1).empty(); }
size_t PagedList::size() { return getslice().size(); }

std::vector<Value> OnDemandPagedList::getslice_impl(long long start, std::optional<long long> end) {
    std::vector<Value> out;
    for (long long pagenum = start / pagesize_; ; ++pagenum) {
        long long firstid = pagenum * pagesize_;
        long long nextfirstid = firstid + pagesize_;
        if (start >= nextfirstid) continue;
        long long startv = (firstid <= start && start < nextfirstid) ? (start % pagesize_) : 0;
        std::optional<long long> endv;
        if (end && firstid <= *end && *end <= nextfirstid) endv = ((*end - 1) % pagesize_) + 1;
        std::vector<Value> page;
        try {
            page = getpage(pagenum);
        } catch (...) {
            pagecount_ = pagenum - 1;
            throw;
        }
        std::vector<Value> part = page;
        if (startv != 0 || endv) {
            long long e = endv.value_or((long long)part.size());
            if (startv < (long long)part.size())
                part = std::vector<Value>(part.begin() + startv, part.begin() + std::min(e, (long long)part.size()));
            else part.clear();
        }
        out.insert(out.end(), part.begin(), part.end());
        if ((long long)part.size() + startv < pagesize_) break;
        if (end && *end == nextfirstid) break;
    }
    return out;
}

InAdvancePagedList::InAdvancePagedList(PageFunc pagefunc, long long pagecount, long long pagesize)
    : PagedList(pagefunc, pagesize, true) {
    pagecount_ = pagecount;
}
std::vector<Value> InAdvancePagedList::getslice_impl(long long start, std::optional<long long> end) {
    std::vector<Value> out;
    long long start_page = start / pagesize_;
    long long end_page = pagecount_ < 0 ? (end ? (*end / pagesize_ + 1) : 0)
                                        : (end ? std::min(pagecount_, *end / pagesize_ + 1) : pagecount_);
    long long skip_elems = start - start_page * pagesize_;
    std::optional<long long> only_more = end ? std::optional<long long>(*end - start) : std::nullopt;
    for (long long pagenum = start_page; pagenum < end_page; ++pagenum) {
        std::vector<Value> page = getpage(pagenum);
        if (skip_elems) {
            if (skip_elems < (long long)page.size())
                page = std::vector<Value>(page.begin() + skip_elems, page.end());
            else page.clear();
            skip_elems = 0;
        }
        if (only_more) {
            if ((long long)page.size() < *only_more) {
                only_more = *only_more - (long long)page.size();
            } else {
                out.insert(out.end(), page.begin(), page.begin() + *only_more);
                break;
            }
        }
        out.insert(out.end(), page.begin(), page.end());
    }
    return out;
}

// ---- RetryManager ----
RetryManager::RetryManager(int retries, ErrorCallback error_callback)
    : retries_(retries), callback_(std::move(error_callback)) {}
bool RetryManager::next() {
    if (state_ == State::kSet) {
        if (callback_) callback_(error_, attempt_, retries_);
        if (attempt_ > retries_) return false;
        state_ = State::kFresh;
        ++attempt_;
        return true;
    }
    if (state_ == State::kNone) {
        state_ = State::kFresh;
        ++attempt_;
        return true;
    }
    return false;
}
void RetryManager::set_error(const std::string& error) {
    state_ = State::kSet;
    error_ = error;
}
void RetryManager::clear_error() {
    state_ = State::kNone;
    error_.clear();
}
void RetryManager::decrement_attempt() {
    if (attempt_ > 0) --attempt_;
}
void report_retry(const std::string& e, int count, int retries, std::optional<double> sleep_seconds,
                  const std::function<void(const std::string&)>& warn,
                  const std::function<void(const std::string&)>& info) {
    if (count > retries) throw std::runtime_error(e);
    if (count == 0) {
        if (warn) warn(e);
        return;
    }
    if (warn) warn(e + ". Retrying (" + std::to_string(count) + "/" + std::to_string(retries) + ")...");
    if (sleep_seconds && *sleep_seconds > 0) {
        if (info) info("Sleeping " + std::to_string(*sleep_seconds) + " seconds ...");
        usleep((useconds_t)(*sleep_seconds * 1000000));
    }
}

// ---- match_filter_func ----

MatchFilterFunc::MatchFilterFunc(std::vector<std::string> filters,
                                 std::optional<MatchFilterFunc> breaking)
    : filters_(std::move(filters)) {
    // Python: filters = set(variadic(filters or [])); '-' is interactive.
    filters_ = ordered_set(filters_);
    auto it = std::find(filters_.begin(), filters_.end(), "-");
    if (it != filters_.end()) {
        interactive_ = true;
        filters_.erase(it);
    }
    if (breaking) breaking_ = std::make_shared<const MatchFilterFunc>(std::move(*breaking));
}

MatchFilterResult MatchFilterFunc::operator()(const Value& info_dict, bool incomplete) const {
    if (breaking_) {
        MatchFilterResult bret = (**breaking_)(info_dict, incomplete);
        if (bret.outcome != MatchFilterOutcome::Pass)
            throw RejectedVideoReached(bret.reason);
    }
    bool passes = filters_.empty();
    if (!passes) {
        for (const auto& f : filters_) {
            if (match_str(f, info_dict, incomplete)) {
                passes = true;
                break;
            }
        }
    }
    if (passes) {
        if (interactive_ && !incomplete)
            return {MatchFilterOutcome::Prompt, ""};
        return {MatchFilterOutcome::Pass, ""};
    }
    std::string title = info_dict.get_string("title");
    if (title.empty()) title = info_dict.get_string("id");
    if (title.empty()) title = "entry";
    std::string filter_str;
    for (size_t i = 0; i < filters_.size(); ++i) {
        if (i) filter_str += ") | (";
        // Python: map(str.strip, filters)
        std::string f = filters_[i];
        size_t a = f.find_first_not_of(" \t\r\n");
        size_t b = f.find_last_not_of(" \t\r\n");
        filter_str += (a == std::string::npos) ? "" : f.substr(a, b - a + 1);
    }
    return {MatchFilterOutcome::Reject,
            title + " does not pass filter (" + filter_str + "), skipping .."};
}

std::optional<MatchFilterFunc> match_filter_func(
    std::vector<std::string> filters,
    std::optional<std::vector<std::string>> breaking_filters) {
    if (filters.empty() && (!breaking_filters || breaking_filters->empty()))
        return std::nullopt;
    std::optional<MatchFilterFunc> breaking;
    if (breaking_filters && !breaking_filters->empty())
        breaking = match_filter_func(*breaking_filters);
    return MatchFilterFunc(std::move(filters), std::move(breaking));
}

// ---- setproctitle ----

void setproctitle(const std::string& title) {
#if defined(__linux__)
    // PR_SET_NAME = 15. Python ignores a missing prctl the same way
    // (AttributeError -> return); here the call is unconditional on
    // Linux and its return value is ignored.
    prctl(PR_SET_NAME, title.c_str(), 0, 0, 0);
#else
    (void)title;
#endif
}

// ---- locked_file ----

LockedFile::LockedFile(const std::string& filename, const std::string& mode, bool block)
    : mode_(mode) {
    static const std::set<std::string> kModes = {"r", "rb", "a", "ab", "w", "wb"};
    if (!kModes.count(mode))
        throw std::invalid_argument("locked_file: unsupported mode '" + mode + "'");
    bool writable = mode.find_first_of("wax+") != std::string::npos;
    bool readable = mode.find_first_of("r+") != std::string::npos;
    int flags = O_CLOEXEC;
    if (writable) flags |= O_CREAT;
    if (mode.find('a') != std::string::npos) flags |= O_APPEND;
    if (writable && readable) flags |= O_RDWR;
    else if (writable) flags |= O_WRONLY;
    else flags |= O_RDONLY;
    fd_ = ::open(filename.c_str(), flags, 0666);
    if (fd_ < 0)
        throw std::system_error(errno, std::generic_category(), "locked_file: open " + filename);
    bool exclusive = mode.find('r') == std::string::npos;
    int op = exclusive ? LOCK_EX : LOCK_SH;
    if (!block) op |= LOCK_NB;
    if (::flock(fd_, op) != 0) {
        int e = errno;
        ::close(fd_);
        fd_ = -1;
        throw std::system_error(e, std::generic_category(), "locked_file: flock " + filename);
    }
    locked_ = true;
    if (mode.find('w') != std::string::npos) {
        // O_TRUNC only after locking; ESPIPE (FIFO) is expected.
        if (::ftruncate(fd_, 0) != 0 && errno != ESPIPE) {
            int e = errno;
            ::close(fd_);
            fd_ = -1;
            throw std::system_error(e, std::generic_category(), "locked_file: truncate " + filename);
        }
    }
}

LockedFile LockedFile::open_without_lock(const std::string& filename, const std::string& mode) {
    static const std::set<std::string> kModes = {"r", "rb", "a", "ab", "w", "wb"};
    if (!kModes.count(mode))
        throw std::invalid_argument("locked_file: unsupported mode '" + mode + "'");
    bool writable = mode.find_first_of("wax+") != std::string::npos;
    bool readable = mode.find_first_of("r+") != std::string::npos;
    int flags = O_CLOEXEC;
    if (writable) flags |= O_CREAT;
    if (mode.find('a') != std::string::npos) flags |= O_APPEND;
    if (mode.find('w') != std::string::npos) flags |= O_TRUNC;
    if (writable && readable) flags |= O_RDWR;
    else if (writable) flags |= O_WRONLY;
    else flags |= O_RDONLY;
    int fd = ::open(filename.c_str(), flags, 0666);
    if (fd < 0)
        throw std::system_error(errno, std::generic_category(), "open " + filename);
    LockedFile lf;
    lf.fd_ = fd;
    lf.mode_ = mode;
    lf.locked_ = false;
    return lf;
}

LockedFile::~LockedFile() { close(); }

LockedFile::LockedFile(LockedFile&& other) noexcept
    : fd_(other.fd_), locked_(other.locked_), mode_(std::move(other.mode_)) {
    other.fd_ = -1;
    other.locked_ = false;
}

LockedFile& LockedFile::operator=(LockedFile&& other) noexcept {
    if (this != &other) {
        close();
        fd_ = other.fd_;
        locked_ = other.locked_;
        mode_ = std::move(other.mode_);
        other.fd_ = -1;
        other.locked_ = false;
    }
    return *this;
}

void LockedFile::close() {
    if (fd_ >= 0) {
        ::close(fd_);
        fd_ = -1;
    }
    locked_ = false;
}

std::vector<uint8_t> LockedFile::read(size_t n) {
    std::vector<uint8_t> buf(n);
    size_t got = 0;
    while (got < n) {
        ssize_t r = ::read(fd_, buf.data() + got, n - got);
        if (r < 0) {
            if (errno == EINTR) continue;
            throw std::system_error(errno, std::generic_category(), "locked_file: read");
        }
        if (r == 0) break;
        got += (size_t)r;
    }
    buf.resize(got);
    return buf;
}

std::vector<uint8_t> LockedFile::read_all() {
    std::vector<uint8_t> out;
    uint8_t chunk[8192];
    for (;;) {
        ssize_t r = ::read(fd_, chunk, sizeof(chunk));
        if (r < 0) {
            if (errno == EINTR) continue;
            throw std::system_error(errno, std::generic_category(), "locked_file: read");
        }
        if (r == 0) break;
        out.insert(out.end(), chunk, chunk + r);
    }
    return out;
}

void LockedFile::write(const std::vector<uint8_t>& data) {
    size_t off = 0;
    while (off < data.size()) {
        ssize_t w = ::write(fd_, data.data() + off, data.size() - off);
        if (w < 0) {
            if (errno == EINTR) continue;
            throw std::system_error(errno, std::generic_category(), "locked_file: write");
        }
        off += (size_t)w;
    }
}

void LockedFile::write(const std::string& s) {
    write(std::vector<uint8_t>(s.begin(), s.end()));
}

// ---- sanitize_open ----

OpenedFile sanitize_open(const std::string& filename, const std::string& open_mode) {
    if (filename == "-")
        return {std::nullopt, filename, true, false};
    std::string name = filename;
    for (int attempt = 0; attempt < 2; ++attempt) {
        try {
            try {
                LockedFile lf(name, open_mode, false);
                return {std::move(lf), name, false, false};
            } catch (const std::system_error&) {
                LockedFile plain = LockedFile::open_without_lock(name, open_mode);
                // Plain open used (locking unavailable or lock call
                // failed); the file is opened without a lock, like
                // Python's LockingUnsupportedError path on win32.
                return {std::move(plain), name, false, true};
            }
        } catch (const std::system_error& err) {
            if (attempt || err.code().value() == EACCES) throw;
            std::string old = name;
            name = sanitize_path(name);
            if (old == name) throw;
        }
    }
    throw std::system_error(EIO, std::generic_category(), "sanitize_open: " + filename);
}

}  // namespace ytdlp
