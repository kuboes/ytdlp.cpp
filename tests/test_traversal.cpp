// Tests for traversal (yt_dlp/utils/traversal.py), translated from
// test/test_traversal.py. Python dict keys that are ints/floats are stored
// as their str() form ("100", "1.2"); re.Match / XML / Morsel cases have no
// C++ equivalent and are skipped (see README).
#include "test_common.hpp"
#include "traversal.hpp"
#include "utils_parse.hpp"
#include "utils_url.hpp"

using namespace ytdlp;

static Value obj(std::initializer_list<std::pair<std::string, Value>> items) {
    return Value::object(items);
}
static Value arr(std::initializer_list<Value> items) { return Value::array(items); }
static TravKey S(const std::string& s) { return TravKey::str_key(s); }
static TravKey I(long long n) { return TravKey::int_key(n); }
static TravKey E() { return TravKey::ellipsis(); }
static TravPath P(std::initializer_list<TravKey> ks) { return TravPath(ks); }

static Value test_data() {
    return obj({
        {"100", Value(100)},
        {"1.2", Value(1.2)},
        {"str", Value("str")},
        {"None", Value()},
        {"urls", arr({obj({{"index", Value(0)}, {"url", Value("https://www.example.com/0")}}),
                      obj({{"index", Value(1)}, {"url", Value("https://www.example.com/1")}})})},
        {"data", arr({obj({{"index", Value(2)}}), obj({{"index", Value(3)}})})},
        {"dict", obj({})},
    });
}

static void test_base() {
    Value d = test_data();
    CHECK_EQ(traverse_obj(d, P({S("str")})), Value("str"));
    CHECK_EQ(traverse_obj(d, P({S("str")})), Value("str")); // list path
    CHECK_EQ(traverse_obj(d, S("str")), Value("str"));
    CHECK_EQ(traverse_obj(d, I(100)), Value(100));
    CHECK_EQ(traverse_obj(d, TravKey::double_key(1.2)), Value(1.2));
    CHECK_EQ(traverse_obj(d, TravKey::null_key()), d);
}

static void test_ellipsis() {
    Value d = test_data();
    // All non-discarded values, in insertion order.
    Value r = traverse_obj(d, E());
    CHECK(r.is_array());
    CHECK_EQ(r.as_array().size(), (size_t)5);
    CHECK_EQ(traverse_obj(d, P({S("urls"), I(0), E()})),
             arr({Value(0), Value("https://www.example.com/0")}));
    CHECK_EQ(traverse_obj(d, P({E(), E(), S("url")})),
             arr({Value("https://www.example.com/0"), Value("https://www.example.com/1")}));
    CHECK_EQ(traverse_obj(d, P({E(), E(), S("index")})),
             arr({Value(0), Value(1), Value(2), Value(3)}));
    CHECK_EQ(traverse_obj(arr({Value(0), Value(1), Value(2), Value(3)}), E()),
             arr({Value(0), Value(1), Value(2), Value(3)}));
}

static void test_function() {
    Value d = test_data();
    auto f = TravKey::func_key([](const Value& k, const Value& v) {
        return k.is_string() && k.as_string() == "urls" && v.is_array();
    });
    CHECK_EQ(traverse_obj(d, f), arr({d.find("urls")->deep_copy()}));
    auto g = TravKey::func_key([](const Value&, const Value& v) {
        if (v.is_string()) return !v.as_string().empty(); // x[0] is a str
        if (v.is_array() && !v.as_array().empty()) return v.as_array()[0].is_string();
        return false; // numbers/None/dicts raise inside the lambda in Python
    });
    CHECK_EQ(traverse_obj(d, g), arr({Value("str")}));
    auto h = TravKey::func_key([](const Value&, const Value& v) {
        return v.is_number() && ((long long)v.as_number() % 2 == 0);
    });
    CHECK_EQ(traverse_obj(arr({Value(0), Value(1), Value(2), Value(3)}), h),
             arr({Value(0), Value(2)}));
}

