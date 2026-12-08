#include "xml_mini.hpp"

#include <cctype>

namespace ytdlp {
namespace {

std::string trim_ws(const std::string& s) {
    size_t b = s.find_first_not_of(" \t\r\n");
    if (b == std::string::npos) return "";
    size_t e = s.find_last_not_of(" \t\r\n");
    return s.substr(b, e - b + 1);
}

// Append a Unicode code point as UTF-8.
void append_utf8(std::string& out, unsigned long cp) {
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

struct Parser {
    const std::string& s;
    size_t pos = 0;
    // Namespace scope stack: each level maps prefix -> URI ("" = default).
    std::vector<std::map<std::string, std::string>> ns_stack{{}};

    explicit Parser(const std::string& text) : s(text) {}

    bool eof() const { return pos >= s.size(); }
    bool starts_with(const std::string& p) const {
        return s.compare(pos, p.size(), p) == 0;
    }
    void skip_ws() {
        while (pos < s.size() && std::isspace(static_cast<unsigned char>(s[pos]))) ++pos;
    }
    // Skip one misc item (PI / comment / DOCTYPE). Returns false when the
    // next thing is not a misc item.
    bool skip_misc() {
        if (starts_with("<?")) {
            size_t e = s.find("?>", pos + 2);
            if (e == std::string::npos) return false;
            pos = e + 2;
            return true;
        }
        if (starts_with("<!--")) {
            size_t e = s.find("-->", pos + 4);
            if (e == std::string::npos) return false;
            pos = e + 3;
            return true;
        }
        if (starts_with("<!DOCTYPE") || starts_with("<!doctype")) {
            // Skip to '>', honouring a [...] internal subset.
            size_t i = pos;
            int bracket = 0;
            while (i < s.size()) {
                if (s[i] == '[') ++bracket;
                if (s[i] == ']') --bracket;
                if (s[i] == '>' && bracket <= 0) break;
                ++i;
            }
            if (i >= s.size()) return false;
            pos = i + 1;
            return true;
        }
        return false;
    }

    std::string expand_name(const std::string& raw, bool is_attr) {
        size_t colon = raw.find(':');
        std::string prefix, local;
        if (colon == std::string::npos) {
            prefix = "";
            local = raw;
        } else {
            prefix = raw.substr(0, colon);
            local = raw.substr(colon + 1);
        }
        std::string uri;
        if (!prefix.empty()) {
            if (prefix == "xml") uri = "http://www.w3.org/XML/1998/namespace";
            else {
                for (auto it = ns_stack.rbegin(); it != ns_stack.rend(); ++it) {
                    auto f = it->find(prefix);
                    if (f != it->end()) { uri = f->second; break; }
                }
            }
        } else if (!is_attr) {
            // Default namespace applies to elements, not attributes.
            for (auto it = ns_stack.rbegin(); it != ns_stack.rend(); ++it) {
                auto f = it->find("");
                if (f != it->end()) { uri = f->second; break; }
            }
        }
        if (uri.empty()) return local;
        return "{" + uri + "}" + local;
    }

    // Parse one element starting at '<'. Returns false on malformed input.
    bool parse_element(XmlNode& out) {
        if (eof() || s[pos] != '<') return false;
        ++pos;  // '<'
        size_t name_beg = pos;
        while (pos < s.size() && !std::isspace(static_cast<unsigned char>(s[pos]))
               && s[pos] != '>' && s[pos] != '/')
            ++pos;
        if (pos == name_beg) return false;
        std::string raw_tag = s.substr(name_beg, pos - name_beg);

        // Attributes (raw, expanded after xmlns collection).
        std::vector<std::pair<std::string, std::string>> raw_attrs;
        bool self_closing = false;
        while (true) {
            skip_ws();
            if (eof()) return false;
            if (s[pos] == '>') { ++pos; break; }
            if (s[pos] == '/') {
                if (pos + 1 < s.size() && s[pos + 1] == '>') {
                    pos += 2;
                    self_closing = true;
                    break;
                }
                return false;
            }
            size_t a_beg = pos;
            while (pos < s.size() && !std::isspace(static_cast<unsigned char>(s[pos]))
                   && s[pos] != '=' && s[pos] != '>' && s[pos] != '/')
                ++pos;
            if (pos == a_beg) return false;
            std::string a_name = s.substr(a_beg, pos - a_beg);
            skip_ws();
            std::string a_val;
            if (pos < s.size() && s[pos] == '=') {
                ++pos;
                skip_ws();
                if (eof() || (s[pos] != '"' && s[pos] != '\'')) return false;
                char q = s[pos++];
                size_t v_beg = pos;
                size_t v_end = s.find(q, pos);
                if (v_end == std::string::npos) return false;
                a_val = xml_unescape(s.substr(v_beg, v_end - v_beg));
                pos = v_end + 1;
            }
            raw_attrs.emplace_back(a_name, a_val);
        }

        // New namespace scope from xmlns declarations on this element.
        ns_stack.push_back(ns_stack.back());
        for (const auto& [k, v] : raw_attrs) {
            if (k == "xmlns") ns_stack.back()[""] = v;
            else if (k.rfind("xmlns:", 0) == 0) ns_stack.back()[k.substr(6)] = v;
        }
        auto [uri, local] = split_expanded_tag(expand_name(raw_tag, false));
        out.tag = expand_name(raw_tag, false);
        out.ns = uri;
        out.local = local;
        for (const auto& [k, v] : raw_attrs) {
            if (k == "xmlns" || k.rfind("xmlns:", 0) == 0) continue;
            out.attrib[expand_name(k, true)] = v;
        }

        if (self_closing) {
            ns_stack.pop_back();
            return true;
        }
        // Content: text / child elements / CDATA / comments / PIs.
        while (true) {
            if (eof()) { ns_stack.pop_back(); return false; }
            if (starts_with("</")) {
                size_t e = s.find('>', pos);
                if (e == std::string::npos) { ns_stack.pop_back(); return false; }
                std::string close_raw = trim_ws(s.substr(pos + 2, e - (pos + 2)));
                pos = e + 1;
                ns_stack.pop_back();
                // ElementTree rejects mismatched close tags; be lenient
                // and accept any close tag here (manifests are machine
                // generated and well-formed in practice).
                (void)close_raw;
                return true;
            }
            if (starts_with("<!--")) {
                size_t e = s.find("-->", pos + 4);
                if (e == std::string::npos) { ns_stack.pop_back(); return false; }
                pos = e + 3;
                continue;
            }
            if (starts_with("<![CDATA[")) {
                size_t e = s.find("]]>", pos + 9);
                if (e == std::string::npos) { ns_stack.pop_back(); return false; }
                std::string cdata = s.substr(pos + 9, e - (pos + 9));
                out.text += cdata;
                if (out.children.empty()) out.text_before += cdata;
                pos = e + 3;
                continue;
            }
            if (starts_with("<?")) {
                size_t e = s.find("?>", pos + 2);
                if (e == std::string::npos) { ns_stack.pop_back(); return false; }
                pos = e + 2;
                continue;
            }
            if (s[pos] == '<') {
                XmlNode child;
                if (!parse_element(child)) { ns_stack.pop_back(); return false; }
                out.children.push_back(std::move(child));
                continue;
            }
            size_t lt = s.find('<', pos);
            if (lt == std::string::npos) lt = s.size();
            std::string chunk = xml_unescape(s.substr(pos, lt - pos));
            out.text += chunk;
            if (out.children.empty()) out.text_before += chunk;
            pos = lt;
        }
    }
};

// Split a path into segments, keeping empty segments (for "//").
// Slashes inside "{...}" namespace braces are not separators.
std::vector<std::string> split_path(const std::string& path) {
    std::vector<std::string> segs;
    std::string cur;
    int depth = 0;
    for (char c : path) {
        if (c == '{') ++depth;
        if (c == '}') --depth;
        if (c == '/' && depth == 0) {
            segs.push_back(cur);
            cur.clear();
        } else {
            cur += c;
        }
    }
    segs.push_back(cur);
    return segs;
}

void collect_descendants(const XmlNode& node, const std::string& tag,
                         std::vector<const XmlNode*>& out) {
    for (const auto& c : node.children) {
        if (c.tag == tag) out.push_back(&c);
        collect_descendants(c, tag, out);
    }
}

void findall_rec(const XmlNode& node, const std::vector<std::string>& segs,
                 size_t i, bool descendant, std::vector<const XmlNode*>& out) {
    if (i >= segs.size()) {
        out.push_back(&node);
        return;
    }
    const std::string& seg = segs[i];
    if (seg.empty()) {
        // "//": the next segment matches descendants at any depth
        // (ElementTree does not include the node itself).
        if (i + 1 >= segs.size()) return;
        const std::string& next = segs[i + 1];
        std::vector<const XmlNode*> hits;
        collect_descendants(node, next, hits);
        for (const XmlNode* h : hits) findall_rec(*h, segs, i + 2, false, out);
        return;
    }
    if (descendant) {
        std::vector<const XmlNode*> hits;
        collect_descendants(node, seg, hits);
        for (const XmlNode* h : hits) findall_rec(*h, segs, i + 1, false, out);
        return;
    }
    for (const auto& c : node.children) {
        if (c.tag == seg) findall_rec(c, segs, i + 1, false, out);
    }
}

}  // namespace

std::pair<std::string, std::string> split_expanded_tag(const std::string& tag) {
    if (tag.size() >= 2 && tag[0] == '{') {
        size_t close = tag.find('}');
        if (close != std::string::npos)
            return {tag.substr(1, close - 1), tag.substr(close + 1)};
    }
    return {"", tag};
}

std::string xml_unescape(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] != '&') { out += s[i]; continue; }
        size_t semi = s.find(';', i);
        if (semi == std::string::npos || semi - i > 10) { out += '&'; continue; }
        std::string ent = s.substr(i + 1, semi - i - 1);
        if (ent == "amp") out += '&';
        else if (ent == "lt") out += '<';
        else if (ent == "gt") out += '>';
        else if (ent == "apos") out += '\'';
        else if (ent == "quot") out += '"';
        else if (!ent.empty() && ent[0] == '#') {
            unsigned long cp = 0;
            bool ok = false;
            try {
                if (ent.size() > 2 && (ent[1] == 'x' || ent[1] == 'X')) {
                    cp = std::stoul(ent.substr(2), nullptr, 16);
                    ok = true;
                } else {
                    cp = std::stoul(ent.substr(1), nullptr, 10);
                    ok = true;
                }
            } catch (...) {
                ok = false;
            }
            if (ok && cp > 0 && cp <= 0x10FFFF) append_utf8(out, cp);
            else { out += '&'; out += ent; out += ';'; }
        } else {
            out += '&';
            out += ent;
            out += ';';
        }
        i = semi;
    }
    return out;
}

