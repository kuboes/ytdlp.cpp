// Port of yt_dlp/postprocessor/metadataparser.py. See the header.
#include "pp_metadataparser.hpp"

#include <cctype>
#include <regex>
#include <stdexcept>

namespace ytdlp {
namespace {

bool is_word_char(unsigned char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
           c == '_' || c >= 0x80;
}

bool fullmatch_word(const std::string& s) {
    if (s.empty()) return false;
    for (unsigned char c : s) {
        if (!is_word_char(c)) return false;
    }
    return true;
}

// Find '%(<word>)s' in the string; returns the match position or npos.
size_t find_outtmpl_field(const std::string& s, size_t from, size_t& field_begin,
                          size_t& field_end, std::string& field) {
    while (true) {
        size_t p = s.find("%(", from);
        if (p == std::string::npos) return std::string::npos;
        size_t close = s.find(")s", p + 2);
        if (close == std::string::npos) return std::string::npos;
        std::string name = s.substr(p + 2, close - (p + 2));
        bool word = !name.empty();
        for (unsigned char c : name) {
            if (!is_word_char(c)) word = false;
        }
        if (word) {
            field_begin = p;
            field_end = close + 2;
            field = name;
            return p;
        }
        from = p + 2;
    }
}

// Translate a Python `re` pattern to std::regex ECMAScript.
// Fills group names in order and the absolute (1-based) capture index
// of each named group; sets icase for (?i). Throws
// std::invalid_argument on unsupported constructs.
std::string translate_pattern(const std::string& pattern, std::vector<std::string>& names,
                              std::map<std::string, size_t>& name_index, bool& icase) {
    std::string out;
    bool dotall = false;
    bool in_class = false;
    size_t i = 0;
    size_t group_count = 0;  // capturing groups opened so far
    auto starts_with = [&](const std::string& prefix, size_t pos) {
        return pattern.compare(pos, prefix.size(), prefix) == 0;
    };
    while (i < pattern.size()) {
        char c = pattern[i];
        if (c == '\\' && i + 1 < pattern.size()) {
            out += c;
            out += pattern[i + 1];
            i += 2;
            continue;
        }
        if (c == '[') {
            in_class = true;
            out += c;
            ++i;
            if (i < pattern.size() && pattern[i] == '^') {
                out += '^';
                ++i;
            }
            if (i < pattern.size() && pattern[i] == ']') {
                out += ']';
                ++i;
            }
            continue;
        }
        if (c == ']') {
            in_class = false;
            out += c;
            ++i;
            continue;
        }
        if (!in_class && (c == '{' || c == '}')) {
            // Python treats a '{' that does not form a valid counted
            // repetition ({n}, {n,}, {n,m}) as a literal; libstdc++
            // ECMAScript throws on it, so escape it. A valid quantifier
            // is copied verbatim (including its closing '}').
            if (c == '{') {
                size_t close = pattern.find('}', i + 1);
                bool valid = false;
                if (close != std::string::npos) {
                    std::string body = pattern.substr(i + 1, close - (i + 1));
                    size_t comma = body.find(',');
                    std::string a = comma == std::string::npos ? body : body.substr(0, comma);
                    std::string b = comma == std::string::npos ? "" : body.substr(comma + 1);
                    auto all_digits = [](const std::string& s) {
                        return !s.empty() &&
                               std::all_of(s.begin(), s.end(), [](unsigned char ch) {
                                   return ch >= '0' && ch <= '9';
                               });
                    };
                    valid = all_digits(a) &&
                            (comma == std::string::npos || b.empty() || all_digits(b));
                }
                if (valid) {
                    out += pattern.substr(i, close - i + 1);
                    i = close + 1;
                } else {
                    out += "\\{";
                    ++i;
                }
            } else {
                out += "\\}";
                ++i;
            }
            continue;
        }
        if (!in_class && c == '.' && dotall) {
            out += "[\\s\\S]";
            ++i;
            continue;
        }
        if (!in_class && c == '(' && i + 1 < pattern.size() && pattern[i + 1] == '?') {
            // (?P<name>...), (?<name>...), (?flags), (?flags:...), (?:...)
            if (starts_with("(?P<", i)) {
                size_t close = pattern.find('>', i + 4);
                if (close == std::string::npos) throw std::invalid_argument("bad (?P< group");
                std::string name = pattern.substr(i + 4, close - (i + 4));
                names.push_back(name);
                name_index[name] = ++group_count;
                out += '(';
                i = close + 1;
                continue;
            }
            if (starts_with("(?<", i) && i + 3 < pattern.size() && pattern[i + 3] != '=' &&
                pattern[i + 3] != '!') {
                size_t close = pattern.find('>', i + 3);
                if (close == std::string::npos) throw std::invalid_argument("bad (?< group");
                std::string name = pattern.substr(i + 3, close - (i + 3));
                names.push_back(name);
                name_index[name] = ++group_count;
                out += '(';
                i = close + 1;
                continue;
            }
            if (starts_with("(?<=", i) || starts_with("(?<!", i) || starts_with("(?=", i) ||
                starts_with("(?!", i)) {
                throw std::invalid_argument("lookaround is not supported by std::regex");
            }
            if (starts_with("(?:", i)) {
                out += "(?:";
                i += 3;
                continue;
            }
            // (?flags) or (?flags:...)
            size_t close = pattern.find_first_of(":)", i + 2);
            if (close == std::string::npos) throw std::invalid_argument("bad (? group");
            std::string flags = pattern.substr(i + 2, close - (i + 2));
            for (char f : flags) {
                if (f == 's') dotall = true;
                else if (f == 'i') icase = true;
                else if (f == 'm' || f == 'x' || f == 'a' || f == 'u' || f == 'L') {
                    throw std::invalid_argument(std::string("unsupported regex flag (?") + f +
                                                ")");
                } else if (f == '-') {
                    // (?i-s) style flag removal: not supported.
                    throw std::invalid_argument("flag removal (?...) is not supported");
                } else {
                    throw std::invalid_argument(std::string("unknown regex flag (?") + f + ")");
                }
            }
            if (pattern[close] == ':') {
                out += "(?:";
            }
            i = close + 1;
            continue;
        }
        if (!in_class && c == '(') ++group_count;  // plain capturing group
        out += c;
        ++i;
    }
    return out;
}

}  // namespace

std::string py_re_escape(const std::string& s) {
    std::string out;
    for (unsigned char c : s) {
        bool special = c < 0x80 && !((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                                     (c >= '0' && c <= '9') || c == '_');
        if (special) out += '\\';
        out += static_cast<char>(c);
    }
    return out;
}

PyRegex::PyRegex(const std::string& pattern) : pattern_(pattern) {
    translated_ = translate_pattern(pattern, names_, name_index_, icase_);
}

std::optional<size_t> PyRegex::group_index(const std::string& name) const {
    auto it = name_index_.find(name);
    if (it == name_index_.end()) return std::nullopt;
    return it->second;
}

bool PyRegex::search_match(const std::string& text, std::smatch& m) const {
    std::regex re(translated_,
                  std::regex::ECMAScript | (icase_ ? std::regex::icase : std::regex::flag_type(0)));
    return std::regex_search(text, m, re);
}

bool PyRegex::match(const std::string& text, std::smatch& m) const {
    std::regex re(translated_,
                  std::regex::ECMAScript | (icase_ ? std::regex::icase : std::regex::flag_type(0)));
    return std::regex_match(text, m, re);
}

bool PyRegex::search(const std::string& text, std::map<std::string, std::string>& groups) const {
    std::regex re(translated_,
                  std::regex::ECMAScript | (icase_ ? std::regex::icase : std::regex::flag_type(0)));
    std::smatch m;
    if (!std::regex_search(text, m, re)) return false;
    groups.clear();
    for (const auto& kv : name_index_) {
        size_t idx = kv.second;
        if (idx < m.size() && m[idx].matched) {
            groups[kv.first] = m[idx].str();
        }
    }
    return true;
}

std::pair<std::string, int> PyRegex::subn(const std::string& replacement,
                                          const std::string& text) const {
    std::regex re(translated_,
                  std::regex::ECMAScript | (icase_ ? std::regex::icase : std::regex::flag_type(0)));
    // Manual expansion: std::regex_replace's format language does not
    // cover Python's \g<name> / \N backrefs, so expand them ourselves.
    auto expand = [&](const std::smatch& m) {
        std::string out;
        for (size_t i = 0; i < replacement.size();) {
            char c = replacement[i];
            if (c == '\\' && i + 1 < replacement.size()) {
                char n = replacement[i + 1];
                if (n == 'g' && i + 2 < replacement.size() && replacement[i + 2] == '<') {
                    size_t close = replacement.find('>', i + 3);
                    if (close == std::string::npos) {
                        throw std::invalid_argument("bad \\g<...> in replacement");
                    }
                    std::string name = replacement.substr(i + 3, close - (i + 3));
                    auto it = name_index_.find(name);
                    if (it != name_index_.end() && it->second < m.size() &&
                        m[it->second].matched) {
                        out += m[it->second].str();
                    }
                    i = close + 1;
                    continue;
                }
                if (n >= '0' && n <= '9') {
                    size_t idx = static_cast<size_t>(n - '0');
                    if (idx < m.size() && m[idx].matched) out += m[idx].str();
                    i += 2;
                    continue;
                }
                if (n == 'n') {
                    out += '\n';
                    i += 2;
                    continue;
                }
                if (n == 't') {
                    out += '\t';
                    i += 2;
                    continue;
                }
                if (n == '\\') {
                    out += '\\';
                    i += 2;
                    continue;
                }
                throw std::invalid_argument(std::string("bad escape \\") + n +
                                            " in replacement");
            }
            out += c;
            ++i;
        }
        return out;
    };
    std::string out;
    int n = 0;
    size_t last = 0;
    for (std::sregex_iterator it(text.begin(), text.end(), re), end; it != end; ++it) {
        const std::smatch& m = *it;
        out += text.substr(last, static_cast<size_t>(m.position()) - last);
        out += expand(m);
        last = static_cast<size_t>(m.position()) + m.length();
        ++n;
        if (m.length() == 0) {  // empty match: advance one char (like re)
            if (last < text.size()) {
                out += text[last];
                ++last;
            }
        }
    }
    out += text.substr(last);
    return {out, n};
}

std::string MetadataParserPP::format_to_regex(const std::string& fmt) {
    if (fullmatch_word(fmt)) {
        return "(?s)(?P<" + fmt + ">.+)";
    }
    size_t fb = 0, fe = 0;
    std::string field;
    if (find_outtmpl_field(fmt, 0, fb, fe, field) == std::string::npos) {
        return fmt;
    }
    std::string regex;
    size_t lastpos = 0;
    size_t from = 0;
    while (find_outtmpl_field(fmt, from, fb, fe, field) != std::string::npos) {
        regex += py_re_escape(fmt.substr(lastpos, fb - lastpos));
        regex += "(?P<" + field + ">.+)";
        lastpos = fe;
        from = fe;
    }
    if (lastpos < fmt.size()) regex += py_re_escape(fmt.substr(lastpos));
    return regex;
}

std::string MetadataParserPP::field_to_template(const std::string& tmpl) {
    bool plain = !tmpl.empty();
    for (unsigned char c : tmpl) {
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_')) plain = false;
    }
    if (plain) return "%(" + tmpl + ")s";
    // YoutubeDL.validate_outtmpl is core; the injected validator stands in.
    // The validator lives on the instance, so the static path accepts.
    return tmpl;
}

MetadataParserPP::Action MetadataParserPP::interpretter(const std::string& inp,
                                                        const std::string& out) {
    std::string tmpl = field_to_template(inp);
    if (validator_) {
        std::optional<std::string> err = validator_(tmpl);
        if (err) throw std::invalid_argument(*err);
    }
    PyRegex out_re(format_to_regex(out));
    std::string repr = "interpret(" + inp + ", " + out + ")";
    return Action{[this, tmpl, out_re, inp, out](Value& info) {
                      std::string data;
                      if (ydl_ && ydl_->evaluate_outtmpl) {
                          data = ydl_->evaluate_outtmpl(tmpl, info);
                      } else {
                          data = evaluate_outtmpl_fallback(tmpl, info);
                      }
                      write_debug("Searching for '" + out_re.pattern() + "' in '" + tmpl + "'");
                      std::map<std::string, std::string> groups;
                      if (!out_re.search(data, groups)) {
                          to_screen("Could not interpret '" + inp + "' as '" + out + "'");
                          return;
                      }
                      for (const auto& [attr, value] : groups) {
                          info.set(attr, Value(value));
                          to_screen("Parsed " + attr + " from '" + tmpl + "': '" + value + "'");
                      }
                  },
                  repr};
}

MetadataParserPP::Action MetadataParserPP::replacer(const std::string& field,
                                                    const std::string& search,
                                                    const std::string& replace) {
    PyRegex search_re(search);
    std::string repr = "replace(" + field + ", " + search + ", " + replace + ")";
    return Action{[this, field, search_re, search, replace](Value& info) {
                      const Value* val = info.find(field);
                      if (!val || val->is_null()) {
                          to_screen("Video does not have a " + field);
                          return;
                      }
                      if (!val->is_string()) {
                          report_warning("Cannot replace in field " + field + " since it is a " +
                                         (val->is_number()   ? "float"
                                          : val->is_bool()   ? "bool"
                                          : val->is_array()  ? "list"
                                          : val->is_object() ? "dict"
                                                             : "value"));
                          return;
                      }
                      write_debug("Replacing all '" + search + "' in " + field + " with '" +
                                  replace + "'");
                      auto [replaced, n] = search_re.subn(replace, val->as_string());
                      info.set(field, Value(replaced));
                      if (n) {
                          to_screen("Changed " + field + " to: '" + replaced + "'");
                      } else {
                          to_screen("Did not find '" + search + "' in " + field);
                      }
                  },
                  repr};
}

void MetadataParserPP::validate_action(ActionKind kind, const std::vector<std::string>& args) {
    MetadataParserPP tmp(nullptr, {});
    if (kind == ActionKind::Interpret) {
        if (args.size() != 2) throw std::invalid_argument("INTERPRET needs (from, to)");
        (void)tmp.interpretter(args[0], args[1]);
    } else {
        if (args.size() != 3) throw std::invalid_argument("REPLACE needs (field, search, replace)");
        (void)tmp.replacer(args[0], args[1], args[2]);
    }
}

MetadataParserPP::MetadataParserPP(
    PpYdl* ydl, std::vector<std::pair<ActionKind, std::vector<std::string>>> actions)
    : PostProcessor(ydl, "MetadataParser") {
    for (const auto& [kind, args] : actions) {
        if (kind == ActionKind::Interpret) {
            if (args.size() != 2) throw std::invalid_argument("INTERPRET needs (from, to)");
            actions_.push_back(interpretter(args[0], args[1]));
        } else {
            if (args.size() != 3) throw std::invalid_argument("REPLACE needs (field, search, replace)");
            actions_.push_back(replacer(args[0], args[1], args[2]));
        }
    }
}

std::pair<std::vector<std::string>, Value> MetadataParserPP::run_impl(Value info) {
    for (auto& a : actions_) a.fn(info);
    return {{}, std::move(info)};
}

std::string MetadataParserPP::evaluate_outtmpl_fallback(const std::string& tmpl,
                                                        const Value& info) {
    // Minimal %(field)s substitution (Python's default NA is 'NA').
    std::string out;
    size_t last = 0, fb = 0, fe = 0;
    std::string field;
    while (find_outtmpl_field(tmpl, last, fb, fe, field) != std::string::npos) {
        out += tmpl.substr(last, fb - last);
        const Value* v = info.find(field);
        if (v && v->is_string()) out += v->as_string();
        else if (v && v->is_number()) out += v->dump();
        else out += "NA";
        last = fe;
    }
    out += tmpl.substr(last);
    return out;
}

std::pair<std::string, std::string> MetadataFromFieldPP::to_action(const std::string& f) {
    // r'(?s)(?P<in>.*?)(?<!\\):(?P<out>.+)$': first ':' not preceded by '\'.
    for (size_t i = 0; i < f.size(); ++i) {
        if (f[i] == ':' && (i == 0 || f[i - 1] != '\\')) {
            std::string in = f.substr(0, i);
            std::string out = f.substr(i + 1);
            if (out.empty()) break;  // (.+) must match at least one char
            std::string unescaped;
            for (size_t j = 0; j < in.size(); ++j) {
                if (in[j] == '\\' && j + 1 < in.size() && in[j + 1] == ':') {
                    unescaped += ':';
                    ++j;
                } else {
                    unescaped += in[j];
                }
            }
            return {unescaped, out};
        }
    }
    throw std::invalid_argument("it should be FROM:TO, not '" + f + "'");
}

MetadataFromFieldPP::MetadataFromFieldPP(PpYdl* ydl, std::vector<std::string> formats)
    : MetadataParserPP(ydl, {}) {
    pp_name_ = "MetadataFromField";
    for (const auto& f : formats) {
        auto [in, out] = to_action(f);
        actions_.push_back(interpretter(in, out));
    }
}

MetadataFromTitlePP::MetadataFromTitlePP(PpYdl* ydl, const std::string& titleformat)
    : MetadataParserPP(ydl, {}) {
    pp_name_ = "MetadataFromTitle";
    actions_.push_back(interpretter("title", titleformat));
    deprecation_warning("yt_dlp.postprocessor.MetadataFromTitlePP is deprecated "
                        "and may be removed in a future version. Use "
                        "yt_dlp.postprocessor.MetadataFromFieldPP instead");
}

}  // namespace ytdlp