static void test_set() {
    Value d = test_data();
    auto upper = [](const Value& v) -> std::optional<Value> {
        if (!v.is_string()) return std::nullopt;
        std::string s = v.as_string();
        for (auto& c : s) c = (char)std::toupper((unsigned char)c);
        return Value(s);
    };
    CHECK_EQ(traverse_obj(d, P({E(), TravKey::transform(upper)})), arr({Value("STR")}));
    CHECK_EQ(traverse_obj(d, P({E(), TravKey::types({"str"})})), arr({Value("str")}));
    CHECK_EQ(traverse_obj(d, P({E(), TravKey::types({"str", "int"})})), arr({Value(100), Value("str")}));
    CHECK_EQ(traverse_obj(d, TravKey::types({"dict"})), d);
    auto str_or_none_fn = [](const Value& v) -> std::optional<Value> {
        auto r = str_or_none(v);  // no default: non-scalars give nullopt (discarded)
        if (!r) return std::nullopt;
        return Value(*r);
    };
    // Only scalar values here: C++ str_or_none returns "" for containers.
    Value scalars = obj({{"a", Value(100)}, {"b", Value(1.2)}, {"c", Value("str")}, {"d", Value()}});
    CHECK_EQ(traverse_obj(scalars, P({E(), TravKey::transform(str_or_none_fn)})),
             arr({Value("100"), Value("1.2"), Value("str")}));
    CHECK_EQ(traverse_obj(d, P({S("fail"), TravKey::transform([](const Value&) -> std::optional<Value> {
                              return Value("const");
                          })})),
             Value("const"));
    CHECK_THROWS(traverse_obj(d, TravKey::set_key({})));
    TravKey bad = TravKey::set_key({TravKey::SetItem{false, "", upper},
                                   TravKey::SetItem{true, "str", nullptr}});
    CHECK_THROWS(traverse_obj(d, bad));
}

static void test_slice() {
    Value d = test_data();
    CHECK(traverse_obj(d, P({S("dict"), TravKey::slice_key(std::nullopt, 1)})).is_null());
    Value seq = arr({Value(0), Value(1), Value(2), Value(3), Value(4)});
    CHECK_EQ(traverse_obj(seq, TravKey::slice_key(std::nullopt, 1)), arr({Value(0)}));
    CHECK_EQ(traverse_obj(seq, TravKey::slice_key(1, 2)), arr({Value(1)}));
    CHECK_EQ(traverse_obj(seq, TravKey::slice_key(1, 4, 2)), arr({Value(1), Value(3)}));
}

static void test_alternatives() {
    Value d = test_data();
    CHECK_EQ(traverse_obj(d, {P({S("fail")}), P({S("str")})}), Value("str"));
    CHECK_EQ(traverse_obj(d, {P({S("str")}), P({I(100)})}), Value("str"));
    CHECK(traverse_obj(d, {P({S("fail")}), P({S("fail")})}).is_null());
    CHECK_EQ(traverse_obj(d, {P({E(), S("fail")}), P({I(100)})}), Value(100));
    CHECK_EQ(traverse_obj(d, {P({S("dict"), E()}), P({S("data"), E()})}),
             arr({obj({{"index", Value(2)}}), obj({{"index", Value(3)}})}));
}

static void test_branching_nesting() {
    Value d = test_data();
    CHECK_EQ(traverse_obj(d, P({S("urls"), TravKey::branch({P({I(3)}), P({I(0)})}), S("url")})),
             arr({Value("https://www.example.com/0")}));
    CHECK_EQ(traverse_obj(d, P({S("urls"),
                                TravKey::branch({P({I(1), S("fail")}), P({I(0), S("url")})})})),
             arr({Value("https://www.example.com/0")}));
    CHECK_EQ(traverse_obj(arr({Value("0"), arr({Value(1), Value(2)})}),
                         P({TravKey::branch({P({I(0)}), P({I(1)})}), I(0)})),
             arr({Value(1)}));
    CHECK_EQ(traverse_obj(d, P({S("urls"), TravKey::branch(
             {P({I(0), TravKey::branch({P({S("fail")}), P({S("url")})})}), P({I(1), S("url")})})})),
             arr({Value("https://www.example.com/0"), Value("https://www.example.com/1")}));
    CHECK_EQ(traverse_obj(d, P({S("urls"), TravKey::branch(
             {P({S("fail")}), P({E(), S("url")})})})),
             arr({Value("https://www.example.com/0"), Value("https://www.example.com/1")}));
}