std::optional<std::string> XmlNode::attr(const std::string& name) const {
    auto it = attrib.find(name);
    if (it == attrib.end()) return std::nullopt;
    return it->second;
}

const XmlNode* XmlNode::find_child(const std::string& tag) const {
    for (const auto& c : children)
        if (c.tag == tag) return &c;
    return nullptr;
}

const XmlNode* XmlNode::find_child_any(const std::vector<std::string>& tags) const {
    for (const auto& t : tags) {
        const XmlNode* c = find_child(t);
        if (c) return c;
    }
    return nullptr;
}

std::vector<const XmlNode*> XmlNode::find_children(const std::string& tag) const {
    std::vector<const XmlNode*> out;
    for (const auto& c : children)
        if (c.tag == tag) out.push_back(&c);
    return out;
}

std::vector<const XmlNode*> XmlNode::findall_path(const std::string& path) const {
    std::vector<std::string> segs = split_path(path);
    // Leading "." means "this node"; a leading "" (path starting with
    // "/") is not used by the callers.
    size_t start = 0;
    if (!segs.empty() && segs[0] == ".") start = 1;
    std::vector<const XmlNode*> out;
    findall_rec(*this, segs, start, false, out);
    return out;
}

const XmlNode* XmlNode::find_path(const std::string& path) const {
    auto v = findall_path(path);
    return v.empty() ? nullptr : v[0];
}

std::optional<std::string> XmlNode::xpath_text(const std::vector<std::string>& paths) const {
    for (const auto& p : paths) {
        const XmlNode* el = find_path(p);
        if (el && !el->text.empty()) return el->text;
    }
    return std::nullopt;
}

std::optional<XmlNode> parse_xml(const std::string& text) {
    Parser p(text);
    while (true) {
        p.skip_ws();
        if (p.eof()) return std::nullopt;
        if (p.starts_with("<?") || p.starts_with("<!--")
            || p.starts_with("<!DOCTYPE") || p.starts_with("<!doctype")) {
            if (!p.skip_misc()) return std::nullopt;
            continue;
        }
        break;
    }
    XmlNode root;
    if (!p.parse_element(root)) return std::nullopt;
    return root;
}

}  // namespace ytdlp
