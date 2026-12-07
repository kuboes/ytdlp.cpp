// HTML helpers from yt_dlp/utils/_utils.py: clean_html, unescapeHTML,
// escapeHTML, extract_attributes, parse_list, get_element_* and
// get_elements_* (by id/class/attribute/tag).
// The parsers here are small hand-written equivalents of CPython's
// html.parser.HTMLParser behaviour for the cases yt-dlp relies on; see
// README for the known approximations.
#pragma once
#include <optional>
#include <string>
#include <utility>
#include <vector>
#include "infodict.hpp"

namespace ytdlp {

std::string unescape_html(const std::string& s);
std::string escape_html(const std::string& text);
std::string fix_xml_ampersands(const std::string& xml_str);
std::optional<std::string> clean_html(const std::optional<std::string>& html);

// Attribute dict of a single element string; attribute names are
// lowercased, valueless attributes map to null, later duplicates win.
Value extract_attributes(const std::string& html_element);
// Attribute dicts of top-level <li> elements (see _utils.parse_list).
std::vector<Value> parse_list(const std::string& webpage);

// Returns (content, whole html). Throws std::runtime_error when the
// opening/closing tag cannot be found or the tag is malformed.
std::pair<std::string, std::string> get_element_text_and_html_by_tag(const std::string& tag,
                                                                     const std::string& html);

std::vector<std::pair<std::string, std::string>> get_elements_text_and_html_by_attribute(
    const std::string& attribute, const std::string& value, const std::string& html,
    const std::string& tag = R"([\w:.-]+)", bool escape_value = true);
std::vector<std::string> get_elements_by_attribute(const std::string& attribute,
                                                   const std::string& value, const std::string& html,
                                                   const std::string& tag = R"([\w:.-]+)",
                                                   bool escape_value = true);
std::vector<std::string> get_elements_html_by_attribute(const std::string& attribute,
                                                        const std::string& value,
                                                        const std::string& html,
                                                        const std::string& tag = R"([\w:.-]+)",
                                                        bool escape_value = true);
std::optional<std::string> get_element_by_attribute(const std::string& attribute,
                                                    const std::string& value, const std::string& html,
                                                    const std::string& tag = R"([\w:.-]+)",
                                                    bool escape_value = true);
std::optional<std::string> get_element_html_by_attribute(const std::string& attribute,
                                                         const std::string& value,
                                                         const std::string& html,
                                                         const std::string& tag = R"([\w:.-]+)",
                                                         bool escape_value = true);

std::vector<std::string> get_elements_by_class(const std::string& class_name, const std::string& html);
std::vector<std::string> get_elements_html_by_class(const std::string& class_name,
                                                    const std::string& html);
std::optional<std::string> get_element_by_class(const std::string& class_name, const std::string& html);
std::optional<std::string> get_element_html_by_class(const std::string& class_name,
                                                     const std::string& html);
std::optional<std::string> get_element_by_id(const std::string& id, const std::string& html);
std::optional<std::string> get_element_html_by_id(const std::string& id, const std::string& html);

}  // namespace ytdlp