static void test_dict() {
    Value d = test_data();
    CHECK_EQ(traverse_obj(d, TravKey::dict_key({{Value(0), P({I(100)})}, {Value(1), P({TravKey::double_key(1.2)})}})),
             obj({{"0", Value(100)}, {"1", Value(1.2)}}));
    CHECK_EQ(traverse_obj(d, TravKey::dict_key({{Value(0), P({S("urls"), I(0), S("url")})}})),
             obj({{"0", Value("https://www.example.com/0")}}));
    CHECK_EQ(traverse_obj(d, TravKey::dict_key({{Value(0), P({S("urls"), TravKey::branch({P({I(3)}), P({I(0)})}), S("url")})}})),
             obj({{"0", arr({Value("https://www.example.com/0")})}}));
    CHECK_EQ(traverse_obj(d, TravKey::dict_key({{Value(0), P({S("fail")})}})), obj({}));
    TraverseOptions with_default;
    with_default.default_value = Value("DEFAULT");
    CHECK_EQ(traverse_obj(d, TravKey::dict_key({{Value(0), P({S("fail")})}}), with_default),
             obj({{"0", Value("DEFAULT")}}));
    CHECK_EQ(traverse_obj(d, TravKey::dict_key({{Value(0), P({S("dict")})}})), obj({}));
    CHECK_EQ(traverse_obj(d, TravKey::dict_key({{Value(0), P({TravKey::dict_key({{Value(0), P({S("fail")})}})})}})),
             obj({}));
    CHECK_EQ(traverse_obj(Value(), TravKey::dict_key({{Value(0), P({S("fail")})}})), obj({}));
    CHECK_EQ(traverse_obj(d, TravKey::dict_key({{Value(0), P({S("dict"), E()})}})), obj({}));
}

static void test_default() {
    Value d = obj({{"None", Value()}, {"int", Value(0)}, {"list", arr({})}});
    CHECK(traverse_obj(d, P({S("fail")})).is_null());
    TraverseOptions o1;
    o1.default_value = Value("DEFAULT");
    CHECK_EQ(traverse_obj(d, {P({S("fail")}), P({S("fail")})}, o1), Value("DEFAULT"));
    CHECK_EQ(traverse_obj(d, {P({S("None")}), P({S("int")})}), Value(0));
    CHECK_EQ(traverse_obj(d, P({S("fail")}), o1), Value("DEFAULT"));
    CHECK_EQ(traverse_obj(d, P({S("None")}), o1), Value("DEFAULT"));
    CHECK(traverse_obj(d, P({S("list"), I(10)})).is_null());
    CHECK_EQ(traverse_obj(d, P({E(), S("fail")}), o1), Value("DEFAULT"));
    TraverseOptions o2;
    o2.default_value = Value();
    CHECK(traverse_obj(d, P({E(), S("fail")}), o2).is_null());
    CHECK_EQ(traverse_obj(d, P({E(), S("fail")})), arr({}));
    CHECK_EQ(traverse_obj(d, P({S("list"), E()})), arr({}));
    CHECK_EQ(traverse_obj(Value(), P({E()})), arr({}));
    CHECK_EQ(traverse_obj(obj({{"0", Value()}}), P({I(0), E()})), arr({}));
}

static void test_branching_paths() {
    std::vector<TravPath> paths = {
        P({S("fail"), E()}),
        P({E(), S("fail")}),
    };
    // 100x ('fail',) + (...,) and the reverse.
    TravPath long1, long2;
    for (int i = 0; i < 100; ++i) long1.push_back(S("fail"));
    long1.push_back(E());
    long2.push_back(E());
    for (int i = 0; i < 100; ++i) long2.push_back(S("fail"));
    paths.push_back(long1);
    paths.push_back(long2);
    for (auto& path : paths) {
        CHECK_EQ(traverse_obj(obj({}), path), arr({}));
        CHECK_EQ(traverse_obj(obj({}), {P({S("fail")}), path}), arr({}));
        CHECK_EQ(traverse_obj(obj({{"0", Value("x")}}), {P({I(0)}), path}), Value("x"));
        CHECK_EQ(traverse_obj(obj({{"0", Value("x")}}), {path, P({I(0)})}), Value("x"));
        CHECK(traverse_obj(obj({}), {path, P({S("fail")})}).is_null());
    }
}

