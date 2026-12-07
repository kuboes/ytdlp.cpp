#include "utils_str.hpp"
#include "infodict.hpp"
#include <algorithm>
#include <cctype>
#include <regex>
#include <sstream>

namespace ytdlp {
namespace {

std::string json_quote(const std::string& s) { return json_escape(s); }

bool is_json_value(const std::string& s) {
    try { (void)parse_json(s); return true; } catch (...) { return false; }
}

// Escape the *contents* of a JS string into JSON string contents.
std::string process_escapes(const std::string& v) {
    static const std::string passthrough = "\"\\bfnrtu";
    std::string out;
    for (size_t i = 0; i < v.size(); ++i) {
        char c = v[i];
        if (c == '"') { out += "\\\""; continue; }
        if (c == '\\' && i + 1 < v.size()) {
            char e = v[++i];
            if (e == '\n') continue;
            if (passthrough.find(e) != std::string::npos) { out += '\\'; out += e; }
            else if (e == 'x') out += "\\u00";
            else out += e;
            continue;
        }
        out += c;
    }
    return out;
}

std::string template_substitute_inner(const std::string& inner,
                                      const std::map<std::string, std::string>& vars, bool strict) {
    std::string evaluated = js_to_json(inner, vars, strict);
    if (!evaluated.empty() && evaluated[0] == '"') {
        try {
            Value v = parse_json(evaluated);
            if (v.is_string()) return v.as_string();
        } catch (...) {}
    }
    return evaluated;
}

// Find the end (index just past the closing quote) of a string starting at
// pos (code[pos] is the quote). Returns npos if unterminated.
size_t string_end(const std::string& s, size_t pos) {
    char q = s[pos];
    for (size_t i = pos + 1; i < s.size(); ++i) {
        if (s[i] == '\\') { ++i; continue; }
        if (s[i] == q) return i + 1;
        if (q != '`' && s[i] == '\n') return std::string::npos;
    }
    return std::string::npos;
}

std::string regex_replace_fn(const std::string& s, const std::regex& re,
                             const std::function<std::string(const std::smatch&)>& fn) {
    std::string out;
    auto it = std::sregex_iterator(s.begin(), s.end(), re);
    size_t last = 0;
    for (auto itr = it; itr != std::sregex_iterator(); ++itr) {
        auto m = *itr;
        out += s.substr(last, (size_t)m.position() - last);
        out += fn(m);
        last = (size_t)m.position() + m.length();
    }
    out += s.substr(last);
    return out;
}

}  // namespace

std::string truncate_string(const std::string& s, size_t left, size_t right) {
    if (s.size() <= left + right) return s;
    std::string out = s.substr(0, left - 3) + "...";
    if (right) out += s.substr(s.size() - right);
    return out;
}
std::string remove_quotes(const std::string& s) {
    if (s.size() < 2) return s;
    if ((s[0] == '"' && s.back() == '"') || (s[0] == '\'' && s.back() == '\'')) return s.substr(1, s.size() - 2);
    return s;
}
std::string remove_start(const std::string& s, const std::string& start) {
    return s.rfind(start, 0) == 0 ? s.substr(start.size()) : s;
}
std::string remove_end(const std::string& s, const std::string& end) {
    return !end.empty() && s.size() >= end.size() && s.compare(s.size() - end.size(), end.size(), end) == 0
               ? s.substr(0, s.size() - end.size()) : s;
}

std::string uppercase_escape(const std::string& s) {
    return regex_replace_fn(s, std::regex(R"(\U[0-9a-fA-F]{8})"), [](const std::smatch& m) {
        unsigned long cp = std::stoul(m.str().substr(2), nullptr, 16);
        std::string out;
        if (cp < 0x80) out += (char)cp;
        else if (cp < 0x800) { out += (char)(0xC0 | (cp >> 6)); out += (char)(0x80 | (cp & 0x3F)); }
        else if (cp < 0x10000) { out += (char)(0xE0 | (cp >> 12)); out += (char)(0x80 | ((cp >> 6) & 0x3F)); out += (char)(0x80 | (cp & 0x3F)); }
        else { out += (char)(0xF0 | (cp >> 18)); out += (char)(0x80 | ((cp >> 12) & 0x3F)); out += (char)(0x80 | ((cp >> 6) & 0x3F)); out += (char)(0x80 | (cp & 0x3F)); }
        return out;
    });
}
std::string lowercase_escape(const std::string& s) {
    // Hand-rolled scan: std::regex (ECMAScript) rejects the \u escape
    // that the old regex_replace_fn implementation used.
    std::string out;
    for (size_t i = 0; i < s.size();) {
        if (s[i] == '\\' && i + 5 < s.size() && s[i + 1] == 'u') {
            bool hex = true;
            unsigned cp = 0;
            for (size_t j = 0; j < 4; ++j) {
                char c = s[i + 2 + j];
                cp <<= 4;
                if (c >= '0' && c <= '9') cp |= static_cast<unsigned>(c - '0');
                else if (c >= 'a' && c <= 'f') cp |= static_cast<unsigned>(c - 'a' + 10);
                else if (c >= 'A' && c <= 'F') cp |= static_cast<unsigned>(c - 'A' + 10);
                else hex = false;
            }
            if (hex && cp != 0) {
                if (cp < 0x80) {
                    out += static_cast<char>(cp);
                } else if (cp < 0x800) {
                    out += static_cast<char>(0xC0 | (cp >> 6));
                    out += static_cast<char>(0x80 | (cp & 0x3F));
                } else {
                    out += static_cast<char>(0xE0 | (cp >> 12));
                    out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
                    out += static_cast<char>(0x80 | (cp & 0x3F));
                }
                i += 6;
                continue;
            }
        }
        out += s[i++];
    }
    return out;
}

std::string limit_length(const std::string& s, size_t length) {
    // Python: s[:length - 3] + '...' when over the limit.
    if (s.size() > length && length >= 3) return s.substr(0, length - 3) + "...";
    return s;
}

std::vector<int> version_tuple(const std::string& v, bool lenient) {
    std::vector<int> out;
    std::string norm = v;
    std::replace(norm.begin(), norm.end(), '-', '.');
    std::stringstream ss(norm);
    std::string part;
    while (std::getline(ss, part, '.')) {
        try {
            size_t used = 0;
            int n = std::stoi(part, &used);
            if (used != part.size() && !lenient) { /* Python int() fails */ }
            out.push_back(n);
        } catch (...) {
            if (lenient) out.push_back(0);
            else throw std::invalid_argument("Invalid version: " + v);
        }
    }
    return out;
}
bool is_outdated_version(const std::string& version, const std::string& limit, bool assume_new) {
    try {
        auto v = version_tuple(version), l = version_tuple(limit);
        size_t n = std::max(v.size(), l.size());
        v.resize(n, 0); l.resize(n, 0);
        return v < l;
    } catch (...) { return !assume_new; }
}

std::string args_to_str(const std::vector<std::string>& args) {
    // Python: shell_quote(args) (shlex.join on POSIX).
    std::string out;
    for (size_t i = 0; i < args.size(); ++i) {
        if (i) out += ' ';
        const std::string& a = args[i];
        if (a.empty()) { out += "''"; continue; }
        bool safe = true;
        for (char c : a) if (!(std::isalnum((unsigned char)c) || std::string("@%_+=:,./-").find(c) != std::string::npos)) { safe = false; break; }
        if (safe) { out += a; continue; }
        out += '\'';
        for (char c : a) { if (c == '\'') out += "'\''"; else out += c; }
        out += '\'';
    }
    return out;
}
std::string error_to_str(const std::exception& err) { return err.what(); }
std::string encode_compat_str(const std::string& s) { return s; }

int qualities_quality(const std::vector<std::string>& quality_ids, const std::string& qid) {
    for (size_t i = 0; i < quality_ids.size(); ++i)
        if (quality_ids[i] == qid) return (int)i;
    return -1;
}

std::map<std::string, std::string> parse_m3u8_attributes(const std::string& attrib) {
    std::map<std::string, std::string> out;
    static const std::regex re(R"(([^=,\s]+)=("(?:[^"\\]|\\.)*"|[^,]*))");
    for (auto it = std::sregex_iterator(attrib.begin(), attrib.end(), re); it != std::sregex_iterator(); ++it) {
        std::string v = (*it)[2].str();
        if (v.size() >= 2 && v[0] == '"' && v.back() == '"') v = v.substr(1, v.size() - 2);
        out[(*it)[1].str()] = v;
    }
    return out;
}

std::string encode_base_n(long long num, int n, const std::string& table) {
    std::string t = table.empty() ? "0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ" : table;
    if (n > 0) {
        if (n > (int)t.size()) throw std::invalid_argument("base exceeds table length");
        t = t.substr(0, (size_t)n);
    } else n = (int)t.size();
    if (num == 0) return std::string(1, t[0]);
    std::string out;
    bool neg = num < 0;
    unsigned long long v = neg ? (unsigned long long)(-num) : (unsigned long long)num;
    while (v) { out = t[v % (unsigned)n] + out; v /= (unsigned)n; }
    return neg ? "-" + out : out;
}
long long decode_base_n(const std::string& s, int n, const std::string& table) {
    std::string t = table.empty() ? "0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ" : table;
    if (n > 0) {
        if (n > (int)t.size()) throw std::invalid_argument("base exceeds table length");
        t = t.substr(0, (size_t)n);
    } else n = (int)t.size();
    long long out = 0;
    for (char c : s) {
        size_t pos = t.find(c);
        if (pos == std::string::npos) throw std::invalid_argument("Invalid base-n digit");
        out = out * n + (long long)pos;
    }
    return out;
}
std::string caesar(const std::string& s, const std::string& alphabet, int shift) {
    std::string out = s;
    int n = (int)alphabet.size();
    for (auto& c : out) {
        size_t p = alphabet.find(c);
        if (p != std::string::npos) c = alphabet[(p + shift % n + n) % n];
    }
    return out;
}
std::string rot47(const std::string& s) {
    std::string out = s;
    for (auto& c : out) {
        if (c >= '!' && c <= '~') c = (char)('!' + (c - '!' + 47) % 94);
    }
    return out;
}
long long urshift(long long val, int n) {
    return (long long)((unsigned long long)(uint32_t)val >> n);
}

std::optional<std::string> decode_packed_codes(const std::string& code) {
    static const std::regex re(R"(\}\('(.+)',(\d+),(\d+),'([^']+)'\.split\('\|'\)\))");
    std::smatch m;
    if (!std::regex_search(code, m, re)) return std::nullopt;
    std::string p = m[1].str();
    int a = std::stoi(m[2].str()), c = std::stoi(m[3].str());
    std::string k = m[4].str();
    std::vector<std::string> parts;
    size_t pos = 0;
    while (true) { size_t bar = k.find('|', pos); if (bar == std::string::npos) { parts.push_back(k.substr(pos)); break; } parts.push_back(k.substr(pos, bar - pos)); pos = bar + 1; }
    auto e = [&](int cc) -> std::string {
        if (cc < a) return "";
        return encode_base_n(cc, a);
    };
    while (c--) {
        if (c < (int)parts.size() && !parts[c].empty()) {
            std::string from = e(c);
            if (from.empty()) continue;
            // word-boundary replace of `from` with parts[c]
            std::string out;
            size_t i = 0;
            while (i < p.size()) {
                if (p.compare(i, from.size(), from) == 0 &&
                    (i == 0 || !(std::isalnum((unsigned char)p[i-1]) || p[i-1] == '_')) &&
                    (i + from.size() >= p.size() || !(std::isalnum((unsigned char)p[i+from.size()]) || p[i+from.size()] == '_'))) {
                    out += parts[c]; i += from.size();
                } else { out += p[i++]; }
            }
            p = out;
        }
    }
    return p;
}

std::string strip_jsonp(const std::string& code) {
    std::smatch m;
    // Use dotall emulation: std::regex has no (?s) in ECMAScript; do it manually.
    std::string s = code;
    // Find first '(' after func name and last ')'.
    size_t lp = s.find('(');
    if (lp == std::string::npos) return code;
    size_t rp = s.rfind(')');
    if (rp == std::string::npos || rp < lp) return code;
    std::string inner = s.substr(lp + 1, rp - lp - 1);
    std::string head = s.substr(0, lp);
    if (!std::regex_match(head, std::regex(R"(\s*(?:window\.)?[a-zA-Z0-9_.$]*\s*)"))) return code;
    return inner;
}

std::string js_to_json(const std::string& code_in, const std::map<std::string, std::string>& vars, bool strict) {
    std::string code = code_in;
    // Array(...) -> [...]
    code = regex_replace_fn(code, std::regex(R"((?:new\s+)?Array\((.*?)\))"), [](const std::smatch& m) {
        return "[" + m[1].str() + "]";
    });
    // new Map([...]) -> JSON object
    code = regex_replace_fn(code, std::regex(R"(new Map\((\[.*?\])?\))"), [&](const std::smatch& m) {
        if (!m[1].matched) return std::string("{}");
        try {
            Value v = parse_json(js_to_json(m[1].str(), vars));
            if (v.is_array()) {
                Value::Object obj;
                for (auto& item : v.as_array()) {
                    if (item.is_array() && item.as_array().size() >= 2)
                        obj.emplace_back(item.as_array()[0].is_string() ? item.as_array()[0].as_string()
                                        : item.as_array()[0].dump(), item.as_array()[1]);
                }
                return Value(obj).dump();
            }
        } catch (...) {}
        return std::string("{}");
    });
    if (!strict) {
        code = regex_replace_fn(code, std::regex(R"(new Date\(('(?:\\.|[^\\'])*'|"(?:\\.|[^\\"])*")\))"), [](const std::smatch& m) {
            return m[1].str();
        });
        code = regex_replace_fn(code, std::regex(R"(new \w+\((.*?)\))"), [](const std::smatch& m) {
            return json_quote(m[0].str());
        });
        code = regex_replace_fn(code, std::regex(R"(parseInt\([^\d]+(\d+)[^\d]+\))"), [](const std::smatch& m) {
            return m[1].str();
        });
        code = regex_replace_fn(code, std::regex(R"(\(function\([^)]*\)\s*\{[^}]*\}\s*\)\s*\(\s*(["'][^)]*["'])\s*\))"), [](const std::smatch& m) {
            return m[1].str();
        });
    }

    std::string out;
    size_t i = 0;
    auto is_ident_start = [](char c) { return std::isalpha((unsigned char)c) || c == '_' || c == '$'; };
    auto is_ident = [](char c) { return std::isalnum((unsigned char)c) || c == '_' || c == '$'; };
    while (i < code.size()) {
        char c = code[i];
        if (std::isspace((unsigned char)c)) { out += c; ++i; continue; }
        // Comments
        if (c == '/' && i + 1 < code.size() && code[i+1] == '*') {
            size_t e = code.find("*/", i + 2);
            i = e == std::string::npos ? code.size() : e + 2;
            continue;
        }
        if (c == '/' && i + 1 < code.size() && code[i+1] == '/') {
            size_t e = code.find('\n', i + 2);
            i = e == std::string::npos ? code.size() : e;
            continue;
        }
        // Trailing comma before ] or }
        if (c == ',') {
            size_t j = i + 1;
            while (j < code.size() && std::isspace((unsigned char)code[j])) ++j;
            if (j < code.size() && (code[j] == ']' || code[j] == '}')) { ++i; continue; }
            out += c; ++i; continue;
        }
        // Strings
        if (c == '\'' || c == '"' || c == '`') {
            size_t e = string_end(code, i);
            if (e == std::string::npos) { out += code.substr(i); break; }
            std::string raw = code.substr(i + 1, e - i - 2);
            if (c == '`') {
                // ${...} substitution
                std::string sub;
                size_t k = 0;
                while (k < raw.size()) {
                    if (raw[k] == '$' && k + 1 < raw.size() && raw[k+1] == '{') {
                        size_t close = raw.find('}', k + 2);
                        if (close == std::string::npos) { sub += raw.substr(k); break; }
                        sub += template_substitute_inner(raw.substr(k + 2, close - k - 2), vars, strict);
                        k = close + 1;
                    } else sub += raw[k++];
                }
                out += json_quote(sub);
            } else {
                out += '"' + process_escapes(raw) + '"';
            }
            i = e;
            continue;
        }
        // void 0
        if (code.compare(i, 6, "void 0") == 0 || code.compare(i, 6, "void 0") == 0) { out += "null"; i += 6; continue; }
        if (code.compare(i, 4, "void") == 0 && i + 4 < code.size() && std::isspace((unsigned char)code[i+4])) {
            size_t j = i + 4;
            while (j < code.size() && std::isspace((unsigned char)code[j])) ++j;
            if (code.compare(j, 1, "0") == 0) { out += "null"; i = j + 1; continue; }
        }
        // Identifiers (with dotted chains)
        if (is_ident_start(c)) {
            size_t j = i;
            while (j < code.size() && (is_ident(code[j]) || code[j] == '.')) ++j;
            // Don't swallow a trailing '.' or a '.' followed by a digit
            while (j > i && code[j-1] == '.') --j;
            std::string v = code.substr(i, j - i);
            if (v == "true" || v == "false" || v == "null") out += v;
            else if (v == "undefined") out += "null";
            else if (vars.count(v)) {
                const std::string& val = vars.at(v);
                if (!strict) {
                    out += is_json_value(val) ? val : json_quote(val);
                } else out += val;
            } else if (!strict) out += json_quote(v);
            else throw std::invalid_argument("Unknown value: " + v);
            i = j;
            continue;
        }
        // Numbers: hex / octal / decimal keys
        if (std::isdigit((unsigned char)c)) {
            size_t j = i;
            if (code.compare(i, 2, "0x") == 0 || code.compare(i, 2, "0X") == 0) {
                j = i + 2;
                while (j < code.size() && std::isxdigit((unsigned char)code[j])) ++j;
                size_t k = j;
                while (k < code.size() && std::isspace((unsigned char)code[k])) ++k;
                bool is_key = k < code.size() && code[k] == ':';
                long long val = std::stoll(code.substr(i + 2, j - i - 2), nullptr, 16);
                out += is_key ? json_quote(std::to_string(val)) + ":" : std::to_string(val);
                i = j;
                continue;
            }
            while (j < code.size() && (std::isdigit((unsigned char)code[j]) || code[j] == '.')) ++j;
            std::string num = code.substr(i, j - i);
            size_t k = j;
            while (k < code.size() && std::isspace((unsigned char)code[k])) ++k;
            bool is_key = k < code.size() && code[k] == ':';
            // Octal: leading 0, all digits 0-7, length>1
            if (num.size() > 1 && num[0] == '0' && num.find('.') == std::string::npos &&
                num.find_first_not_of("01234567") == std::string::npos) {
                long long val = std::stoll(num, nullptr, 8);
                out += is_key ? json_quote(std::to_string(val)) + ":" : std::to_string(val);
            } else if (is_key) {
                out += json_quote(num) + ":";
            } else out += num;
            i = j;
            continue;
        }
        // '!' runs are dropped by Python's fix_kv
        if (c == '!') { ++i; continue; }
        out += c;
        ++i;
    }
    return out;
}

}  // namespace ytdlp
