// Port of test/test_jsinterp.py (minus the 3 skipped tests: comments,
// replace, packed). NaN is checked with isnan; Undefined via is_undefined.
#include "test_common.hpp"
#include "jsinterp.hpp"
#include <cmath>
#include <limits>
using namespace ytdlp;

static JSValue call(const std::string& code, const std::string& func = "f",
                    const std::vector<JSValue>& args = {}) {
    JSInterpreter jsi(code);
    return jsi.call_function(func, args);
}
static bool is_nan(const JSValue& v) { return v.is_number() && std::isnan(v.num_); }
static bool js_eq(const JSValue& a, const JSValue& b) { return a.equals(b); }
static JSValue num(double d) { return JSValue::number(d, d == std::trunc(d)); }
static JSValue arr(std::vector<JSValue> v) { return JSValue::array(std::move(v)); }
static JSValue str(const std::string& s) { return JSValue::string(s); }

int main() {
    // basic
    {
        JSInterpreter jsi("function f(){;}");
        CHECK(jsi.extract_function("f")->repr == "F<f>");
        CHECK(call("function f(){;}").is_null());
        CHECK_EQ(call("function f(){return 42;}").num_, 42);
        CHECK(call("function f(){42}").is_null());
        CHECK_EQ(call("var f = function(){return 42;}").num_, 42);
    }
    // arithmetic
    CHECK_EQ(call("function f(){return 42 + 7;}").num_, 49);
    CHECK(is_nan(call("function f(){return 42 + undefined;}")));
    CHECK_EQ(call("function f(){return 42 + null;}").num_, 42);
    CHECK_EQ(call("function f(){return 42 - 7;}").num_, 35);
    CHECK(is_nan(call("function f(){return 42 - undefined;}")));
    CHECK_EQ(call("function f(){return 42 * 7;}").num_, 294);
    CHECK_EQ(call("function f(){return 42 * null;}").num_, 0);
    {
        JSInterpreter jsi("function f(a, b){return a / b;}");
        CHECK(is_nan(jsi.call_function("f", {num(0), num(0)})));
        CHECK(is_nan(jsi.call_function("f", {JSValue::undefined(), num(1)})));
        CHECK_EQ(jsi.call_function("f", {num(2), num(0)}).num_, std::numeric_limits<double>::infinity());
        CHECK_EQ(jsi.call_function("f", {num(0), num(3)}).num_, 0);
    }
    CHECK_EQ(call("function f(){return 42 % 7;}").num_, 0);
    CHECK(is_nan(call("function f(){return 42 % 0;}")));
    CHECK_EQ(call("function f(){return 42 ** 2;}").num_, 1764);
    CHECK(is_nan(call("function f(){return 42 ** undefined;}")));
    CHECK_EQ(call("function f(){return 42 ** null;}").num_, 1);
    CHECK(is_nan(call("function f(){return undefined ** 42;}")));
    CHECK_EQ(call("function f(a){return 2*a+1;}", "f", {num(3)}).num_, 7);
    CHECK(call("function f(){return; y()}").is_null());
    CHECK_EQ(call("function f (a) { return 2 * a + 1 ; }", "f", {num(3)}).num_, 7);
    CHECK_EQ(call("function f () { x =  2  ; return x; }").num_, 2);
    CHECK_EQ(call("function $_xY1 ($_axY1) { var $_axY2 = $_axY1 + 1; return $_axY2; }", "$_xY1", {num(20)}).num_, 21);
    // operators
    CHECK_EQ(call("function f(){return 1 << 5;}").num_, 32);
    CHECK_EQ(call("function f(){return 2 ** 5}").num_, 32);
    CHECK_EQ(call("function f(){return 19 & 21;}").num_, 17);
    CHECK_EQ(call("function f(){return 11 >> 2;}").num_, 2);
    CHECK_EQ(call("function f(){return []? 2+3: 4;}").num_, 5);
    CHECK(call("function f(){return 1 == 2}").is_bool() && !call("function f(){return 1 == 2}").bool_);
    CHECK_EQ(call("function f(){return 0 && 1 || 2;}").num_, 2);
    CHECK_EQ(call("function f(){return 0 ?? 42;}").num_, 0);
    CHECK(!call("function f(){return \"life, the universe and everything\" < 42;}").bool_);
    CHECK_EQ(call("function f(){return 0  - 7 * - 6;}").num_, 42);
    CHECK_EQ(call("function f(){return true << \"5\";}").num_, 32);
    CHECK_EQ(call("function f(){return true << true;}").num_, 2);
    CHECK_EQ(call("function f(){return \"19\" & \"21.9\";}").num_, 17);
    CHECK_EQ(call("function f(){return \"19\" & false;}").num_, 0);
    CHECK_EQ(call("function f(){return \"11.0\" >> \"2.1\";}").num_, 2);
    CHECK_EQ(call("function f(){return 5 ^ 9;}").num_, 12);
    CHECK_EQ(call("function f(){return 0.0 << NaN}").num_, 0);
    CHECK_EQ(call("function f(){return null << undefined}").num_, 0);
    CHECK_EQ(call("function f(){return -12616 ^ 5041}").num_, -8951);
    CHECK_EQ(call("function f(){return 21 << 4294967297}").num_, 42);
    // string concat
    CHECK_EQ(call("function f(){return \"a\" + \"b\";}").str_, "ab");
    CHECK_EQ(call("function f(){let x = \"a\"; x += \"b\"; return x;}").str_, "ab");
    CHECK_EQ(call("function f(){return \"a\" + 1;}").str_, "a1");
    CHECK_EQ(call("function f(){return 2 + \"b\";}").str_, "2b");
    CHECK_EQ(call("function f(){let x = 2; x += \"b\"; return x;}").str_, "2b");
    // arrays / parens / quotes / assignments
    CHECK(js_eq(call("function f(){var x = [1,2,3]; x[0] = 4; x[0] = 5; x[2.0] = 7; return x;}"),
                arr({num(5), num(2), num(7)})));
    CHECK_EQ(call("function f(){return (1) + (2) * ((( (( (((((3)))))) )) ));;}").num_, 7);
    CHECK_EQ(call("function f(){return (1 + 2) * 3;}").num_, 9);
    CHECK_EQ(call("function f(){return \"a\\\"\\\\(\"}").str_, "a\"\\(");
    CHECK_EQ(call("function f(){var x = 20; x = 30 + 1; return x;}").num_, 31);
    CHECK_EQ(call("function f(){var x = 20; x += 30 + 1; return x;}").num_, 51);
    CHECK_EQ(call("function f(){var x = 20; x -= 30 + 1; return x;}").num_, -11);
    CHECK(js_eq(call("function f(){var x = 2; var y = [\"a\", \"b\"]; y[x%y[\"length\"]]=\"z\"; return y}"),
                arr({str("z"), str("b")})));
    CHECK(js_eq(call("function f() { var a = [10, 20, 30, 40, 50]; var b = 6; a[0]=a[b%a.length]; return a; }"),
                arr({num(20), num(20), num(30), num(40), num(50)})));
    CHECK(is_nan(call("function f() { return NaN }")));
    // date
    CHECK_EQ(call("function f() { return new Date(\"Wednesday 31 December 1969 18:01:26 MDT\") - 0; }").num_, 86000);
    {
        JSInterpreter jsi("function f(dt) { return new Date(dt) - 0; }");
        CHECK_EQ(jsi.call_function("f", {str("Wednesday 31 December 1969 18:01:26 MDT")}).num_, 86000);
        CHECK_EQ(jsi.call_function("f", {str("12/31/1969 18:01:26 MDT")}).num_, 86000);
        CHECK_EQ(jsi.call_function("f", {str("1 January 1970 00:00:00 UTC")}).num_, 0);
    }
    // call / if / for / switch / try
    {
        JSInterpreter jsi("function x() { return 2; } function y(a) { return x() + (a?a:0); } function z() { return y(3); }");
        CHECK_EQ(jsi.call_function("z").num_, 5);
        CHECK_EQ(jsi.call_function("y").num_, 2);
    }
    CHECK_EQ(call("function f() { let a = 9; if (0==0) {a++} return a }").num_, 10);
    CHECK_EQ(call("function f() { if (0==0) {return 10} }").num_, 10);
    CHECK_EQ(call("function f() { if (0!=0) {return 1} else {return 10} }").num_, 10);
    CHECK_EQ(call("function f() { a=0; for (i=0; i-10; i++) {a++} return a }").num_, 10);
    {
        JSInterpreter jsi("function f(x) { switch(x){ case 1:x+=1; case 2:x+=2; case 3:x+=3;break; case 4:x+=4; default:x=0; } return x }");
        CHECK_EQ(jsi.call_function("f", {num(1)}).num_, 7);
        CHECK_EQ(jsi.call_function("f", {num(3)}).num_, 6);
        CHECK_EQ(jsi.call_function("f", {num(5)}).num_, 0);
    }
    {
        JSInterpreter jsi("function f(x) { switch(x){ case 2: x+=2; default: x-=1; case 5: case 6: x+=6; case 0: break; case 1: x+=1; } return x }");
        CHECK_EQ(jsi.call_function("f", {num(1)}).num_, 2);
        CHECK_EQ(jsi.call_function("f", {num(5)}).num_, 11);
        CHECK_EQ(jsi.call_function("f", {num(9)}).num_, 14);
    }
    CHECK_EQ(call("function f() { try{return 10} catch(e){return 5} }").num_, 10);
    CHECK_EQ(call("function f() { try{throw 10} catch(e){return 5} }").num_, 5);
    CHECK_EQ(call("function f() { try{throw 10} finally {return 42} }").num_, 42);
    CHECK_EQ(call("function f() { try{throw 10} catch(e){return 5} finally {return 42} }").num_, 42);
    CHECK_EQ(call("function f() {try { try{throw 10} finally {throw 42} } catch(e){return 5} }").num_, 5);
    CHECK_EQ(call("function f() { a=0; for (i=0; i-10; i++) { continue; a++ } return a }").num_, 0);
    CHECK_EQ(call("function f() { a=0; for (i=0; i-10; i++) { break; a++ } return a }").num_, 0);
    CHECK_EQ(call("function f() { for (i=0; i-10; i++) { try { if (i == 5) throw i} catch {return 10} finally {break} }; return 42 }").num_, 42);
    CHECK(js_eq(call("function f() { return [1, 2, \"asdf\", [5, 6, 7]][3] }"), arr({num(5), num(6), num(7)})));
    CHECK_EQ(call("function f() { a=5; a -= 1, a+=3; return a }").num_, 7);
    CHECK_EQ(call("function f() { a=5; return (a -= 1, a+=3, a); }").num_, 7);
    CHECK_EQ(call("function f() { return (l=[0,1,2,3], function(a, b){return a+b})((l[1], l[2]), l[3]) }").num_, 5);
    CHECK(call("function f() { return void 42; }").is_null());
    {
        JSInterpreter jsi("function f() { return [1, function(){return 1}][1] }");
        JSValue fn = jsi.call_function("f");
        CHECK(fn.is_function());
        CHECK_EQ(fn.fn_->call({}, {}, 100).num_, 1);
    }
    // null / undefined
    CHECK(call("function f() { return null; }").is_null());
    CHECK(js_eq(call("function f() { return [null > 0, null < 0, null == 0, null === 0]; }"),
                arr({JSValue::boolean(false), JSValue::boolean(false), JSValue::boolean(false), JSValue::boolean(false)})));
    CHECK(js_eq(call("function f() { return [null >= 0, null <= 0]; }"),
                arr({JSValue::boolean(true), JSValue::boolean(true)})));
    CHECK(call("function f() { return undefined === undefined; }").bool_);
    CHECK(call("function f() { return undefined; }").is_undefined());
    CHECK_EQ(call("function f() {return undefined ?? 42; }").num_, 42);
    CHECK(call("function f() { let v; return v; }").is_undefined());
    CHECK_EQ(call("function f() { let v; return v**0; }").num_, 1);
    {
        JSValue r = call("function f() { let v; return [v>42, v<=42, v&&42, 42&&v]; }");
        CHECK(r.is_array() && r.arr_->size() == 4);
        CHECK(!(*r.arr_)[0].bool_ && !(*r.arr_)[1].bool_);
        CHECK((*r.arr_)[2].is_undefined() && (*r.arr_)[3].is_undefined());
    }
    {
        JSValue r = call("function f() { return [ undefined === undefined, undefined == undefined, undefined == null, undefined < undefined, undefined > undefined, undefined === 0, undefined == 0, undefined < 0, undefined > 0, undefined >= 0, undefined <= 0, undefined > null, undefined < null, undefined === null ]; }");
        CHECK(r.is_array() && r.arr_->size() == 14);
        bool want[14] = {1,1,1,0,0,0,0,0,0,0,0,0,0,0};
        for (int i = 0; i < 14; ++i) CHECK((*r.arr_)[i].bool_ == want[i]);
    }
    {
        JSInterpreter jsi("function f() { let v; return [42+v, v+42, v**42, 42**v, 0**v]; }");
        JSValue r = jsi.call_function("f");
        CHECK(r.is_array());
        for (auto& e : *r.arr_) CHECK(is_nan(e));
    }
    // object / regex
    CHECK(js_eq(call("function f() { return {}; }"), JSValue::object({})));
    CHECK(js_eq(call("function f() { let a = {m1: 42, m2: 0 }; return [a[\"m1\"], a.m2]; }"), arr({num(42), num(0)})));
    CHECK(call("function f() { let a; return a?.qq; }").is_undefined());
    CHECK(call("function f() { let a = {m1: 42, m2: 0 }; return a?.qq; }").is_undefined());
    CHECK_EQ(call("function f() { let a = {\"1\": 123}; return a[1]; }").num_, 123);
    CHECK(call("function f() { let a=/,,[/,913,/](,)}/; }").is_null());
    CHECK_EQ(call("function f() { let a=/,,[/,913,/](,)}/; return a; }").str_, "/,,[/,913,/](,)}/0");
    // charCodeAt / bitwise overflow / negative
    {
        JSInterpreter jsi("function f(i){return \"test\".charCodeAt(i)}");
        CHECK_EQ(jsi.call_function("f", {num(0)}).num_, 116);
        CHECK_EQ(jsi.call_function("f", {num(1)}).num_, 101);
        CHECK_EQ(jsi.call_function("f", {num(3)}).num_, 116);
        CHECK(jsi.call_function("f", {num(4)}).is_null());
        CHECK_EQ(jsi.call_function("f", {str("not_a_number")}).num_, 116);
    }
    CHECK_EQ(call("function f(){return -524999584 << 5}").num_, 379882496);
    CHECK_EQ(call("function f(){return 1236566549 << 5}").num_, 915423904);
    CHECK_EQ(call("function f(){return null << 5}").num_, 0);
    CHECK_EQ(call("function f(){return undefined >> 5}").num_, 0);
    CHECK_EQ(call("function f(){return 42 << NaN}").num_, 42);
    CHECK_EQ(call("function f(){return 2    *    -2.0    ;}").num_, -4);
    CHECK_EQ(call("function f(){return 2    -    - -2    ;}").num_, 0);
    CHECK_EQ(call("function f(){return 2    -    - - -2  ;}").num_, 4);
    CHECK_EQ(call("function f(){return 2    -    + + - -2;}").num_, 0);
    CHECK_EQ(call("function f(){return 2    +    - + - -2;}").num_, 0);
    // join / split / slice / splice
    {
        std::vector<std::string> tests = {
            "function f(a, b){return a.join(b)}",
            "function f(a, b){return Array.prototype.join.call(a, b)}",
            "function f(a, b){return Array.prototype.join.apply(a, [b])}",
        };
        for (auto& t : tests) {
            JSInterpreter jsi(t);
            JSValue inp = arr({str("t"), str("e"), str("s"), str("t")});
            CHECK_EQ(jsi.call_function("f", {inp, str("")}).str_, "test");
            CHECK_EQ(jsi.call_function("f", {inp, str("-")}).str_, "t-e-s-t");
            CHECK_EQ(jsi.call_function("f", {arr({}), str("-")}).str_, "");
        }
    }
    {
        std::vector<std::string> tests = {
            "function f(a, b){return a.split(b)}",
            "function f(a, b){return a[\"split\"](b)}",
            "function f(a, b){let x = [\"split\"]; return a[x[0]](b)}",
            "function f(a, b){return String.prototype.split.call(a, b)}",
            "function f(a, b){return String.prototype.split.apply(a, [b])}",
        };
        for (auto& t : tests) {
            JSInterpreter jsi(t);
            CHECK(js_eq(jsi.call_function("f", {str("test"), str("")}), arr({str("t"), str("e"), str("s"), str("t")})));
            CHECK(js_eq(jsi.call_function("f", {str("t-e-s-t"), str("-")}), arr({str("t"), str("e"), str("s"), str("t")})));
            CHECK(js_eq(jsi.call_function("f", {str(""), str("-")}), arr({str("")})));
            CHECK(js_eq(jsi.call_function("f", {str(""), str("")}), arr({})));
        }
    }
    {
        auto sl = [&](const std::string& code) { return call(code); };
        CHECK(js_eq(sl("function f(){return [0, 1, 2, 3, 4, 5, 6, 7, 8].slice()}"), arr({num(0),num(1),num(2),num(3),num(4),num(5),num(6),num(7),num(8)})));
        CHECK(js_eq(sl("function f(){return [0, 1, 2, 3, 4, 5, 6, 7, 8].slice(5)}"), arr({num(5),num(6),num(7),num(8)})));
        CHECK(js_eq(sl("function f(){return [0, 1, 2, 3, 4, 5, 6, 7, 8].slice(99)}"), arr({})));
        CHECK(js_eq(sl("function f(){return [0, 1, 2, 3, 4, 5, 6, 7, 8].slice(-2)}"), arr({num(7),num(8)})));
        CHECK(js_eq(sl("function f(){return [0, 1, 2, 3, 4, 5, 6, 7, 8].slice(0, 0)}"), arr({})));
        CHECK(js_eq(sl("function f(){return [0, 1, 2, 3, 4, 5, 6, 7, 8].slice(1, -1)}"), arr({num(1),num(2),num(3),num(4),num(5),num(6),num(7)})));
        CHECK(js_eq(sl("function f(){return [0, 1, 2, 3, 4, 5, 6, 7, 8].slice(-3, -1)}"), arr({num(6),num(7)})));
        CHECK_EQ(sl("function f(){return \"012345678\".slice()}").str_, "012345678");
        CHECK_EQ(sl("function f(){return \"012345678\".slice(5)}").str_, "5678");
        CHECK_EQ(sl("function f(){return \"012345678\".slice(-2)}").str_, "78");
        CHECK_EQ(sl("function f(){return \"012345678\".slice(1, -1)}").str_, "1234567");
        CHECK_EQ(sl("function f(){return \"012345678\".slice(-3, -1)}").str_, "67");
    }
    CHECK(js_eq(call("function f(){var T = [\"0\", \"1\", \"2\"]; T[\"splice\"](2, 1, \"0\")[0]; return T }"),
                arr({str("0"), str("1"), str("0")})));
    // int_to_int32 / js_number_to_string
    for (auto& [inp, exp] : std::vector<std::pair<long long,long long>>{
            {0,0},{1,1},{-1,-1},{-8951,-8951},{2147483647,2147483647},{2147483648,-2147483648},
            {2147483649,-2147483647},{-2147483649,2147483647},{-2147483648,-2147483648},
            {-16799986688LL,379882496},{39570129568LL,915423904}}) {
        CHECK_EQ(int_to_int32(inp), (int)exp);
    }
    CHECK_EQ(js_number_to_string(0), "0");
    CHECK_EQ(js_number_to_string(std::nan("")), "NaN");
    CHECK_EQ(js_number_to_string(std::numeric_limits<double>::infinity()), "Infinity");
    CHECK_EQ(js_number_to_string(-std::numeric_limits<double>::infinity()), "-Infinity");
    CHECK_EQ(js_number_to_string(6, 2), "110");
    CHECK_EQ(js_number_to_string(254, 16), "fe");
    CHECK_EQ(js_number_to_string(-10, 2), "-1010");
    CHECK_EQ(js_number_to_string(-0xff, 2), "-11111111");
    CHECK_EQ(js_number_to_string(0.1 + 0.2, 16), "0.4cccccccccccd");
    CHECK_EQ(js_number_to_string(1234.1234, 10), "1234.1234");
    CHECK_EQ(js_number_to_string(std::pow(10, 21.5), 8), "526665530627250154000000");
    // extract_function / global stack / extract_object / incdec / scoping / undefined varnames
    {
        JSInterpreter jsi("function a(b) { return b + 1; }");
        auto func = jsi.extract_function("a");
        CHECK_EQ(func->call({num(2)}, {}, 100).num_, 3);
    }
    {
        JSInterpreter jsi("function c(d) { return d + e + f + g; }");
        LocalNameSpace::Scope s1 = {{"e", num(10)}};
        LocalNameSpace::Scope s2 = {{"f", num(100)}, {"g", num(1000)}};
        auto func = jsi.extract_function("c", {s1, s2});
        CHECK_EQ(func->call({num(1)}, {}, 100).num_, 1111);
    }
    {
        JSInterpreter jsi("var a={};a.xy={};var xy;var zxy={};xy={z:function(){return \"abc\"}};");
        JSValue obj = jsi.extract_object("xy");
        CHECK(obj.find("z") != nullptr);
    }
    CHECK_EQ(call("function f() { var x = 1; return ++x; }").num_, 2);
    CHECK_EQ(call("function f() { var x = 1; return x++; }").num_, 1);
    CHECK_EQ(call("function f() { var x = 1; x--; return x }").num_, 0);
    CHECK_EQ(call("function f() { var y; var x = 1; x++, --x, x--, x--, y=\"z\", \"abc\", x++; return --x }").num_, -1);
    CHECK_EQ(call("function f() { var a = \"test--\"; return a; }").str_, "test--");
    CHECK_EQ(call("function f() { var b = 1; var a = \"b--\"; return a; }").str_, "b--");
    CHECK_EQ(call(R"JS(function f() { var g = function() { var P = 2; return P; }; var P = 1; g(); return P; })JS").num_, 1);
    CHECK(js_eq(call(R"JS(function f() { var x = function() { for (var w = 1, M = []; w < 2; w++) switch (w) { case 1: M.push("a"); case 2: M.push("b"); } return M }; var w = "c"; var M = "d"; var y = x(); y.push(w); y.push(M); return y; })JS"),
                arr({str("a"), str("b"), str("c"), str("d")})));
    CHECK_EQ(call(R"JS(function f() { var P, Q; var z = 100; var g = function() { var P, Q; P = 2; Q = 15; z = 0; return P+Q; }; P = 1; Q = 10; var x = g(), y = 3; return P+Q+x+y+z; })JS").num_, 31);
    {
        JSInterpreter jsi("function f(){ var a; return [a, b]; }");
        JSValue r = jsi.call_function("f");
        CHECK(r.is_array() && (*r.arr_)[0].is_undefined() && (*r.arr_)[1].is_undefined());
        CHECK(jsi.undefined_varnames() == std::set<std::string>{"b"});
    }
    return test_finish("jsinterp");
}