static void test_expected_type() {
    Value d = obj({{"str", Value("str")}, {"int", Value(0)}});
    TraverseOptions o;
    o.expected_type_name = "str";
    CHECK_EQ(traverse_obj(d, P({S("str")}), o), Value("str"));
    o.expected_type_name = "int";
    CHECK(traverse_obj(d, P({S("str")}), o).is_null());
    TraverseOptions o3;
    o3.expected_type_fn = [](const Value& v) -> std::optional<Value> {
        if (!v.is_number()) return std::nullopt;
        return Value(std::to_string((long long)v.as_number()));
    };
    CHECK_EQ(traverse_obj(d, P({S("int")}), o3), Value("0"));
    TraverseOptions o4;
    o4.expected_type_fn = [](const Value&) -> std::optional<Value> {
        throw std::runtime_error("boom");
    };
    CHECK(traverse_obj(d, P({S("str")}), o4).is_null());
    TraverseOptions o5;
    o5.expected_type_name = "str";
    CHECK_EQ(traverse_obj(d, P({E()}), o5), arr({Value("str")}));
    Value td = test_data();
    CHECK_EQ(traverse_obj(td, TravKey::dict_key({{Value(0), P({I(100)})}, {Value(1), P({TravKey::double_key(1.2)})}}), o),
             obj({{"0", Value(100)}}));
    TraverseOptions o6;
    o6.expected_type_fn = [](const Value& v) -> std::optional<Value> {
        auto r = str_or_none(v);  // no default: None is dropped from the dict
        return r ? std::optional<Value>(Value(*r)) : std::nullopt;
    };
    CHECK_EQ(traverse_obj(td, TravKey::dict_key({{Value(0), P({I(100)})},
                                                {Value(1), P({TravKey::double_key(1.2)})},
                                                {Value(2), P({S("None")})}}),
                         o6),
             obj({{"0", Value("100")}, {"1", Value("1.2")}}));
    CHECK_EQ(traverse_obj(td, P({TravKey::dict_key({{Value(0), P({TravKey::double_key(1.2)})}}),
                                 I(0),
                                 TravKey::transform([](const Value& v) -> std::optional<Value> {
                                     auto r = int_or_none(v);
                                     return r ? std::optional<Value>(Value(*r)) : std::nullopt;
                                 })}),
                         [&] { TraverseOptions oo; oo.expected_type_name = "int"; return oo; }()),
             Value(1));
    TravKey inner_dict = TravKey::dict_key({{Value(0), P({I(100)})}, {Value(1), P({S("str")})}});
    CHECK_EQ(traverse_obj(td, TravKey::dict_key({{Value(0), P({inner_dict})}}), o),
             obj({{"0", obj({{"0", Value(100)}})}}));
    CHECK_EQ(traverse_obj(obj({{"1", obj({{"3", Value(4)}})}}),
                         P({TravKey::branch({P({I(1)}), P({I(2)})}), I(3)}),
                         [&] { TraverseOptions oo; oo.expected_type_name = "int"; return oo; }()),
             arr({Value(4)}));
    CHECK_EQ(traverse_obj(td, P({S("data"), E()}),
                         [&] { TraverseOptions oo; oo.expected_type_name = "int"; return oo; }()),
             arr({}));
}

static void test_get_all() {
    Value d = obj({{"key", arr({Value(0), Value(1), Value(2)})}});
    TraverseOptions o;
    o.get_all = false;
    CHECK_EQ(traverse_obj(d, P({S("key"), E()}), o), Value(0));
    CHECK_EQ(traverse_obj(d, P({E()}), o), arr({Value(0), Value(1), Value(2)}));
}

static void test_casesense() {
    Value inner2 = obj({{"KeY", Value("value2")}});
    Value mid = obj({{"KeY", Value("value1")}, {"0", inner2}});
    Value d = obj({{"KeY", Value("value0")}, {"0", mid}});
    CHECK(traverse_obj(d, P({S("key")})).is_null());
    TraverseOptions o;
    o.casesense = false;
    CHECK_EQ(traverse_obj(d, P({S("keY")}), o), Value("value0"));
    CHECK_EQ(traverse_obj(d, P({I(0), TravKey::branch({P({S("keY")})})}), o), arr({Value("value1")}));
    CHECK_EQ(traverse_obj(d, P({I(0), TravKey::branch({P({I(0), S("keY")})})}), o),
             arr({Value("value2")}));
}

