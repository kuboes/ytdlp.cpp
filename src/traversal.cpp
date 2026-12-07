// traverse_obj and helpers from yt_dlp/utils/traversal.py.
#include "traversal.hpp"
#include "utils_html.hpp"
#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <stdexcept>
#include "utils_errors.hpp"
#include "utils_parse.hpp"
#include "utils_url.hpp"

namespace ytdlp {

TravKey TravKey::types(std::vector<std::string> names) {
    TravKey k;
    k.kind = Kind::Set;
    for (auto& n : names) {
        SetItem it;
        it.is_type = true;
        it.type_name = n;
        k.set_items.push_back(std::move(it));
    }
    return k;
}
TravKey TravKey::transform(std::function<std::optional<Value>(const Value&)> f) {
    TravKey k;
    k.kind = Kind::Set;
    SetItem it;
    it.is_type = false;
    it.transform = std::move(f);
    k.set_items.push_back(std::move(it));
    return k;
}

TravKey trav_key_from_value(const Value& v) {
    if (v.is_null()) return TravKey::null_key();
    if (v.is_string()) return TravKey::str_key(v.as_string());
    if (v.is_number()) {
        double d = v.as_number();
        if (d == std::trunc(d) && std::fabs(d) < 9e15) return TravKey::int_key((long long)d);
        return TravKey::double_key(d);
    }
    if (v.is_bool()) return TravKey::int_key(v.as_bool() ? 1 : 0);
    return TravKey::null_key();
}

namespace {

bool is_discarded(const Value& v) { return v.is_null() || (v.is_object() && v.as_object().empty()); }

// Python str(obj) for traverse_string: strings/numbers/bools only; other
// types fall back to the JSON dump (Python would use repr()).
std::string value_to_str(const Value& v) {
    if (v.is_string()) return v.as_string();
    if (v.is_null()) return "None";
    if (v.is_bool()) return v.as_bool() ? "True" : "False";
    if (v.is_number()) {
        double d = v.as_number();
        if (d == std::trunc(d) && std::fabs(d) < 9e15) return std::to_string((long long)d);
        char buf[64];
        auto r = std::to_chars(buf, buf + sizeof buf, d);
        if (r.ec == std::errc()) return std::string(buf, r.ptr);
        return v.dump();
    }
    return v.dump();
}

std::string casefold_str(const std::string& s) {
    std::string out = s;
    for (auto& c : out) c = (char)std::tolower((unsigned char)c);
    return out;
}

std::string number_key_str(const TravKey& k) {
    if (k.kind == TravKey::Kind::Int) return std::to_string(k.num);
    auto s = str_or_none(Value(k.dbl));
    return s ? *s : "";
}

// Python list slicing (negative indices, clamping, step).
std::vector<Value> py_slice_vec(const std::vector<Value>& v, std::optional<long long> start,
                                std::optional<long long> stop, long long step) {
    long long n = (long long)v.size();
    auto norm = [&](std::optional<long long> idx, long long def) {
        long long i = idx.has_value() ? *idx : def;
        if (i < 0) i += n;
        return i;
    };
    std::vector<Value> out;
    if (step == 0) throw std::invalid_argument("slice step cannot be zero");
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
std::string py_slice_str(const std::string& s, std::optional<long long> start,
                         std::optional<long long> stop, long long step) {
    std::vector<Value> chars;
    for (char c : s) chars.push_back(Value(std::string(1, c)));
    std::string out;
    for (auto& v : py_slice_vec(chars, start, stop, step)) out += v.as_string();
    return out;
}

bool type_matches(const std::string& name, const Value& v) {
    if (name == "str") return v.is_string();
    if (name == "int") return v.is_bool() || (v.is_number() && v.as_number() == std::trunc(v.as_number()));
    if (name == "float") return v.is_number() && v.as_number() != std::trunc(v.as_number());
    if (name == "bool") return v.is_bool();
    if (name == "dict") return v.is_object();
    if (name == "list") return v.is_array();
    return false;
}

// type_test: returns the value, or nullopt when it does not match.
std::optional<Value> type_test(const TraverseOptions& opts, const Value& v) {
    if (opts.expected_type_name) {
        return type_matches(*opts.expected_type_name, v) ? std::optional<Value>(v) : std::nullopt;
    }
    if (opts.expected_type_fn) {
        try {
            return opts.expected_type_fn(v);
        } catch (const RequiredError&) {
            throw;
        } catch (...) {
            return std::nullopt;
        }
    }
    return v;
}
bool has_expected_type(const TraverseOptions& opts) {
    return opts.expected_type_name.has_value() || (bool)opts.expected_type_fn;
}

struct KeyResult {
    bool branching = false;
    std::vector<Value> values; // exactly 1 element when !branching (may be null)
};

// Forward declarations for mutual recursion.
std::tuple<std::vector<Value>, bool, bool> apply_path(const Value& start, const TravPath& path,
                                                      bool test_type, const TraverseOptions& opts);
Value traverse_obj_inner(const Value& obj, const TravPath& path, bool allow_empty, bool test_type,
                         const TraverseOptions& opts);

KeyResult apply_key(const TravKey& key, const Value& obj, bool is_last, const TraverseOptions& opts) {
    const std::optional<Value>& default_value = opts.default_value;
    // obj is None and traverse_string: Ellipsis/callable/slice branch empty;
    // any other key gives no result (Python: the `if obj is None` branch
    // is entered and result stays None, never str(None)[key]).
    if (obj.is_null() && opts.traverse_string) {
        if (key.kind == TravKey::Kind::Ellipsis || key.kind == TravKey::Kind::Func ||
            key.kind == TravKey::Kind::Slice)
            return {true, {}};
        return {false, {Value()}};
    }
    switch (key.kind) {
        case TravKey::Kind::Null:
            return {false, {obj}};
        case TravKey::Kind::Set: {
            if (key.set_items.empty()) throw std::invalid_argument("empty set key");
            bool all_types = true;
            for (auto& it : key.set_items)
                if (!it.is_type) all_types = false;
            if (key.set_items.size() > 1 || all_types) {
                if (!all_types) throw std::invalid_argument("set with >1 items must contain only types");
                for (auto& it : key.set_items)
                    if (type_matches(it.type_name, obj)) return {false, {obj}};
                return {false, {Value()}};
            }
            // Single transform function (try_call: only common
            // exceptions are swallowed; RequiredError propagates).
            try {
                auto r = key.set_items[0].transform(obj);
                return {false, {r ? *r : Value()}};
            } catch (const RequiredError&) {
                throw;
            } catch (...) {
                return {false, {Value()}};
            }
        }
        case TravKey::Kind::Branch: {
            std::vector<Value> out;
            for (auto& branch : key.branches) {
                auto [objs, br, is_dict] = apply_path(obj, branch, is_last, opts);
                (void)br;
                (void)is_dict;
                out.insert(out.end(), objs.begin(), objs.end());
            }
            return {true, out};
        }
        case TravKey::Kind::Ellipsis: {
            if (obj.is_object()) {
                std::vector<Value> out;
                for (auto& kv : obj.as_object()) out.push_back(kv.second);
                return {true, out};
            }
            if (obj.is_array()) return {true, obj.as_array()};
            if (opts.traverse_string) return {false, {Value(value_to_str(obj))}};
            return {true, {}};
        }
        case TravKey::Kind::Func: {
            if (obj.is_object()) {
                std::vector<Value> out;
                for (auto& kv : obj.as_object()) {
                    bool keep = false;
                    try {
                        keep = key.func(Value(kv.first), kv.second);
                    } catch (...) {
                        keep = false;
                    }
                    if (keep) out.push_back(kv.second);
                }
                return {true, out};
            }
            if (obj.is_array()) {
                std::vector<Value> out;
                for (size_t i = 0; i < obj.as_array().size(); ++i) {
                    bool keep = false;
                    try {
                        keep = key.func(Value((long long)i), obj.as_array()[i]);
                    } catch (...) {
                        keep = false;
                    }
                    if (keep) out.push_back(obj.as_array()[i]);
                }
                return {true, out};
            }
            if (opts.traverse_string) {
                std::string s = value_to_str(obj);
                std::string out;
                for (size_t i = 0; i < s.size(); ++i) {
                    bool keep = false;
                    try {
                        keep = key.func(Value((long long)i), Value(std::string(1, s[i])));
                    } catch (...) {
                        keep = false;
                    }
                    if (keep) out += s[i];
                }
                return {false, {Value(out)}};
            }
            return {true, {}};
        }
        case TravKey::Kind::Dict: {
            Value::Object out;
            for (auto& entry : key.dict_entries) {
                Value v = traverse_obj_inner(obj, entry.second, false, is_last, opts);
                if (!v.is_null()) {
                    out.push_back({entry.first.is_string() ? entry.first.as_string()
                                  : entry.first.is_number() ? number_key_str(trav_key_from_value(entry.first))
                                                            : entry.first.dump(),
                                   v});
                } else if (default_value) {
                    out.push_back({entry.first.is_string() ? entry.first.as_string() : entry.first.dump(),
                                   *default_value});
                }
            }
            if (out.empty()) return {false, {Value()}};
            return {false, {Value(std::move(out))}};
        }
        case TravKey::Kind::String:
        case TravKey::Kind::Int:
        case TravKey::Kind::Double: {
            if (obj.is_object()) {
                std::string lookup = key.kind == TravKey::Kind::String
                                         ? key.str
                                         : number_key_str(key);
                const Value* found = obj.find(lookup);
                if (!found && !opts.casesense && key.kind == TravKey::Kind::String) {
                    std::string folded = casefold_str(lookup);
                    for (auto& kv : obj.as_object())
                        if (casefold_str(kv.first) == folded) {
                            found = &kv.second;
                            break;
                        }
                }
                return {false, {found ? *found : Value()}};
            }
            if ((key.kind == TravKey::Kind::Int) && obj.is_array()) {
                long long idx = key.num;
                long long n = (long long)obj.as_array().size();
                if (idx < 0) idx += n;
                if (idx < 0 || idx >= n) return {false, {Value()}};
                return {false, {obj.as_array()[(size_t)idx]}};
            }
            if ((key.kind == TravKey::Kind::Int) && opts.traverse_string) {
                std::string s = value_to_str(obj);
                long long idx = key.num;
                long long n = (long long)s.size();
                if (idx < 0) idx += n;
                if (idx < 0 || idx >= n) return {false, {Value()}};
                return {false, {Value(std::string(1, s[(size_t)idx]))}};
            }
            return {false, {Value()}};
        }
        case TravKey::Kind::Slice: {
            if (obj.is_array())
                return {true, py_slice_vec(obj.as_array(), key.slice_start, key.slice_stop, key.slice_step)};
            if (opts.traverse_string)
                return {false, {Value(py_slice_str(value_to_str(obj), key.slice_start, key.slice_stop,
                                                   key.slice_step))}};
            return {false, {Value()}};
        }
        default:
            return {false, {Value()}};
    }
}

// Returns (objs, has_branched, last key is dict).
std::tuple<std::vector<Value>, bool, bool> apply_path(const Value& start, const TravPath& path,
                                                      bool test_type, const TraverseOptions& opts) {
    std::vector<Value> objs = {start};
    bool has_branched = false;
    TravKey last_key = TravKey::null_key();
    bool have_key = false;
    for (size_t i = 0; i < path.size(); ++i) {
        TravKey key = path[i];
        bool last = (i + 1 == path.size());
        last_key = key;
        have_key = true;
        if (!opts.casesense && key.kind == TravKey::Kind::String) key.str = casefold_str(key.str);
        if (key.kind == TravKey::Kind::Any) {
            has_branched = false;
            std::vector<Value> filtered;
            for (auto& o : objs)
                if (!is_discarded(o)) filtered.push_back(o);
            objs = {filtered.empty() ? Value() : filtered[0]};
            continue;
        }
        if (key.kind == TravKey::Kind::All) {
            has_branched = false;
            std::vector<Value> filtered;
            for (auto& o : objs)
                if (!is_discarded(o)) filtered.push_back(o);
            objs = {Value(filtered)};
            continue;
        }
        if (key.kind == TravKey::Kind::Filter) {
            std::vector<Value> filtered;
            for (auto& o : objs)
                if (o.truthy()) filtered.push_back(o);
            objs = std::move(filtered);
            continue;
        }
        std::vector<Value> next;
        for (auto& o : objs) {
            KeyResult r = apply_key(key, o, last, opts);
            has_branched = has_branched || r.branching;
            next.insert(next.end(), r.values.begin(), r.values.end());
        }
        objs = std::move(next);
    }
    if (test_type && has_expected_type(opts)) {
        bool last_is_container = have_key && (last_key.kind == TravKey::Kind::Dict ||
                                              last_key.kind == TravKey::Kind::Branch);
        if (!last_is_container) {
            std::vector<Value> typed;
            for (auto& o : objs) {
                auto t = type_test(opts, o);
                typed.push_back(t ? *t : Value());
            }
            objs = std::move(typed);
        }
    }
    bool is_dict = have_key && last_key.kind == TravKey::Kind::Dict;
    return {objs, has_branched, is_dict};
}

Value traverse_obj_inner(const Value& obj, const TravPath& path, bool allow_empty, bool test_type,
                         const TraverseOptions& opts) {
    auto [results_all, has_branched, is_dict] = apply_path(obj, path, test_type, opts);
    std::vector<Value> results;
    for (auto& v : results_all)
        if (!is_discarded(v)) results.push_back(v);
    if (opts.get_all && has_branched) {
        if (!results.empty()) return Value(results);
        if (allow_empty) return opts.default_value ? *opts.default_value : Value::array({});
        return Value();
    }
    if (!results.empty()) return results[0];
    if (allow_empty && is_dict) return Value::object({});
    return Value();
}

}  // namespace

Value traverse_obj(const Value& obj, const std::vector<TravPath>& paths, const TraverseOptions& opts) {
    for (size_t i = 0; i < paths.size(); ++i) {
        bool is_last = (i + 1 == paths.size());
        try {
            Value result = traverse_obj_inner(obj, paths[i], is_last, true, opts);
            if (!result.is_null()) return result;
        } catch (const RequiredError& e) {
            if (is_last) throw ExtractorError(e.what(), false);
            // Otherwise fall through to the next alternative path.
        }
    }
    return opts.default_value ? *opts.default_value : Value();
}
Value traverse_obj(const Value& obj, const TravPath& path, const TraverseOptions& opts) {
    return traverse_obj(obj, std::vector<TravPath>{path}, opts);
}
Value traverse_obj(const Value& obj, const TravKey& key, const TraverseOptions& opts) {
    return traverse_obj(obj, TravPath{key}, opts);
}
Value traverse_obj(const Value& obj, const Value& path_value, const TraverseOptions& opts) {
    TravPath path;
    if (path_value.is_array()) {
        for (auto& el : path_value.as_array()) path.push_back(trav_key_from_value(el));
    } else {
        path.push_back(trav_key_from_value(path_value));
    }
    return traverse_obj(obj, path, opts);
}

Value dict_get(const Value& d, const std::vector<Value>& keys, const Value& def, bool skip_false_values) {
    if (!d.is_object()) return def;
    for (auto& k : keys) {
        if (!k.is_string()) continue;
        const Value* v = d.find(k.as_string());
        if (v && !v->is_null() && (v->truthy() || !skip_false_values)) return *v;
    }
    return def;
}

Value get_first(const Value& obj, const std::vector<TravPath>& paths, const TraverseOptions& opts_in) {
    TraverseOptions opts = opts_in;
    opts.get_all = false;
    std::vector<TravPath> wrapped;
    for (auto& p : paths) {
        TravPath w = {TravKey::ellipsis()};
        w.insert(w.end(), p.begin(), p.end());
        wrapped.push_back(std::move(w));
    }
    return traverse_obj(obj, wrapped, opts);
}

std::function<std::optional<Value>(const Value&)> make_value(const Value& v) {
    return [v](const Value&) -> std::optional<Value> { return v; };
}
std::function<std::optional<Value>(const Value&)> make_require(const std::string& name) {
    return [name](const Value& v) -> std::optional<Value> {
        if (v.is_null()) throw RequiredError("Unable to extract " + name);
        return v;
    };
}

Value subs_list_to_dict(const Value& subs, const std::optional<std::string>& lang,
                        const std::optional<std::string>& ext) {
    Value::Object result;
    auto find_in_result = [&](const std::string& id) -> Value::Object::iterator {
        return std::find_if(result.begin(), result.end(),
                            [&](const auto& kv) { return kv.first == id; });
    };
    if (!subs.is_array()) return Value::object({});
    for (Value sub_in : subs.as_array()) {
        if (!sub_in.is_object()) continue;
        Value sub = sub_in.deep_copy();
        const Value* url_v = sub.find("url");
        bool has_url = url_v && url_or_none(url_v->is_string() ? url_v->as_string() : std::string()).has_value();
        bool has_data = sub.contains("data") && !sub.find("data")->is_null();
        if (!has_url && !has_data) continue;
        std::string sub_id;
        const Value* id_v = sub.find("id");
        if (id_v && id_v->is_string() && !id_v->as_string().empty()) {
            sub_id = id_v->as_string();
        } else {
            if (!lang) continue;
            sub_id = *lang;
        }
        sub.erase("id");
        const Value* ext_v = sub.find("ext");
        if (ext_v && ext_v->is_string() && !ext_v->as_string().empty()) {
            // keep existing ext
        } else if (!ext) {
            sub.erase("ext");
        } else {
            sub.set("ext", Value(*ext));
        }
        auto it = find_in_result(sub_id);
        if (it == result.end()) {
            result.push_back({sub_id, Value::array({sub})});
        } else {
            it->second.as_array().push_back(sub);
        }
    }
    // Sort each list by quality (default 0), popping the quality key.
    for (auto& kv : result) {
        auto& arr = kv.second.as_array();
        auto quality = [](const Value& x) {
            const Value* q = x.is_object() ? x.find("quality") : nullptr;
            if (!q || q->is_null()) return 0.0;
            if (q->is_number()) return q->as_number();
            return q->truthy() ? 1.0 : 0.0;
        };
        std::stable_sort(arr.begin(), arr.end(),
                         [&](const Value& a, const Value& b) { return quality(a) < quality(b); });
        for (auto& item : arr) item.erase("quality");
    }
    return Value(std::move(result));
}
std::function<std::optional<Value>(const Value&)> subs_list_to_dict_fn(
    const std::optional<std::string>& lang, const std::optional<std::string>& ext) {
    return [lang, ext](const Value& subs) -> std::optional<Value> {
        return subs_list_to_dict(subs, lang, ext);
    };
}

std::string TrimStr::apply(const std::string& s) const {
    size_t start_idx = 0;
    if (start && s.rfind(*start, 0) == 0) start_idx = start->size();
    if (end && !end->empty() && s.size() >= end->size() &&
        s.compare(s.size() - end->size(), end->size(), *end) == 0) {
        if (s.size() - start_idx < end->size()) return "";
        return s.substr(start_idx, s.size() - start_idx - end->size());
    }
    return s.substr(start_idx);
}
std::optional<Value> TrimStr::operator()(const Value& s) const {
    if (s.is_null()) return std::nullopt;
    if (!s.is_string()) return std::nullopt;
    return Value(apply(s.as_string()));
}
TrimStr trim_str(const std::optional<std::string>& start, const std::optional<std::string>& end) {
    return TrimStr{start, end};
}

std::function<Value(const Value&)> unpack_fn(
    const std::function<Value(const std::vector<Value>&)>& func) {
    return [func](const Value& items) -> Value {
        if (!items.is_array()) throw std::invalid_argument("unpack requires a list argument");
        return func(items.as_array());
    };
}


// ---- find_element / find_elements (utils_html backed) ----
std::function<std::optional<Value>(const Value&)> find_element(
    const std::optional<std::string>& tag, const std::optional<std::string>& id,
    const std::optional<std::string>& cls, const std::optional<std::string>& attr,
    const std::optional<std::string>& value, bool html, bool regex) {
    const std::string ANY_TAG = R"([\w:.-]+)";
    if (attr && value) {
        if (cls) throw std::invalid_argument("Cannot match both attr and cls");
        if (id) throw std::invalid_argument("Cannot match both attr and id");
        return [attr, value, tag, html, regex, ANY_TAG](const Value& page) -> std::optional<Value> {
            if (!page.is_string()) return std::nullopt;
            auto r = html ? get_element_html_by_attribute(*attr, *value, page.as_string(),
                                                          tag.value_or(ANY_TAG), !regex)
                          : get_element_by_attribute(*attr, *value, page.as_string(),
                                                     tag.value_or(ANY_TAG), !regex);
            return r ? std::optional<Value>(Value(*r)) : std::nullopt;
        };
    }
    if (cls) {
        if (id) throw std::invalid_argument("Cannot match both cls and id");
        if (tag) throw std::invalid_argument("Cannot match both cls and tag");
        if (regex) throw std::invalid_argument("Cannot use regex with cls");
        return [cls, html](const Value& page) -> std::optional<Value> {
            if (!page.is_string()) return std::nullopt;
            auto r = html ? get_element_html_by_class(*cls, page.as_string())
                          : get_element_by_class(*cls, page.as_string());
            return r ? std::optional<Value>(Value(*r)) : std::nullopt;
        };
    }
    if (id) {
        return [id, tag, html, regex, ANY_TAG](const Value& page) -> std::optional<Value> {
            if (!page.is_string()) return std::nullopt;
            auto r = html ? get_element_html_by_attribute("id", *id, page.as_string(),
                                                          tag.value_or(ANY_TAG), !regex)
                          : get_element_by_attribute("id", *id, page.as_string(),
                                                     tag.value_or(ANY_TAG), !regex);
            return r ? std::optional<Value>(Value(*r)) : std::nullopt;
        };
    }
    if (!tag) throw std::invalid_argument("One of tag, id, cls or (attr AND value) is required");
    return [tag, html](const Value& page) -> std::optional<Value> {
        if (!page.is_string()) return std::nullopt;
        auto [content, whole] = get_element_text_and_html_by_tag(*tag, page.as_string());
        return Value(html ? whole : content);
    };
}
std::function<std::optional<Value>(const Value&)> find_elements(
    const std::optional<std::string>& tag, const std::optional<std::string>& cls,
    const std::optional<std::string>& attr, const std::optional<std::string>& value,
    bool html, bool regex) {
    if (!cls && !(attr && value))
        throw std::invalid_argument("One of cls or (attr AND value) is required");
    if (attr && value) {
        if (cls) throw std::invalid_argument("Cannot match both attr and cls");
        return [attr, value, tag, html, regex](const Value& page) -> std::optional<Value> {
            if (!page.is_string()) return std::nullopt;
            auto r = html ? get_elements_html_by_attribute(*attr, *value, page.as_string(),
                                                           tag.value_or(R"([\w:.-]+)"), !regex)
                          : get_elements_by_attribute(*attr, *value, page.as_string(),
                                                      tag.value_or(R"([\w:.-]+)"), !regex);
            std::vector<Value> out;
            for (auto& x : r) out.push_back(Value(x));
            return Value(out);
        };
    }
    if (tag) throw std::invalid_argument("Cannot match both cls and tag");
    if (regex) throw std::invalid_argument("Cannot use regex with cls");
    return [cls, html](const Value& page) -> std::optional<Value> {
        if (!page.is_string()) return std::nullopt;
        auto r = html ? get_elements_html_by_class(*cls, page.as_string())
                      : get_elements_by_class(*cls, page.as_string());
        std::vector<Value> out;
        for (auto& x : r) out.push_back(Value(x));
        return Value(out);
    };
}
}  // namespace ytdlp
