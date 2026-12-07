// HTML helpers from yt_dlp/utils/_utils.py.
#include "utils_html.hpp"
#include <cctype>
#include <regex>
#include <sstream>
#include "html_entities.hpp"

namespace ytdlp {
namespace {

bool is_html_space(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f'; }

std::string lower_str(std::string s) {
    for (auto& c : s) c = (char)std::tolower((unsigned char)c);
    return s;
}

std::string utf8_encode(unsigned long cp) {
    std::string out;
    if (cp < 0x80) {
        out += (char)cp;
    } else if (cp < 0x800) {
        out += (char)(0xC0 | (cp >> 6));
        out += (char)(0x80 | (cp & 0x3F));
    } else if (cp < 0x10000) {
        out += (char)(0xE0 | (cp >> 12));
        out += (char)(0x80 | ((cp >> 6) & 0x3F));
        out += (char)(0x80 | (cp & 0x3F));
    } else {
        out += (char)(0xF0 | (cp >> 18));
        out += (char)(0x80 | ((cp >> 12) & 0x3F));
        out += (char)(0x80 | ((cp >> 6) & 0x3F));
        out += (char)(0x80 | (cp & 0x3F));
    }
    return out;
}

// _htmlentity_transform: entity_with_semicolon includes the ';'.
std::string htmlentity_transform(const std::string& with_semi) {
    std::string entity = with_semi.substr(0, with_semi.size() - 1); // strip ';'
    auto& n2c = detail::html_name2codepoint();
    auto it = n2c.find(entity);
    if (it != n2c.end()) return it->second;
    auto& h5 = detail::html5_entities();
    auto it5 = h5.find(with_semi);
    if (it5 != h5.end()) return it5->second;
    if (!entity.empty() && entity[0] == '#') {
        std::string numstr = entity.substr(1);
        unsigned long base = 10;
        if (!numstr.empty() && (numstr[0] == 'x' || numstr[0] == 'X')) {
            base = 16;
            numstr = numstr.substr(1);
        }
        if (!numstr.empty()) {
            try {
                size_t used = 0;
                unsigned long cp = std::stoul(numstr, &used, (int)base);
                if (used == numstr.size() && cp <= 0x10FFFF && !(cp >= 0xD800 && cp <= 0xDFFF))
                    return utf8_encode(cp);
            } catch (...) {
            }
        }
    }
    return "&" + entity + ";";
}

std::string regex_escape(const std::string& s) {
    static const std::string special = R"(\.^$|?*+()[]{}-)";
    std::string out;
    for (char c : s) {
        if (special.find(c) != std::string::npos) out += '\\';
        out += c;
    }
    return out;
}

std::string regex_replace_all(const std::string& s, const std::regex& re, const std::string& repl) {
    return std::regex_replace(s, re, repl);
}

// ---- single-tag scanner (CPython html.parser rules, see header) ----
struct ScannedTag {
    bool is_tag = false;      // false: not a start tag at pos ('<' + non-letter, comment, ...)
    bool is_end_tag = false;  // </name>
    bool self_closing = false;
    bool malformed = false;   // unterminated quote etc: no tag at all
    std::string name;         // as written
    // (name as written, value; nullopt == valueless attribute)
    std::vector<std::pair<std::string, std::optional<std::string>>> attrs;
    size_t end_pos = 0; // one past the closing '>'
};

ScannedTag scan_tag(const std::string& html, size_t pos) {
    ScannedTag out;
    if (pos + 1 >= html.size() || html[pos] != '<') return out;
    char c1 = html[pos + 1];
    if (c1 == '!' || c1 == '?') {
        // Comment / declaration / PI: skip to '>' (comments to '-->').
        size_t end;
        if (html.compare(pos + 1, 3, "!--") == 0) {
            end = html.find("-->", pos + 4);
            out.end_pos = end == std::string::npos ? html.size() : end + 3;
        } else {
            end = html.find('>', pos + 1);
            out.end_pos = end == std::string::npos ? html.size() : end + 1;
        }
        return out;
    }
    if (c1 == '/') {
        size_t i = pos + 2;
        while (i < html.size() && is_html_space(html[i])) ++i;
        size_t name_start = i;
        while (i < html.size() && (std::isalnum((unsigned char)html[i]) || html[i] == '-' ||
                                   html[i] == '.' || html[i] == '_' || html[i] == ':'))
            ++i;
        if (i == name_start) return out;
        out.is_end_tag = true;
        out.name = html.substr(name_start, i - name_start);
        while (i < html.size() && is_html_space(html[i])) ++i;
        if (i >= html.size() || html[i] != '>') return out; // not an end tag
        out.end_pos = i + 1;
        return out;
    }
    if (!std::isalpha((unsigned char)c1)) return out;
    // Tag name: [A-Za-z][^\s/>]*
    size_t i = pos + 1;
    while (i < html.size() && !is_html_space(html[i]) && html[i] != '/' && html[i] != '>') ++i;
    out.name = html.substr(pos + 1, i - (pos + 1));
    // Attribute loop (attrfind_tolerant).
    while (true) {
        while (i < html.size() && is_html_space(html[i])) ++i;
        if (i >= html.size()) {
            out.malformed = true;
            return out;
        }
        if (html[i] == '>') {
            out.is_tag = true;
            out.end_pos = i + 1;
            return out;
        }
        if (html[i] == '/') {
            if (i + 1 < html.size() && html[i + 1] == '>') {
                out.is_tag = true;
                out.self_closing = true;
                out.end_pos = i + 2;
                return out;
            }
            ++i; // '/' separator before an attribute (or before '>')
            continue;
        }
        // Attr name lookbehind: the char before the name must be a quote,
        // whitespace or '/'. Right after the tag name it is a name char,
        // so e.g. <mal"formed/> is not a tag at all.
        size_t name_start = i;
        char before = name_start > 0 ? html[name_start - 1] : '\0';
        if (before != '\'' && before != '"' && !is_html_space(before) && before != '/') {
            out.malformed = true;
            return out;
        }
        // First name char: anything but ws/'/'>'; rest also excludes '='.
        ++i;
        while (i < html.size() && !is_html_space(html[i]) && html[i] != '/' && html[i] != '=' &&
               html[i] != '>')
            ++i;
        std::string attr_name = html.substr(name_start, i - name_start);
        std::optional<std::string> attr_value;
        // Optional value.
        size_t save = i;
        while (i < html.size() && is_html_space(html[i])) ++i;
        if (i < html.size() && html[i] == '=') {
            ++i;
            while (i < html.size() && is_html_space(html[i])) ++i;
            if (i >= html.size()) {
                out.malformed = true;
                return out;
            }
            if (html[i] == '"' || html[i] == '\'') {
                char q = html[i];
                size_t close = html.find(q, i + 1);
                if (close == std::string::npos) {
                    out.malformed = true;
                    return out;
                }
                attr_value = html.substr(i + 1, close - (i + 1));
                i = close + 1;
            } else {
                size_t vstart = i;
                while (i < html.size() && !is_html_space(html[i]) && html[i] != '>') ++i;
                attr_value = html.substr(vstart, i - vstart);
            }
        } else {
            i = save;
        }
        out.attrs.push_back({attr_name, attr_value});
    }
}

}  // namespace

std::string unescape_html(const std::string& s) {
    std::string out;
    size_t i = 0;
    while (i < s.size()) {
        if (s[i] != '&') {
            out += s[i++];
            continue;
        }
        size_t j = i + 1;
        while (j < s.size() && s[j] != '&' && s[j] != ';') ++j;
        if (j < s.size() && s[j] == ';' && j > i + 1) {
            out += htmlentity_transform(s.substr(i + 1, j - i));
            i = j + 1;
        } else {
            out += s[i++];
        }
    }
    return out;
}

std::string escape_html(const std::string& text) {
    std::string out;
    for (char c : text) {
        switch (c) {
            case '&': out += "&amp;"; break;
            case '<': out += "&lt;"; break;
            case '>': out += "&gt;"; break;
            case '"': out += "&quot;"; break;
            case '\'': out += "&#39;"; break;
            default: out += c;
        }
    }
    return out;
}

std::string fix_xml_ampersands(const std::string& xml_str) {
    static const std::regex re(R"(&(?!amp;|lt;|gt;|apos;|quot;|#x[0-9a-fA-F]+;|#[0-9]+;))");
    return std::regex_replace(xml_str, re, "&amp;");
}

std::optional<std::string> clean_html(const std::optional<std::string>& html) {
    if (!html) return std::nullopt;
    std::string s = *html;
    // Python's \s matches U+00A0; normalise it to a space first.
    std::string tmp;
    for (size_t i = 0; i < s.size(); ++i) {
        if (i + 1 < s.size() && (unsigned char)s[i] == 0xC2 && (unsigned char)s[i + 1] == 0xA0) {
            tmp += ' ';
            ++i;
        } else {
            tmp += s[i];
        }
    }
    s = std::move(tmp);
    s = regex_replace_all(s, std::regex(R"(\s+)"), " ");
    s = regex_replace_all(s, std::regex(R"(\s?<\s?br\s?/?\s?>\s?)"), "\n");
    s = regex_replace_all(s, std::regex(R"(\s?</\s?p\s?>\s?<\s?p[^>]*>)"), "\n");
    s = regex_replace_all(s, std::regex(R"(<.*?>)"), "");
    s = unescape_html(s);
    size_t a = s.find_first_not_of(" \t\n\r\f");
    if (a == std::string::npos) return "";
    size_t b = s.find_last_not_of(" \t\n\r\f");
    return s.substr(a, b - a + 1);
}

Value extract_attributes(const std::string& html_element) {
    ScannedTag tag = scan_tag(html_element, html_element.find('<'));
    Value::Object out;
    if (!tag.is_tag) return Value(std::move(out));
    for (auto& attr : tag.attrs) {
        std::string name = lower_str(attr.first);
        Value v;
        if (attr.second) v = Value(unescape_html(*attr.second));
        auto it = std::find_if(out.begin(), out.end(), [&](const auto& kv) { return kv.first == name; });
        if (it != out.end()) it->second = v;
        else out.push_back({name, v});
    }
    return Value(std::move(out));
}

std::vector<Value> parse_list(const std::string& webpage) {
    std::vector<Value> items;
    long level = 0;
    size_t pos = 0;
    while (pos < webpage.size()) {
        size_t lt = webpage.find('<', pos);
        if (lt == std::string::npos) break;
        ScannedTag tag = scan_tag(webpage, lt);
        if (tag.malformed) break;
        if (!tag.is_tag && !tag.is_end_tag) {
            pos = tag.end_pos > lt ? tag.end_pos : lt + 1;
            continue;
        }
        if (tag.is_end_tag) {
            --level;
            pos = tag.end_pos;
            continue;
        }
        // Start tag.
        if (lower_str(tag.name) == "li" && level == 0) {
            Value::Object attrs;
            for (auto& attr : tag.attrs) {
                std::string name = lower_str(attr.first);
                Value v;
                if (attr.second) v = Value(unescape_html(*attr.second));
                auto it = std::find_if(attrs.begin(), attrs.end(),
                                       [&](const auto& kv) { return kv.first == name; });
                if (it != attrs.end()) it->second = v;
                else attrs.push_back({name, v});
            }
            items.push_back(Value(std::move(attrs)));
        }
        if (!tag.self_closing) ++level;
        pos = tag.end_pos;
    }
    return items;
}


// ---- get_element_text_and_html_by_tag ----
// Simulates HTMLBreakOnClosingTagParser: a stack of open tag names; a
// start tag pushes, an end tag pops until the name matches (error when
// absent), and the stack emptying ends the element.
std::pair<std::string, std::string> get_element_text_and_html_by_tag(const std::string& tag,
                                                                     const std::string& html) {
    auto fail = [](const std::string& msg) { throw std::runtime_error(msg); };
    std::string closing_tag = "</" + tag + ">";
    size_t whole_start = html.find("<" + tag);
    if (whole_start == std::string::npos) fail("opening " + tag + " tag not found");
    size_t gt = html.find('>', whole_start);
    if (gt == std::string::npos) fail("malformed opening " + tag + " tag");
    size_t content_start = gt + 1;

    // Feed the opening tag: it must be a start tag with this exact name.
    ScannedTag open = scan_tag(html, whole_start);
    if (!open.is_tag || lower_str(open.name) != lower_str(tag)) {
        // The '<tag' prefix may have matched a longer name (e.g. <spanx
        // for 'span'); HTMLParser raises the same way.
        fail("parser did not match opening " + tag + " tag");
    }
    std::vector<std::string> stack;
    auto feed_chunk = [&](const std::string& chunk, bool& broke) {
        broke = false;
        size_t pos = 0;
        while (pos < chunk.size()) {
            size_t lt = chunk.find('<', pos);
            if (lt == std::string::npos) return;
            ScannedTag t = scan_tag(chunk, lt);
            if (t.malformed) fail("malformed tag in " + tag + " element");
            if (!t.is_tag && !t.is_end_tag) {
                pos = t.end_pos > lt ? t.end_pos : lt + 1;
                continue;
            }
            if (t.is_end_tag) {
                std::string name = lower_str(t.name);
                bool found = false;
                while (!stack.empty()) {
                    std::string inner = stack.back();
                    stack.pop_back();
                    if (inner == name) {
                        found = true;
                        break;
                    }
                }
                if (!found)
                    fail("matching opening tag for closing " + name + " tag not found");
                if (stack.empty()) {
                    broke = true;
                    return;
                }
            } else {
                stack.push_back(lower_str(t.name));
                if (t.self_closing) {
                    // handle_startendtag: start then immediate end.
                    stack.pop_back();
                    if (stack.empty()) {
                        broke = true;
                        return;
                    }
                }
            }
            pos = t.end_pos;
        }
    };
    bool broke = false;
    // The opening tag itself: a self-closing one breaks immediately and
    // propagates (Python raises from the first feed, outside the try).
    stack.push_back(lower_str(tag));
    if (open.self_closing) fail("parser did not match opening " + tag + " tag");
    size_t offset = content_start;
    while (offset < html.size()) {
        size_t next_close = html.find(closing_tag, offset);
        if (next_close == std::string::npos) fail("closing " + tag + " tag not found");
        size_t next_end = next_close + closing_tag.size();
        feed_chunk(html.substr(offset, next_end - offset), broke);
        if (broke) {
            return {html.substr(content_start, next_close - content_start),
                    html.substr(whole_start, next_end - whole_start)};
        }
        offset = next_end;
    }
    fail("unexpected end of html");
    return {};
}

namespace {
// Split on ASCII whitespace (class attribute tokenisation).
std::vector<std::string> split_ws(const std::string& s) {
    std::vector<std::string> out;
    size_t i = 0;
    while (i < s.size()) {
        while (i < s.size() && is_html_space(s[i])) ++i;
        if (i >= s.size()) break;
        size_t j = i;
        while (j < s.size() && !is_html_space(s[j])) ++j;
        out.push_back(s.substr(i, j - i));
        i = j;
    }
    return out;
}
}  // namespace

std::vector<std::pair<std::string, std::string>> get_elements_text_and_html_by_attribute(
    const std::string& attribute, const std::string& value, const std::string& html,
    const std::string& tag, bool escape_value) {
    std::vector<std::pair<std::string, std::string>> out;
    if (value.empty()) return out;
    std::regex tag_re(tag);
    std::optional<std::regex> value_re;
    if (!escape_value) value_re = std::regex(value);
    size_t pos = 0;
    while (pos < html.size()) {
        size_t lt = html.find('<', pos);
        if (lt == std::string::npos) break;
        ScannedTag t = scan_tag(html, lt);
        if (t.malformed) break;
        if (!t.is_tag) {
            pos = t.end_pos > lt ? t.end_pos : lt + 1;
            continue;
        }
        pos = t.end_pos;
        if (!std::regex_match(t.name, tag_re)) continue;
        const std::optional<std::string>* attr_val = nullptr;
        for (auto& a : t.attrs)
            if (a.first == attribute) {
                attr_val = &a.second;
                break;
            }
        if (!attr_val || !*attr_val) continue;
        bool ok = false;
        if (escape_value) {
            ok = (**attr_val == value);
        } else {
            std::smatch m;
            // The value regex must match a suffix ending at the end of the
            // attribute value (the closing quote follows the match).
            std::string v = **attr_val;
            if (std::regex_search(v, m, *value_re) && (size_t)(m.position() + m.length()) == v.size())
                ok = true;
        }
        if (!ok) continue;
        auto [content, whole] = get_element_text_and_html_by_tag(t.name, html.substr(lt));
        // Strip one pair of surrounding quotes from the content, then
        // unescape entities.
        if (content.size() >= 2 &&
            (content.front() == '"' || content.front() == '\'') &&
            content.back() == content.front())
            content = content.substr(1, content.size() - 2);
        out.push_back({unescape_html(content), whole});
    }
    return out;
}

std::vector<std::string> get_elements_by_attribute(const std::string& attribute,
                                                   const std::string& value, const std::string& html,
                                                   const std::string& tag, bool escape_value) {
    std::vector<std::string> out;
    for (auto& p : get_elements_text_and_html_by_attribute(attribute, value, html, tag, escape_value))
        out.push_back(p.first);
    return out;
}
std::vector<std::string> get_elements_html_by_attribute(const std::string& attribute,
                                                        const std::string& value,
                                                        const std::string& html,
                                                        const std::string& tag, bool escape_value) {
    std::vector<std::string> out;
    for (auto& p : get_elements_text_and_html_by_attribute(attribute, value, html, tag, escape_value))
        out.push_back(p.second);
    return out;
}
std::optional<std::string> get_element_by_attribute(const std::string& attribute,
                                                    const std::string& value, const std::string& html,
                                                    const std::string& tag, bool escape_value) {
    auto v = get_elements_by_attribute(attribute, value, html, tag, escape_value);
    if (v.empty()) return std::nullopt;
    return v[0];
}
std::optional<std::string> get_element_html_by_attribute(const std::string& attribute,
                                                         const std::string& value,
                                                         const std::string& html,
                                                         const std::string& tag, bool escape_value) {
    auto v = get_elements_html_by_attribute(attribute, value, html, tag, escape_value);
    if (v.empty()) return std::nullopt;
    return v[0];
}

namespace {
// Class lookup without a regex: the class attribute must contain the
// name as a whitespace-separated token (what Python's lookbehind /
// lookahead pattern amounts to).
std::vector<std::pair<std::string, std::string>> elements_by_class(const std::string& class_name,
                                                                   const std::string& html) {
    std::vector<std::pair<std::string, std::string>> out;
    size_t pos = 0;
    while (pos < html.size()) {
        size_t lt = html.find('<', pos);
        if (lt == std::string::npos) break;
        ScannedTag t = scan_tag(html, lt);
        if (t.malformed) break;
        if (!t.is_tag) {
            pos = t.end_pos > lt ? t.end_pos : lt + 1;
            continue;
        }
        pos = t.end_pos;
        const std::optional<std::string>* cls = nullptr;
        for (auto& a : t.attrs)
            if (a.first == "class") {
                cls = &a.second;
                break;
            }
        if (!cls || !*cls) continue;
        bool found = false;
        for (auto& tok : split_ws(**cls))
            if (tok == class_name) {
                found = true;
                break;
            }
        if (!found) continue;
        auto [content, whole] = get_element_text_and_html_by_tag(t.name, html.substr(lt));
        if (content.size() >= 2 &&
            (content.front() == '"' || content.front() == '\'') &&
            content.back() == content.front())
            content = content.substr(1, content.size() - 2);
        out.push_back({unescape_html(content), whole});
    }
    return out;
}
}  // namespace

std::vector<std::string> get_elements_by_class(const std::string& class_name, const std::string& html) {
    std::vector<std::string> out;
    for (auto& p : elements_by_class(class_name, html)) out.push_back(p.first);
    return out;
}
std::vector<std::string> get_elements_html_by_class(const std::string& class_name,
                                                    const std::string& html) {
    std::vector<std::string> out;
    for (auto& p : elements_by_class(class_name, html)) out.push_back(p.second);
    return out;
}
std::optional<std::string> get_element_by_class(const std::string& class_name, const std::string& html) {
    auto v = get_elements_by_class(class_name, html);
    if (v.empty()) return std::nullopt;
    return v[0];
}
std::optional<std::string> get_element_html_by_class(const std::string& class_name,
                                                     const std::string& html) {
    auto v = get_elements_html_by_class(class_name, html);
    if (v.empty()) return std::nullopt;
    return v[0];
}
std::optional<std::string> get_element_by_id(const std::string& id, const std::string& html) {
    return get_element_by_attribute("id", id, html);
}
std::optional<std::string> get_element_html_by_id(const std::string& id, const std::string& html) {
    return get_element_html_by_attribute("id", id, html);
}
}  // namespace ytdlp