static void test_traverse_string() {
    Value d = obj({{"str", Value("str")}, {"1.2", Value(1.2)}});
    CHECK(traverse_obj(d, P({S("str"), I(0)})).is_null());
    TraverseOptions o;
    o.traverse_string = true;
    CHECK_EQ(traverse_obj(d, P({S("str"), I(0)}), o), Value("s"));
    CHECK_EQ(traverse_obj(d, P({TravKey::double_key(1.2), I(1)}), o), Value("."));
    CHECK_EQ(traverse_obj(d, P({S("str"), E()}), o), Value("str"));
    CHECK_EQ(traverse_obj(d, P({S("str"), TravKey::slice_key(0, std::nullopt, 2)}), o), Value("sr"));
    auto f = TravKey::func_key([](const Value& k, const Value& v) {
        return (k.is_number() && k.as_number() != 0) ||
               (v.is_string() && v.as_string() == "s");
    });
    CHECK_EQ(traverse_obj(d, P({S("str"), f}), o), Value("str"));
    CHECK_EQ(traverse_obj(d, P({S("str"), TravKey::branch({P({I(0)}), P({I(2)})})}), o),
             arr({Value("s"), Value("r")}));
    CHECK_EQ(traverse_obj(obj({}), P({I(0), E()}), o), arr({}));
    CHECK_EQ(traverse_obj(obj({}), P({I(0), TravKey::func_key([](const Value&, const Value&) { return true; })}), o),
             arr({}));
    CHECK_EQ(traverse_obj(obj({}), P({I(0), TravKey::slice_key(std::nullopt, 1)}), o), arr({}));
    // Int/slice keys on None with traverse_string give nothing (Python
    // never does str(None)[key]); without traverse_string the same.
    CHECK(traverse_obj(Value(), P({I(0)}), o).is_null());
    CHECK(traverse_obj(Value(), P({I(0)})).is_null());
    CHECK_EQ(traverse_obj(Value(), P({TravKey::slice_key(0, 1)}), o), arr({}));
    CHECK(traverse_obj(Value(), P({S("x")}), o).is_null());
}

static void test_unbranching() {
    Value d = test_data();
    auto allk = TravKey::all_key();
    auto anyk = TravKey::any_key();
    CHECK_EQ(traverse_obj(d, P({TravKey::branch({P({I(100)}), P({TravKey::double_key(1.2)})}), allk})),
             arr({Value(100), Value(1.2)}));
    CHECK_EQ(traverse_obj(d, P({TravKey::branch({P({I(100)}), P({TravKey::double_key(1.2)})}), anyk})),
             Value(100));
    CHECK_EQ(traverse_obj(d, P({I(100), allk})), arr({Value(100)}));
    CHECK_EQ(traverse_obj(d, P({I(100), anyk})), Value(100));
    CHECK_EQ(traverse_obj(d, P({TravKey::branch({P({S("dict")}), P({S("None")}), P({I(100)})}), allk})),
             arr({Value(100)}));
    CHECK_EQ(traverse_obj(d, P({TravKey::branch({P({S("dict")}), P({S("None")}), P({I(100)})}), anyk})),
             Value(100));
    TravKey dict_all = TravKey::dict_key({
        {Value("all"), P({TravKey::branch({P({S("dict")}), P({S("None")}), P({I(100)}), P({TravKey::double_key(1.2)})}), allk})},
        {Value("any"), P({TravKey::branch({P({S("dict")}), P({S("None")}), P({I(100)}), P({TravKey::double_key(1.2)})}), anyk})},
    });
    CHECK_EQ(traverse_obj(d, dict_all),
             obj({{"all", arr({Value(100), Value(1.2)})}, {"any", Value(100)}}));
    TraverseOptions o;
    o.get_all = false;
    CHECK_EQ(traverse_obj(d, dict_all, o),
             obj({{"all", arr({Value(100), Value(1.2)})}, {"any", Value(100)}}));
    CHECK(traverse_obj(d, P({TravKey::branch({P({S("dict")}), P({S("None")}), P({I(100)}), P({TravKey::double_key(1.2)})}),
                              allk, TravKey::types({"float"})}))
        .is_null());
    CHECK(traverse_obj(d, P({TravKey::branch({P({S("dict")}), P({S("None")}), P({I(100)}), P({TravKey::double_key(1.2)})}),
                              anyk, TravKey::types({"float"})}))
        .is_null());
    CHECK_EQ(traverse_obj(d, P({TravKey::branch({P({S("dict")}), P({S("None")}), P({I(100)}), P({TravKey::double_key(1.2)})}),
                                allk, E(), TravKey::types({"float"})})),
             arr({Value(1.2)}));
    CHECK_EQ(traverse_obj(d, P({TravKey::branch({P({S("dict")}), P({S("None")}), P({S("urls")}), P({S("data")})}),
                                anyk, E(), S("index")})),
             arr({Value(0), Value(1)}));
}

