// JS interpreter port of yt_dlp/jsinterp.py (971 lines).
// Values are JSValue (Undefined is a distinct type, functions are
// shared callables, objects are ordered dicts, arrays are vectors).
// Numbers are doubles with an is_int flag so `2 + "b"` prints "2b"
// and `42.0` prints "42.0" the way Python's f-strings do.
#pragma once
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>
#include "utils_errors.hpp"

namespace ytdlp {

struct JSValue;
struct JSFunction {
    // (args, kwargs, allow_recursion) -> result. kwargs carry e.g. 'this'.
    std::function<JSValue(const std::vector<JSValue>&, const std::map<std::string, JSValue>&, int)> call;
    std::string repr;
};
struct JSValue {
    enum class Type { Undefined, Null, Bool, Number, String, Array, Object, Function, TypeTag };
    Type type = Type::Undefined;
    bool bool_ = false;
    double num_ = 0;
    bool is_int_ = false;
    std::string str_;
    std::shared_ptr<std::vector<JSValue>> arr_;
    std::shared_ptr<std::vector<std::pair<std::string, JSValue>>> obj_;
    std::shared_ptr<JSFunction> fn_;
    std::string tag_;  // for TypeTag: "String" / "Math" / "Array"

    JSValue() = default;
    static JSValue undefined() { return JSValue(); }
    static JSValue null() { JSValue v; v.type = Type::Null; return v; }
    static JSValue boolean(bool b) { JSValue v; v.type = Type::Bool; v.bool_ = b; return v; }
    static JSValue number(double d, bool is_int = false) { JSValue v; v.type = Type::Number; v.num_ = d; v.is_int_ = is_int; return v; }
    static JSValue integer(long long i) { return number((double)i, true); }
    static JSValue string(std::string s) { JSValue v; v.type = Type::String; v.str_ = std::move(s); return v; }
    static JSValue array(std::vector<JSValue> a) { JSValue v; v.type = Type::Array; v.arr_ = std::make_shared<std::vector<JSValue>>(std::move(a)); return v; }
    static JSValue object(std::vector<std::pair<std::string, JSValue>> o) { JSValue v; v.type = Type::Object; v.obj_ = std::make_shared<std::vector<std::pair<std::string, JSValue>>>(std::move(o)); return v; }
    static JSValue function(std::shared_ptr<JSFunction> f) { JSValue v; v.type = Type::Function; v.fn_ = std::move(f); return v; }
    static JSValue type_tag(const std::string& name) { JSValue v; v.type = Type::TypeTag; v.tag_ = name; return v; }

    bool is_undefined() const { return type == Type::Undefined; }
    bool is_null() const { return type == Type::Null; }
    bool is_bool() const { return type == Type::Bool; }
    bool is_number() const { return type == Type::Number; }
    bool is_string() const { return type == Type::String; }
    bool is_array() const { return type == Type::Array; }
    bool is_object() const { return type == Type::Object; }
    bool is_function() const { return type == Type::Function; }

