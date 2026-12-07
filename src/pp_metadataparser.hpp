// Port of yt_dlp/postprocessor/metadataparser.py (128 lines).
// Python's `re` is translated to std::regex (ECMAScript) by the small
// PyRegex helper below. Differences from Python (deliberate):
//  - (?P<name>...) named groups become plain captures (names are
//    tracked separately); (?s) is honoured by rewriting '.' to
//    [\s\S]; (?i) maps to std::regex::icase. Lookbehind (?<!...),
//    (?m) and other constructs std::regex cannot express throw
//    std::invalid_argument at compile time.
//  - field_to_template() validates through an injected validator
//    (YoutubeDL.validate_outtmpl is core); the default validator
//    accepts everything.
//  - evaluate_outtmpl() is core too; when PpYdl has no callback, a
//    minimal %(field)s substitution is used as a fallback.
//  - MetadataFromFieldPP.to_action() is implemented by scanning for
//    the first unescaped ':' instead of the lookbehind regex, which
//    std::regex cannot express.
#pragma once

#include <functional>
#include <map>
#include <optional>
#include <regex>
#include <string>
#include <utility>
#include <vector>

#include "infodict.hpp"
#include "postprocessor.hpp"

namespace ytdlp {

// ---- Python `re` -> std::regex (ECMAScript) ----

// Compiled Python-style regex: std::regex + ordered group names.
class PyRegex {
public:
    // Throws std::invalid_argument on unsupported constructs.
    explicit PyRegex(const std::string& pattern);
    const std::vector<std::string>& group_names() const { return names_; }
    // Absolute (1-based) capture index of a named group, if it exists.
    std::optional<size_t> group_index(const std::string& name) const;
    const std::string& pattern() const { return pattern_; }

    // re.search: leftmost match; returns the named groups that
    // participated (None groups dropped, like filter_dict(groupdict())).
    // Empty map + false when there is no match.
    bool search(const std::string& text, std::map<std::string, std::string>& groups) const;
    // re.search with full positional groups: fills the smatch (group 0 is
    // the whole match, groups 1..n are the captures in order). False when
    // there is no match. Used by extractor_common._search_regex, which
    // needs positional / first-non-null group semantics.
    bool search_match(const std::string& text, std::smatch& m) const;
    // re.fullmatch with full positional groups (whole text must match).
    bool match(const std::string& text, std::smatch& m) const;
    // re.subn: returns (new_string, number_of_substitutions).
    std::pair<std::string, int> subn(const std::string& replacement,
                                     const std::string& text) const;

private:
    std::string pattern_;
    std::vector<std::string> names_;
    // Named group -> absolute capture index (1-based).
    std::map<std::string, size_t> name_index_;
    // Rebuilt lazily: std::regex is not copyable-friendly in headers.
    std::string translated_;
    bool icase_ = false;
};

// re.escape (Python 3.7+: only ASCII punctuation is escaped).
std::string py_re_escape(const std::string& s);

class MetadataParserPP : public PostProcessor {
public:
    struct Action {
        std::function<void(Value&)> fn;
        std::string repr;
    };
    enum class ActionKind { Interpret, Replace };

    // actions: list of (kind, args...). INTERPRET takes (from, to),
    // REPLACE takes (field, search, replace).
    MetadataParserPP(PpYdl* ydl, std::vector<std::pair<ActionKind, std::vector<std::string>>> actions);
    // validate_action(kind, args...): throws like the constructor.
    static void validate_action(ActionKind kind, const std::vector<std::string>& args);

    static std::string field_to_template(const std::string& tmpl);
    static std::string format_to_regex(const std::string& fmt);

    // Action factories (MetadataParserPP.Actions in Python).
    Action interpretter(const std::string& inp, const std::string& out);
    Action replacer(const std::string& field, const std::string& search,
                    const std::string& replace);

    std::pair<std::vector<std::string>, Value> run_impl(Value info) override;

    // Injected outtmpl validator (YoutubeDL.validate_outtmpl); returns
    // an error string or nullopt when the template is valid.
    using OuttmplValidator = std::function<std::optional<std::string>(const std::string&)>;
    void set_outtmpl_validator(OuttmplValidator v) { validator_ = std::move(v); }

protected:
    std::vector<Action> actions_;
    OuttmplValidator validator_;

    // Minimal %(field)s fallback when PpYdl has no evaluate_outtmpl.
    std::string evaluate_outtmpl_fallback(const std::string& tmpl, const Value& info);
};

class MetadataFromFieldPP : public MetadataParserPP {
public:
    MetadataFromFieldPP(PpYdl* ydl, std::vector<std::string> formats);
    // 'FROM:TO' with '\:' escaping, like the Python regex
    // r'(?s)(?P<in>.*?)(?<!\\):(?P<out>.+)$'.
    static std::pair<std::string, std::string> to_action(const std::string& f);
};

// Deprecated alias (Python: MetadataFromTitlePP).
class MetadataFromTitlePP : public MetadataParserPP {
public:
    MetadataFromTitlePP(PpYdl* ydl, const std::string& titleformat);
};

}  // namespace ytdlp