static void test_filter() {
    Value data = arr({Value(), Value(false), Value(true), Value(0), Value(1), Value(0.0), Value(1.1),
                      Value(""), Value("str"), obj({}), obj({{"0", Value(0)}}), arr({}), arr({Value(1)})});
    CHECK_EQ(traverse_obj(data, P({E(), TravKey::filter_key()})),
             arr({Value(true), Value(1), Value(1.1), Value("str"), obj({{"0", Value(0)}}), arr({Value(1)})}));
}

static void test_require() {
    Value d = test_data();
    CHECK_THROWS(traverse_obj(d, P({S("None"), TravKey::transform(make_require("value"))})));
    CHECK_EQ(traverse_obj(d, P({S("str"), TravKey::transform(make_require("value"))})), Value("str"));
    CHECK_EQ(make_value(Value("x"))(Value()), Value("x"));
}

static void test_subs_list_to_dict() {
    auto subs_fn = [](const Value& v) { return subs_list_to_dict_fn()(v); };
    (void)subs_fn;
    Value subs1 = arr({
        obj({{"name", Value("de")}, {"url", Value("https://example.com/subs/de.vtt")}}),
        obj({{"name", Value("en")}, {"url", Value("https://example.com/subs/en1.ass")}}),
        obj({{"name", Value("en")}, {"url", Value("https://example.com/subs/en2.ass")}}),
    });
    auto dict_path = [](const std::string& id_key, const std::string& url_key) {
        return TravKey::dict_key({{Value("id"), P({S(id_key)})}, {Value("url"), P({S(url_key)})}});
    };
    CHECK_EQ(traverse_obj(subs1, P({E(), dict_path("name", "url"), TravKey::all_key(),
                                    TravKey::transform(subs_list_to_dict_fn())})),
             obj({{"de", arr({obj({{"url", Value("https://example.com/subs/de.vtt")}})})},
                  {"en", arr({obj({{"url", Value("https://example.com/subs/en1.ass")}}),
                              obj({{"url", Value("https://example.com/subs/en2.ass")}})})}}));
    // Case 2 (Python test): subs with mandatory items missing are filtered.
    // The dict path renames 'name' -> 'id' first; subs_list_to_dict pops 'id'.
    Value subs2 = arr({
        obj({{"name", Value("de")}, {"url", Value("https://example.com/subs/de.ass")}}),
        obj({{"name", Value("de")}}),
        obj({{"name", Value("en")}, {"content", Value("content")}}),
        obj({{"url", Value("https://example.com/subs/en")}}),
    });
    CHECK_EQ(traverse_obj(subs2, P({E(), TravKey::dict_key(
        {{Value("id"), P({S("name")})},
         {Value("data"), P({S("content")})},
         {Value("url"), P({S("url")})}}),
        TravKey::all_key(),
        TravKey::transform(subs_list_to_dict_fn(std::nullopt, std::nullopt))})),
             obj({{"de", arr({obj({{"url", Value("https://example.com/subs/de.ass")}})})},
                  {"en", arr({obj({{"data", Value("content")}})})}}));
    // ext default fills missing ext; quality sorts.
    Value subs3 = arr({
        obj({{"name", Value("en")}, {"url", Value("https://example.com/subs/en2")}, {"prio", Value(true)}}),
        obj({{"name", Value("en")}, {"url", Value("https://example.com/subs/en1")}, {"prio", Value(false)}}),
    });
    Value r3 = traverse_obj(subs3, P({E(), TravKey::dict_key(
        {{Value("id"), P({S("name")})},
         {Value("quality"), P({S("prio"), TravKey::transform([](const Value& v) -> std::optional<Value> {
             return Value(v.is_bool() && v.as_bool() ? 1 : 0); })})},
         {Value("url"), P({S("url")})}}),
        TravKey::all_key(), TravKey::transform(subs_list_to_dict_fn(std::string("und"), std::string("ext")))}));
    CHECK_EQ(r3, obj({{"en", arr({obj({{"url", Value("https://example.com/subs/en1")}, {"ext", Value("ext")}}),
                                  obj({{"url", Value("https://example.com/subs/en2")}, {"ext", Value("ext")}})})}}));
    // Case 8 (Python test): empty id/ext fall back to defaults.
    Value subs4 = arr({obj({{"name", Value("")}, {"ext", Value("")}, {"url", Value("https://example.com/subs/en")}}),
    });
    CHECK_EQ(traverse_obj(subs4, P({E(), TravKey::dict_key(
        {{Value("id"), P({S("name")})},
         {Value("ext"), P({S("ext")})},
         {Value("url"), P({S("url")})}}),
        TravKey::all_key(),
        TravKey::transform(subs_list_to_dict_fn(std::string("en"), std::string("vtt")))})),
             obj({{"en", arr({obj({{"ext", Value("vtt")}, {"url", Value("https://example.com/subs/en")}})})}}));
}