    // Python truthiness for `a or 0` / bool(): None/False/0/''/[]/{} falsy.
    bool python_truthy() const;
    // Python str(v) (for '+' concat and comparisons).
    std::string js_str() const;
    // JSON dump (nullopt when it holds a function etc.).
    std::string dump_json() const;
    bool equals(const JSValue& o) const;  // Python == (numbers by value, arrays/objects deep)
    const JSValue* find(const std::string& key) const;
    JSValue* find(const std::string& key);
    void set(const std::string& key, JSValue v);
    size_t length() const;  // len() for string/array/object
};

int int_to_int32(long long n);
std::string js_number_to_string(double val, int radix = 10);
bool js_ternary(const JSValue& cndn);

struct JSBreak : ExtractorError { JSBreak() : ExtractorError("Invalid break") {} };
struct JSContinue : ExtractorError { JSContinue() : ExtractorError("Invalid continue") {} };
struct JSThrow : ExtractorError {
    JSValue error;
    explicit JSThrow(JSValue e) : ExtractorError("Uncaught exception"), error(std::move(e)) {}
};

// ChainMap of scopes: __setitem__ writes to the first scope that already
// has the key, else to maps[0].
class LocalNameSpace {
public:
    using Scope = std::map<std::string, JSValue>;
    using ScopePtr = std::shared_ptr<Scope>;
    std::vector<ScopePtr> maps;
    LocalNameSpace() = default;
    explicit LocalNameSpace(std::vector<ScopePtr> m) : maps(std::move(m)) {}
    LocalNameSpace new_child(ScopePtr child) const {
        std::vector<ScopePtr> m; m.push_back(child);
        for (auto& s : maps) m.push_back(s);
        return LocalNameSpace(m);
    }
    bool contains(const std::string& key) const;
    JSValue get(const std::string& key, const JSValue& def) const;
    JSValue get(const std::string& key) const;  // null when absent (ChainMap.get)
    JSValue get_local(const std::string& key) const;  // maps[0] only, else Undefined
    void set(const std::string& key, const JSValue& v);  // __setitem__
    void set_local(const std::string& key, const JSValue& v);
};

class JSInterpreter {
public:
    explicit JSInterpreter(std::string code, std::map<std::string, JSValue> objects = {});
    // Exception type (ExtractorError subclass, like Python's nested class).
    struct Exception : ExtractorError {
        Exception(const std::string& msg, const std::string& expr = "");
    };

    JSValue call_function(const std::string& funcname, const std::vector<JSValue>& args = {});
    std::shared_ptr<JSFunction> extract_function(const std::string& funcname);
    std::shared_ptr<JSFunction> extract_function(const std::string& funcname,
                                                 const std::vector<LocalNameSpace::Scope>& global_stack);
    std::pair<std::vector<std::string>, std::string> extract_function_code(const std::string& funcname);
    JSValue extract_object(const std::string& objname);
    JSValue extract_object(const std::string& objname, const std::vector<LocalNameSpace::ScopePtr>& global_stack);
    std::shared_ptr<JSFunction> extract_function_from_code(const std::vector<std::string>& argnames,
                                                            const std::string& code);
    std::shared_ptr<JSFunction> extract_function_from_code(const std::vector<std::string>& argnames,
                                                            const std::string& code,
                                                            const std::vector<LocalNameSpace::ScopePtr>& global_stack);
    std::shared_ptr<JSFunction> build_function(const std::vector<std::string>& argnames,
                                               const std::string& code,
                                               const std::vector<LocalNameSpace::ScopePtr>& global_stack);
    JSValue interpret_expression(const std::string& expr, LocalNameSpace& local_vars, int allow_recursion);
    std::pair<JSValue, bool> interpret_statement(const std::string& stmt, LocalNameSpace& local_vars,
                                                 int allow_recursion = 100, bool is_var_declaration = false);

    const std::set<std::string>& undefined_varnames() const { return undefined_varnames_; }
    const std::string& code() const { return code_; }

    static std::vector<std::string> separate(const std::string& expr, const std::string& delim = ",",
                                             int max_split = -1);

private:
    std::string code_;
    std::map<std::string, std::shared_ptr<JSFunction>> functions_;
    std::map<std::string, JSValue> objects_;
    std::set<std::string> undefined_varnames_;
    int named_object_counter_ = 0;

    std::string named_object(LocalNameSpace& ns, JSValue obj);
    std::string dump(JSValue obj, LocalNameSpace& ns);
    JSValue index(const JSValue& obj, const JSValue& idx, bool allow_undefined = false);
    JSValue index(const JSValue& obj, const std::string& idx, bool allow_undefined = false);
    JSValue op(const std::string& op, const JSValue& left, const std::string& right_expr,
               const std::string& expr, LocalNameSpace& local_vars, int allow_recursion);
    static std::pair<std::string, std::string> separate_at_paren(const std::string& expr,
                                                                  const std::string& delim = "");
};

}  // namespace ytdlp
