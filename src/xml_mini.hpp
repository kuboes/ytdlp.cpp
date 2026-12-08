// Minimal XML DOM for manifest parsing (MPD / SMIL / F4M / ISM).
//
// yt-dlp uses xml.etree.ElementTree; there is no XML library in this
// project (and no new external dependency is wanted), so this is a small
// hand-written parser covering what manifests actually use: elements with
// attributes, text, CDATA, comments, processing instructions, DOCTYPE
// (skipped), and namespace prefixes resolved to ElementTree-style
// "{uri}local" expanded tags. Attribute names are expanded the same way
// (unprefixed attributes stay plain, per the XML spec).
//
// Deliberate limits (documented, like the rest of the port):
//  - No DTD validation / entity definitions; only the five predefined
//    entities plus numeric character references are unescaped.
//  - Malformed input returns nullopt instead of raising (callers decide
//    fatal vs non-fatal, like _download_xml_handle with fatal=False).
//  - findall_path implements the ElementTree path subset manifests need:
//    "./a/b", ".//a", "a", "{ns}a", "a/b". A bare segment matches only
//    tags with no namespace, like ElementTree.
#pragma once

#include <map>
#include <optional>
#include <string>
#include <vector>

namespace ytdlp {

struct XmlNode {
    // Expanded tag: "{uri}local" when namespaced, else the plain name.
    std::string tag;
    std::string ns;     // namespace URI ("" when none)
    std::string local;  // local name without prefix
    // Attribute map: keys are expanded the same way as tags.
    std::map<std::string, std::string> attrib;
    std::vector<XmlNode> children;
    // Direct text content (concatenated, entity-unescaped). Whitespace
    // is kept verbatim; callers strip when Python does (.strip()).
    std::string text;
    // Text before the first child element (Python ElementTree's
    // `.text`). Equals `text` for leaf elements; differs when an element
    // has both children and interleaved text (e.g. HBO's <sources>).
    std::string text_before;

    // Attribute lookup; nullopt when absent.
    std::optional<std::string> attr(const std::string& name) const;
    // First direct child whose expanded tag equals `tag`, or nullptr.
    const XmlNode* find_child(const std::string& tag) const;
    // First direct child matching any of the tags, or nullptr
    // (Python: xpath_element with a list of paths).
    const XmlNode* find_child_any(const std::vector<std::string>& tags) const;
    // Direct children whose expanded tag equals `tag`.
    std::vector<const XmlNode*> find_children(const std::string& tag) const;
    // ElementTree-style findall over a path (see header comment).
    // Returns pointers into this node (stable while the tree lives).
    std::vector<const XmlNode*> findall_path(const std::string& path) const;
    // First match of findall_path, or nullptr.
    const XmlNode* find_path(const std::string& path) const;
    // Text of the first element found by any of the paths (Python:
    // xpath_text); nullopt when no element, or its text is empty.
    // Note: Python's xpath_text returns element.text verbatim (None when
    // the element has no text); here an empty string counts as no text.
    std::optional<std::string> xpath_text(const std::vector<std::string>& paths) const;
};

// Parse an XML document. Returns nullopt on malformed input.
std::optional<XmlNode> parse_xml(const std::string& text);

// Unescape the five predefined XML entities + numeric references.
std::string xml_unescape(const std::string& s);

// Split an expanded "{uri}local" tag into (uri, local).
std::pair<std::string, std::string> split_expanded_tag(const std::string& tag);

}  // namespace ytdlp