static void test_trim_unpack() {
    CHECK_EQ(trim_str(std::string("ab")).apply("abc"), "c");
    CHECK_EQ(trim_str(std::nullopt, std::string("bc")).apply("abc"), "a");
    CHECK_EQ(trim_str(std::string("a"), std::string("c")).apply("abc"), "b");
    CHECK_EQ(trim_str(std::string("ab"), std::string("c")).apply("abc"), "");
    CHECK_EQ(trim_str(std::string("a"), std::string("bc")).apply("abc"), "");
    CHECK_EQ(trim_str(std::string("ab"), std::string("bc")).apply("abc"), "");
    CHECK_EQ(trim_str(std::string("abc"), std::string("abc")).apply("abc"), "");
    CHECK_EQ(trim_str(std::string(""), std::string("")).apply("abc"), "abc");
    CHECK(!trim_str(std::string("a"))(Value()).has_value());
    auto join_fn = [](const std::vector<Value>& items) {
        std::string out;
        for (size_t i = 0; i < items.size(); ++i) {
            if (i) out += "-";
            out += items[i].is_number() ? std::to_string((long long)items[i].as_number())
                                        : items[i].as_string();
        }
        return Value(out);
    };
    CHECK_EQ(unpack_fn(join_fn)(arr({Value(1), Value(2), Value(3)})), Value("1-2-3"));
    CHECK_THROWS(unpack_fn(join_fn)(Value()));
}

static void test_find_element() {
    const std::string html = "<html><body>\n    <div class=\"a\">1</div>\n"
        "    <div class=\"a\" id=\"x\" custom=\"z\">2</div>\n"
        "    <div class=\"b\" data-id=\"y\" custom=\"z\">3</div>\n"
        "    <p class=\"a\">4</p>\n"
        "    <p id=\"d\" custom=\"e\">5</p>\n</body></html>";
    auto call = [&](const std::function<std::optional<Value>(const Value&)>& f) {
        return f(Value(html));
    };
    CHECK_THROWS(call(find_element(std::nullopt, std::nullopt, std::nullopt,
                                   std::string("data-id"), std::nullopt)));
    CHECK_THROWS(call(find_element(std::nullopt, std::nullopt, std::nullopt,
                                   std::nullopt, std::string("y"))));
    CHECK_THROWS(call(find_element(std::nullopt, std::nullopt, std::string("a"),
                                   std::string("data-id"), std::string("y"))));
    CHECK_EQ(call(find_element(std::nullopt, std::nullopt, std::string("a"),
                               std::nullopt, std::nullopt)).value_or(Value("?")), Value("1"));
    CHECK_EQ(call(find_element(std::nullopt, std::nullopt, std::string("a"),
                               std::nullopt, std::nullopt, true)).value_or(Value("?")),
             Value("<div class=\"a\">1</div>"));
    CHECK_EQ(call(find_element(std::nullopt, std::string("x"), std::nullopt,
                               std::nullopt, std::nullopt)).value_or(Value("?")), Value("2"));
    CHECK(!call(find_element(std::nullopt, std::string("[ex]"), std::nullopt,
                             std::nullopt, std::nullopt)).has_value());
    CHECK_EQ(call(find_element(std::nullopt, std::string("[ex]"), std::nullopt,
                               std::nullopt, std::nullopt, false, true)).value_or(Value("?")), Value("2"));
    CHECK_EQ(call(find_element(std::nullopt, std::string("x"), std::nullopt,
                               std::nullopt, std::nullopt, true)).value_or(Value("?")),
             Value("<div class=\"a\" id=\"x\" custom=\"z\">2</div>"));
    CHECK_EQ(call(find_element(std::nullopt, std::nullopt, std::nullopt,
                               std::string("data-id"), std::string("y"))).value_or(Value("?")), Value("3"));
    CHECK(!call(find_element(std::nullopt, std::nullopt, std::nullopt,
                             std::string("data-id"), std::string("y(?:es)?"))).has_value());
    CHECK_EQ(call(find_element(std::nullopt, std::nullopt, std::nullopt,
                               std::string("data-id"), std::string("y(?:es)?"), false, true)).value_or(Value("?")),
             Value("3"));
    CHECK_EQ(call(find_element(std::nullopt, std::nullopt, std::nullopt,
                               std::string("data-id"), std::string("y"), true)).value_or(Value("?")),
             Value("<div class=\"b\" data-id=\"y\" custom=\"z\">3</div>"));
    CHECK_EQ(call(find_elements(std::nullopt, std::string("a"), std::nullopt,
                                std::nullopt)).value_or(Value()),
             arr({Value("1"), Value("2"), Value("4")}));
    CHECK_EQ(call(find_elements(std::nullopt, std::string("a"), std::nullopt,
                                std::nullopt, true)).value_or(Value()),
             arr({Value("<div class=\"a\">1</div>"), Value("<div class=\"a\" id=\"x\" custom=\"z\">2</div>"),
                  Value("<p class=\"a\">4</p>")}));
    CHECK_EQ(call(find_elements(std::nullopt, std::nullopt, std::string("custom"),
                                std::string("z"))).value_or(Value()),
             arr({Value("2"), Value("3")}));
    CHECK_EQ(call(find_elements(std::nullopt, std::nullopt, std::string("custom"),
                                std::string("[ez]"))).value_or(Value()),
             arr({}));
    CHECK_EQ(call(find_elements(std::nullopt, std::nullopt, std::string("custom"),
                                std::string("[ez]"), false, true)).value_or(Value()),
             arr({Value("2"), Value("3"), Value("5")}));
}

