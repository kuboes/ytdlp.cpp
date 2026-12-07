// utils/_utils.py FormatSorter + YoutubeDL.sort_formats (YoutubeDL.py).
// Sorts a format list best-last by a configurable field order (default:
// hidden, aud_or_vid, hasvid, ie_pref, lang, quality, res, fps, hdr:12,
// vcodec, channels, acodec, size, br, asr, proto, ext, hasaud, source, id).
//
// The settings table is shared across instances, exactly like Python's
// class attribute: evaluate_params() writes per-sort data (reverse /
// closest / limit / limit_text) into it, and _resolve_field_value() flips
// a field's convert to 'string' when it sees a non-numeric value. That
// mutation is visible to later sorts in the same process (e.g. a
// 'res:~720' sort makes a later 'res:720' limit a string, not 720.0).
// Tests that depend on this must run in a deliberate order; see
// tests/test_format_sorter.cpp.
#pragma once

#include <functional>
#include <string>
#include <vector>

#include "infodict.hpp"

namespace ytdlp {

// One field's contribution to a format's sort key, a Python tuple
// (tag, mid, last): (-10, 0) for a missing value, (1, value, 0) for a
// non-numeric value, (0, -abs(value-limit), ...) for closest, and
// (0, value, 0) / (0, -value, 0) / (-1, value, 0) otherwise. Compared
// like Python tuples: tag first, then mid (numbers below strings), then
// last. mid is a number or a string (never null in practice).
struct FormatFieldPref {
    int tag = 0;
    Value mid;
    double last = 0;
};

bool format_pref_less(const FormatFieldPref& a, const FormatFieldPref& b);
bool format_prefs_less(const std::vector<FormatFieldPref>& a,
                       const std::vector<FormatFieldPref>& b);

struct FormatSorterHooks {
    // May be empty (then deprecations / verbose lines are dropped).
    std::function<void(const std::string&)> deprecated_feature;
    std::function<void(const std::string&)> write_debug;
};

class FormatSorter {
public:
    // params: the ydl params dict (prefer_free_formats, format_sort,
    // format_sort_force, verbose). field_preference: the extractor's
    // _format_sort_fields (may be empty).
    FormatSorter(const Value& params, const std::vector<std::string>& field_preference,
                 FormatSorterHooks hooks = {});

    // Sort key for one format; mutates the format (_fill_sorting_fields).
    std::vector<FormatFieldPref> calculate_preference(Value& format);

    // Stable in-place sort of a formats array (ascending, best last).
    // Keys are computed once per format, like Python's key= function.
    void sort_formats(Value& formats);

    const std::vector<std::string>& order() const { return order_; }

    void print_verbose_info() const;

    // utils/_utils.py FormatSorter._fill_sorting_fields (static):
    // fills protocol / ext / video_ext / audio_ext / preference (-100 for
    // HEVC-over-FLV) and derives missing vbr / abr / tbr. Mutates format.
    static void fill_sorting_fields(Value& format);

    // The shared settings table (Python class attribute). Exposed for
    // tests that need to observe the leak; normally do not touch.
    static Value& shared_settings();

private:
    FormatSorterHooks hooks_;
    bool use_free_order_ = false;
    std::vector<std::string> sort_user_;
    std::vector<std::string> sort_extractor_;
    std::vector<std::string> order_;

    void evaluate_params(const Value& params, const std::vector<std::string>& field_preference);
    void add_item(const std::string& field, bool reverse, bool closest,
                  const std::string& limit_text, bool has_limit_text);
    // _resolve_field_value: returns the resolved limit / order value and
    // its Python str() rendering (for the verbose line).
    struct Resolved {
        Value value;
        std::string display;
    };
    Resolved resolve_field_value(const std::string& field, const Value& value,
                                 bool convert_none = false);
    Value get_field_setting(const std::string& field, const std::string& key);
    std::string get_field_string(const std::string& field, const std::string& key);
    bool get_field_bool(const std::string& field, const std::string& key);
    FormatFieldPref calculate_field_preference_from_value(
        const std::string& field, const std::string& type, const Value& value);
    FormatFieldPref calculate_field_preference(Value& format, const std::string& field);
};

}  // namespace ytdlp
