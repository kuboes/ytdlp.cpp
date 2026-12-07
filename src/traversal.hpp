// traverse_obj and helpers from yt_dlp/utils/traversal.py.
// A traversal path is a list of TravKey; each key can be a plain lookup
// (str/int/double), Ellipsis, a slice, a branch (list/tuple of sub-paths),
// a dict transform, a filter function, a type/transform set, or the
// any/all/filter builtins. Values are the shared infodict Value type, so
// Python dict keys that are ints/floats are stored as their str() form
// ("100", "1.2"); there is no re.Match / XML Element / Morsel equivalent
// here, so those traversal branches are not supported (see README).
#pragma once
#include <functional>
#include <stdexcept>
#include <optional>
#include <string>
#include <utility>
#include <vector>
#include "infodict.hpp"

namespace ytdlp {

struct TravKey {
    enum class Kind { Null, String, Int, Double, Ellipsis, Slice, Branch, Dict, Func, Set, Any, All, Filter };
    Kind kind = Kind::Null;
    std::string str;   // String key
    long long num = 0; // Int key
    double dbl = 0;    // Double key

    std::optional<long long> slice_start, slice_stop;
    long long slice_step = 1;

    // Branch: each element is a sub-path.
    std::vector<std::vector<TravKey>> branches;
    // Dict: (result key, sub-path) pairs; result keys are Values.
    std::vector<std::pair<Value, std::vector<TravKey>>> dict_entries;

    // Func: filter (key, value) -> keep? Exceptions are swallowed (try_call).
    std::function<bool(const Value&, const Value&)> func;

    struct SetItem {
        bool is_type = false;
        std::string type_name; // "str", "int", "float", "bool", "dict", "list"
        std::function<std::optional<Value>(const Value&)> transform;
    };
    std::vector<SetItem> set_items;

    static TravKey null_key() { return TravKey{}; }
    static TravKey str_key(std::string s) {
        TravKey k;
        k.kind = Kind::String;
        k.str = std::move(s);
        return k;
    }
    static TravKey int_key(long long n) {
        TravKey k;
        k.kind = Kind::Int;
        k.num = n;
        return k;
    }
    static TravKey double_key(double d) {
        TravKey k;
        k.kind = Kind::Double;
        k.dbl = d;
        return k;
    }
    static TravKey ellipsis() {
        TravKey k;
        k.kind = Kind::Ellipsis;
        return k;
    }
    static TravKey slice_key(std::optional<long long> start, std::optional<long long> stop,
                             long long step = 1) {
        TravKey k;
        k.kind = Kind::Slice;
        k.slice_start = start;
        k.slice_stop = stop;
        k.slice_step = step;
        return k;
    }
    static TravKey branch(std::vector<std::vector<TravKey>> branches) {
        TravKey k;
        k.kind = Kind::Branch;
        k.branches = std::move(branches);
        return k;
    }
    static TravKey dict_key(std::vector<std::pair<Value, std::vector<TravKey>>> entries) {
        TravKey k;
        k.kind = Kind::Dict;
        k.dict_entries = std::move(entries);
        return k;
    }
    static TravKey func_key(std::function<bool(const Value&, const Value&)> f) {
        TravKey k;
        k.kind = Kind::Func;
        k.func = std::move(f);
        return k;
    }
    static TravKey set_key(std::vector<SetItem> items) {
        TravKey k;
        k.kind = Kind::Set;
        k.set_items = std::move(items);
        return k;
    }
    // {type} / {type, type, ...} type filter.
    static TravKey types(std::vector<std::string> names);
    // {func} transform.
    static TravKey transform(std::function<std::optional<Value>(const Value&)> f);
    static TravKey any_key() {
        TravKey k;
        k.kind = Kind::Any;
        return k;
    }
    static TravKey all_key() {
        TravKey k;
        k.kind = Kind::All;
        return k;
    }
    static TravKey filter_key() {
        TravKey k;
        k.kind = Kind::Filter;
        return k;
    }
};
using TravPath = std::vector<TravKey>;

// Build a TravKey from a plain Value (str/int/float/None) as used by
// format_field's variadic(field) call.
TravKey trav_key_from_value(const Value& v);

struct TraverseOptions {
    std::optional<Value> default_value; // nullopt == NO_DEFAULT
    // expected_type: a type name ("str", "int", "float", "bool", "dict",
    // "list") or a transform function. A name wins if both are set.
    std::optional<std::string> expected_type_name;
    std::function<std::optional<Value>(const Value&)> expected_type_fn;
    bool get_all = true;
    bool casesense = true;
    bool traverse_string = false;
};

// traverse_obj(obj, paths...): tries each path in order, returns the first
// that produces a non-None result, else default (null Value when NO_DEFAULT).
Value traverse_obj(const Value& obj, const std::vector<TravPath>& paths,
                   const TraverseOptions& opts = {});
Value traverse_obj(const Value& obj, const TravPath& path, const TraverseOptions& opts = {});
Value traverse_obj(const Value& obj, const TravKey& key, const TraverseOptions& opts = {});
// Path given as a Value: an array of plain keys (format_field's variadic).
Value traverse_obj(const Value& obj, const Value& path_value, const TraverseOptions& opts = {});

Value dict_get(const Value& d, const std::vector<Value>& keys, const Value& def = Value(),
               bool skip_false_values = true);
Value get_first(const Value& obj, const std::vector<TravPath>& paths,
                const TraverseOptions& opts = {});

// value(x): transform that always returns x. require(name): transform that
// passes non-None through and raises RequiredError on None.
std::function<std::optional<Value>(const Value&)> make_value(const Value& v);
std::function<std::optional<Value>(const Value&)> make_require(const std::string& name);
class RequiredError : public std::runtime_error {
public:
    explicit RequiredError(const std::string& msg) : std::runtime_error(msg) {}
};

// subs_list_to_dict(subs, lang, ext) and its curried transform form.
Value subs_list_to_dict(const Value& subs, const std::optional<std::string>& lang,
                        const std::optional<std::string>& ext);
std::function<std::optional<Value>(const Value&)> subs_list_to_dict_fn(
    const std::optional<std::string>& lang = std::string("und"),
    const std::optional<std::string>& ext = std::nullopt);

struct TrimStr {
    std::optional<std::string> start, end;
    std::string apply(const std::string& s) const;
    std::optional<Value> operator()(const Value& s) const;
};
TrimStr trim_str(const std::optional<std::string>& start = std::nullopt,
                 const std::optional<std::string>& end = std::nullopt);

// unpack(func)(items) == func(*items).
std::function<Value(const Value&)> unpack_fn(
    const std::function<Value(const std::vector<Value>&)>& func);

// find_element / find_elements (utils_html backed). Declared here, defined
// in traversal.cpp once utils_html exists.
std::function<std::optional<Value>(const Value&)> find_element(
    const std::optional<std::string>& tag, const std::optional<std::string>& id,
    const std::optional<std::string>& cls, const std::optional<std::string>& attr,
    const std::optional<std::string>& value, bool html = false, bool regex = false);
std::function<std::optional<Value>(const Value&)> find_elements(
    const std::optional<std::string>& tag, const std::optional<std::string>& cls,
    const std::optional<std::string>& attr, const std::optional<std::string>& value,
    bool html = false, bool regex = false);

}  // namespace ytdlp