static void test_dict_get() {
    Value d = obj({{"none", Value()}, {"false", Value(false)}, {"zero", Value(0)},
                   {"empty_string", Value("")}, {"empty_list", arr({})}, {"a", Value(42)}});
    CHECK_EQ(dict_get(d, {Value("a")}), Value(42));
    CHECK(dict_get(d, {Value("b")}).is_null());
    CHECK_EQ(dict_get(d, {Value("b")}, Value(42)), Value(42));
    CHECK_EQ(dict_get(d, {Value("a")}), Value(42));
    CHECK_EQ(dict_get(d, {Value("b"), Value("a")}), Value(42));
    CHECK_EQ(dict_get(d, {Value("b"), Value("c"), Value("a"), Value("d")}), Value(42));
    CHECK(dict_get(d, {Value("b"), Value("c")}).is_null());
    CHECK_EQ(dict_get(d, {Value("b"), Value("c")}, Value(42)), Value(42));
    for (auto& key : {"none", "false", "zero", "empty_string", "empty_list"}) {
        CHECK(dict_get(d, {Value("b"), Value("c"), Value(key)}).is_null());
    }
    CHECK_EQ(dict_get(d, {Value("b"), Value("c"), Value("zero")}, Value(), false), Value(0));
    CHECK_EQ(dict_get(d, {Value("b"), Value("c"), Value("false")}, Value(), false), Value(false));
    CHECK_EQ(dict_get(d, {Value("b"), Value("c"), Value("empty_string")}, Value(), false), Value(""));
}

static void test_get_first() {
    Value d = test_data();
    // Python: get_first prepends `...` to each path, so top-level keys are
    // NOT found (verified against real Python: both calls return None).
    CHECK(get_first(d, {P({S("urls"), I(0), S("url")}), P({S("str")})}).is_null());
    CHECK(get_first(d, {P({S("fail")}), P({S("str")})}).is_null());
    // A key one level down is found; a key in list elements is found too.
    CHECK_EQ(get_first(obj({{"x", obj({{"a", Value(1)}})}}), {P({S("a")})}), Value(1));
    CHECK_EQ(get_first(arr({obj({{"a", Value(1)}}), obj({{"a", Value(2)}})}), {P({S("a")})}),
             Value(1));
}

int main() {
    test_base();
    test_ellipsis();
    test_function();
    test_set();
    test_slice();
    test_alternatives();
    test_branching_nesting();
    test_dict();
    test_default();
    test_branching_paths();
    test_expected_type();
    test_get_all();
    test_casesense();
    test_traverse_string();
    test_unbranching();
    test_filter();
    test_require();
    test_subs_list_to_dict();
    test_trim_unpack();
    test_find_element();
    test_dict_get();
    test_get_first();
    return test_finish("traversal");
}
