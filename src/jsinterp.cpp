#include "jsinterp.hpp"
#include "infodict.hpp"
#include "utils_date.hpp"
#include "utils_str.hpp"
#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstring>
#include <regex>

namespace ytdlp {
namespace {

std::string trim_str(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
    return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}
bool is_ident_start(char c) { return std::isalpha((unsigned char)c) || c == '_' || c == '$'; }
bool is_ident(char c) { return std::isalnum((unsigned char)c) || c == '_' || c == '$'; }
bool is_digit_str(const std::string& s) {
    return !s.empty() && std::all_of(s.begin(), s.end(), [](char c) { return std::isdigit((unsigned char)c); });
}
std::string py_float_str(double v) {
    // Python repr(float): shortest round-trip, with ".0" for integral floats.
    if (std::isnan(v)) return "nan";
    if (std::isinf(v)) return v < 0 ? "-inf" : "inf";
    char buf[64];
    auto res = std::to_chars(buf, buf + sizeof buf, v);
    std::string s(buf, res.ptr);
    if (s.find_first_of(".eE") == std::string::npos) s += ".0";
    return s;
}
std::string utf8_encode(unsigned long cp) {
    std::string out;
    if (cp < 0x80) out += (char)cp;
    else if (cp < 0x800) { out += (char)(0xC0 | (cp >> 6)); out += (char)(0x80 | (cp & 0x3F)); }
    else if (cp < 0x10000) { out += (char)(0xE0 | (cp >> 12)); out += (char)(0x80 | ((cp >> 6) & 0x3F)); out += (char)(0x80 | (cp & 0x3F)); }
    else { out += (char)(0xF0 | (cp >> 18)); out += (char)(0x80 | ((cp >> 12) & 0x3F)); out += (char)(0x80 | ((cp >> 6) & 0x3F)); out += (char)(0x80 | (cp & 0x3F)); }
    return out;
}
std::vector<std::string> split_str(const std::string& s, const std::string& sep) {
    std::vector<std::string> out;
    if (sep.empty()) { for (char c : s) out.push_back(std::string(1, c)); return out; }
    size_t pos = 0;
    while (true) {
        size_t f = s.find(sep, pos);
        if (f == std::string::npos) { out.push_back(s.substr(pos)); break; }
        out.push_back(s.substr(pos, f - pos));
        pos = f + sep.size();
    }
    return out;
}
JSValue value_to_js(const Value& v) {
    switch (v.type()) {
        case Value::Type::Null: return JSValue::null();
        case Value::Type::Bool: return JSValue::boolean(v.as_bool());
        case Value::Type::Number: {
            double d = v.as_number();
            return JSValue::number(d, d == std::trunc(d) && std::fabs(d) < 9e15);
        }
        case Value::Type::String: return JSValue::string(v.as_string());
        case Value::Type::Array: {
            std::vector<JSValue> a;
            for (auto& e : v.as_array()) a.push_back(value_to_js(e));
            return JSValue::array(std::move(a));
        }
        case Value::Type::Object: {
            std::vector<std::pair<std::string, JSValue>> o;
            for (auto& kv : v.as_object()) o.emplace_back(kv.first, value_to_js(kv.second));
            return JSValue::object(std::move(o));
        }
    }
    return JSValue::undefined();
}
// Python slice(obj, start, stop) semantics for lists and strings.
template <typename T>
std::vector<T> py_slice_vec(const std::vector<T>& v, const std::vector<JSValue>& args) {
    long long n = (long long)v.size();
    auto to_idx = [&](const JSValue& a, long long def) -> long long {
        if (a.is_undefined() || a.is_null()) return def;
        long long x = (long long)a.num_;
        if (x < 0) x += n;
        return x;
    };
    long long start = args.empty() ? 0 : to_idx(args[0], 0);
    long long stop = args.size() < 2 ? n : to_idx(args[1], n);
    start = std::max<long long>(0, std::min<long long>(start, n));
    stop = std::max<long long>(0, std::min<long long>(stop, n));
    std::vector<T> out;
    for (long long i = start; i < stop; ++i) out.push_back(v[(size_t)i]);
    return out;
}
long long js_to_int(const JSValue& v) {
    if (v.is_string()) {
        try { return std::stoll(v.str_); } catch (...) { return 0; }
    }
    if (v.is_bool()) return v.bool_ ? 1 : 0;
    if (v.is_number()) return (long long)v.num_;
    return 0;
}
double js_to_double(const JSValue& v) {
    if (v.is_string()) {
        try { return std::stod(v.str_); } catch (...) { return std::nan(""); }
    }
    if (v.is_bool()) return v.bool_ ? 1 : 0;
    if (v.is_number()) return v.num_;
    if (v.is_null()) return 0;
    return std::nan("");
}

}  // namespace

int int_to_int32(long long n) {
    uint32_t u = (uint32_t)(n & 0xFFFFFFFFLL);
    if (u & 0x80000000u) return (int)(u - 0x100000000ULL);
    return (int)u;
}

bool js_ternary(const JSValue& c) {
    if (c.is_bool() && !c.bool_) return false;
    if (c.is_null() || c.is_undefined()) return false;
    if (c.is_number() && c.num_ == 0) return false;
    if (c.is_string() && c.str_.empty()) return false;
    if (c.is_number() && std::isnan(c.num_)) return false;
    return true;
}

std::string js_number_to_string(double val, int radix) {
    if (radix < 2 || radix > 36) throw std::invalid_argument("radix must be an integer at least 2 and no greater than 36");
    if (std::isnan(val)) return "NaN";
    if (val == 0) return "0";
    if (std::isinf(val)) return val < 0 ? "-Infinity" : "Infinity";
    static const char* ALPHABET = "0123456789abcdefghijklmnopqrstuvwxyz.-";
    std::vector<int> result;  // -2='.', -1='-', else digit
    bool sign = val < 0;
    val = std::fabs(val);
    double fraction, integer;
    fraction = std::modf(val, &integer);
    double delta = std::max(std::nextafter(0.0, std::numeric_limits<double>::infinity()),
                            std::nextafter(val, std::numeric_limits<double>::infinity()) - val > 0
                                ? (std::nextafter(val, std::numeric_limits<double>::infinity()) - val) / 2
                                : 0.0);
    // Python: delta = max(nextafter(.0, inf), ulp(val)/2)
    if (fraction >= delta) result.push_back(-2);
    while (fraction >= delta) {
        delta *= radix;
        double digit_d;
        fraction = std::modf(fraction * radix, &digit_d);
        int digit = (int)digit_d;
        result.push_back(digit);
        bool needs_rounding = fraction > 0.5 || (fraction == 0.5 && (digit & 1));
        if (needs_rounding && fraction + delta > 1) {
            bool carried = false;
            for (int idx = (int)result.size() - 1; idx >= 1; --idx) {
                if (result[idx] + 1 < radix) { result[idx] += 1; carried = true; break; }
                result.pop_back();
            }
            if (!carried) integer += 1;
            break;
        }
    }
    // Integer part: `integer` may exceed 2^63 (e.g. 10**21.5), so convert
    // via its exact decimal expansion and divide by the radix as a string.
    char dec_buf[64];
    std::snprintf(dec_buf, sizeof dec_buf, "%.0f", integer);
    std::string dec = dec_buf;
    std::vector<int> int_digits;  // least significant first
    std::string cur = dec;
    while (!cur.empty() && cur != "0") {
        std::string next;
        int rem = 0;
        for (char ch : cur) {
            int v = rem * 10 + (ch - '0');
            int q = v / radix;
            rem = v % radix;
            if (!next.empty() || q) next += (char)('0' + q);
        }
        int_digits.push_back(rem);
        cur = next;
    }
    if (int_digits.empty()) int_digits.push_back(0);
    std::vector<int> out;
    for (auto it = int_digits.rbegin(); it != int_digits.rend(); ++it) out.push_back(*it);
    for (int d : result) out.push_back(d);
    if (sign) out.insert(out.begin(), -1);
    std::string s;
    for (int d : out) s += ALPHABET[d < 0 ? (d == -1 ? 37 : 36) : d];
    // ALPHABET[36] is '.', ALPHABET[37] is '-'; -1 means '-', -2 means '.'.
    return s;
}

bool JSValue::python_truthy() const {
    switch (type) {
        case Type::Undefined: case Type::Null: return false;
        case Type::Bool: return bool_;
        case Type::Number: return num_ != 0 && !std::isnan(num_) ? true : (num_ != 0);
        case Type::String: return !str_.empty();
        case Type::Array: return arr_ && !arr_->empty();
        case Type::Object: return obj_ && !obj_->empty();
        default: return true;
    }
}
std::string JSValue::js_str() const {
    switch (type) {
        case Type::Undefined: return "undefined";
        case Type::Null: return "None";
        case Type::Bool: return bool_ ? "True" : "False";
        case Type::Number: return is_int_ ? std::to_string((long long)num_) : py_float_str(num_);
        case Type::String: return str_;
        case Type::Array: {
            std::string s = "[";
            for (size_t i = 0; i < arr_->size(); ++i) {
                if (i) s += ", ";
                s += (*arr_)[i].is_string() ? "'" + (*arr_)[i].str_ + "'" : (*arr_)[i].js_str();
            }
            return s + "]";
        }
        case Type::Object: {
            std::string s = "{";
            for (size_t i = 0; i < obj_->size(); ++i) {
                if (i) s += ", ";
                s += "'" + (*obj_)[i].first + "': " + (*obj_)[i].second.js_str();
            }
            return s + "}";
        }
        case Type::Function: return fn_ ? fn_->repr : "";
        case Type::TypeTag: return tag_;
    }
    return "";
}
std::string JSValue::dump_json() const {
    switch (type) {
        case Type::Undefined: case Type::Function: case Type::TypeTag: return "";
        case Type::Null: return "null";
        case Type::Bool: return bool_ ? "true" : "false";
        case Type::Number: return is_int_ ? std::to_string((long long)num_) : py_float_str(num_);
        case Type::String: return json_escape(str_);
        case Type::Array: {
            std::string s = "[";
            for (size_t i = 0; i < arr_->size(); ++i) {
                if (i) s += ", ";
                std::string d = (*arr_)[i].dump_json();
                if (d.empty()) return "";
                s += d;
            }
            return s + "]";
        }
        case Type::Object: {
            std::string s = "{";
            for (size_t i = 0; i < obj_->size(); ++i) {
                if (i) s += ", ";
                std::string d = (*obj_)[i].second.dump_json();
                if (d.empty()) return "";
                s += json_escape((*obj_)[i].first) + ": " + d;
            }
            return s + "}";
        }
    }
    return "";
}
bool JSValue::equals(const JSValue& o) const {
    if (type == Type::Number && o.type == Type::Number) {
        if (std::isnan(num_) || std::isnan(o.num_)) return false;
        return num_ == o.num_;
    }
    if (type != o.type) {
        // Python: True == 1, 1 == True; bool is int subclass.
        if ((type == Type::Bool && o.type == Type::Number) || (type == Type::Number && o.type == Type::Bool)) {
            double a = type == Type::Bool ? (bool_ ? 1 : 0) : num_;
            double b = o.type == Type::Bool ? (o.bool_ ? 1 : 0) : o.num_;
            return a == b;
        }
        return false;
    }
    switch (type) {
        case Type::Undefined: case Type::Null: return true;
        case Type::Bool: return bool_ == o.bool_;
        case Type::Number: return num_ == o.num_;
        case Type::String: return str_ == o.str_;
        case Type::Array: {
            if (arr_->size() != o.arr_->size()) return false;
            for (size_t i = 0; i < arr_->size(); ++i) if (!(*arr_)[i].equals((*o.arr_)[i])) return false;
            return true;
        }
        case Type::Object: {
            if (obj_->size() != o.obj_->size()) return false;
            for (auto& kv : *obj_) {
                const JSValue* other = o.find(kv.first);
                if (!other || !kv.second.equals(*other)) return false;
            }
            return true;
        }
        case Type::Function: return fn_ == o.fn_;
        case Type::TypeTag: return tag_ == o.tag_;
    }
    return false;
}
const JSValue* JSValue::find(const std::string& key) const {
    if (type != Type::Object || !obj_) return nullptr;
    for (auto& kv : *obj_) if (kv.first == key) return &kv.second;
    return nullptr;
}
JSValue* JSValue::find(const std::string& key) {
    if (type != Type::Object || !obj_) return nullptr;
    for (auto& kv : *obj_) if (kv.first == key) return &kv.second;
    return nullptr;
}
void JSValue::set(const std::string& key, JSValue v) {
    if (type != Type::Object) { type = Type::Object; obj_ = std::make_shared<std::vector<std::pair<std::string, JSValue>>>(); }
    for (auto& kv : *obj_) if (kv.first == key) { kv.second = std::move(v); return; }
    obj_->emplace_back(key, std::move(v));
}
size_t JSValue::length() const {
    switch (type) {
        case Type::String: return str_.size();
        case Type::Array: return arr_ ? arr_->size() : 0;
        case Type::Object: return obj_ ? obj_->size() : 0;
        default: return 0;
    }
}

bool LocalNameSpace::contains(const std::string& key) const {
    for (auto& m : maps) if (m->count(key)) return true;
    return false;
}
JSValue LocalNameSpace::get(const std::string& key, const JSValue& def) const {
    for (auto& m : maps) { auto it = m->find(key); if (it != m->end()) return it->second; }
    return def;
}
JSValue LocalNameSpace::get(const std::string& key) const { return get(key, JSValue::null()); }
JSValue LocalNameSpace::get_local(const std::string& key) const {
    if (!maps.empty()) { auto it = maps[0]->find(key); if (it != maps[0]->end()) return it->second; }
    return JSValue::undefined();
}
void LocalNameSpace::set(const std::string& key, const JSValue& v) {
    for (auto& m : maps) if (m->count(key)) { (*m)[key] = v; return; }
    if (maps.empty()) maps.push_back(std::make_shared<Scope>());
    (*maps[0])[key] = v;
}
void LocalNameSpace::set_local(const std::string& key, const JSValue& v) {
    if (maps.empty()) maps.push_back(std::make_shared<Scope>());
    (*maps[0])[key] = v;
}

JSInterpreter::Exception::Exception(const std::string& msg, const std::string& expr)
    : ExtractorError(expr.empty() ? msg : msg + " in: " + truncate_string(expr, 50, 50)) {}

// --- _separate: faithful port of the Python generator ---
std::vector<std::string> JSInterpreter::separate(const std::string& expr, const std::string& delim, int max_split) {
    static const std::string OP_CHARS = "+-*/%&|^=<>!,;{}:[";
    static const std::string QUOTES = "'\"/";
    std::vector<std::string> out;
    if (expr.empty()) return out;
    std::map<char, int> counters;
    for (char c : std::string(")}]")) counters[c] = 0;
    std::map<char, char> matching = {{'(', ')'}, {'{', '}'}, {'[', ']'}};
    size_t start = 0, splits = 0, pos = 0;
    size_t delim_len = delim.size() - 1;
    char in_quote = 0;
    bool escaping = false, in_regex_char_group = false;
    // after_op tri-state: 1=True (start), 0=False, 2=operator char (in after_op_ch)
    int after_op_state = 1;
    char after_op_ch = 0;
    for (size_t idx = 0; idx < expr.size(); ++idx) {
        char ch = expr[idx];
        if (!in_quote && matching.count(ch)) counters[matching[ch]] += 1;
        else if (!in_quote && counters.count(ch)) { if (counters[ch]) counters[ch] -= 1; }
        else if (!escaping) {
            if (QUOTES.find(ch) != std::string::npos && (in_quote == 0 || in_quote == ch)) {
                // Python: `if in_quote or after_op or char != '/'` — after_op
                // is truthy for True AND for an operator char (state 1 or 2).
                if (in_quote || after_op_state != 0 || ch != '/')
                    in_quote = (in_quote && !in_regex_char_group) ? 0 : ch;
            } else if (in_quote == '/' && (ch == '[' || ch == ']')) {
                in_regex_char_group = ch == '[';
            }
        }
        escaping = !escaping && in_quote && ch == '\\';
        bool in_unary_op = !in_quote && !in_regex_char_group &&
            after_op_state == 2 && (ch == '-' || ch == '+');
        // update after_op for the next iteration
        if (!in_quote && OP_CHARS.find(ch) != std::string::npos) { after_op_state = 2; after_op_ch = ch; }
        else if (std::isspace((unsigned char)ch)) { /* unchanged */ }
        else { after_op_state = 0; after_op_ch = 0; }
        (void)after_op_ch;
        bool any_counter = false;
        for (auto& kv : counters) if (kv.second) any_counter = true;
        if (ch != delim[pos] || any_counter || in_quote || in_unary_op) { pos = 0; continue; }
        if (pos != delim_len) { pos += 1; continue; }
        out.push_back(expr.substr(start, idx - delim_len - start));
        start = idx + 1; pos = 0;
        splits += 1;
        if (max_split > 0 && (int)splits >= max_split) break;
    }
    out.push_back(expr.substr(start));
    return out;
}

JSInterpreter::JSInterpreter(std::string code, std::map<std::string, JSValue> objects)
    : code_(std::move(code)), objects_(std::move(objects)) {}

std::string JSInterpreter::named_object(LocalNameSpace& ns, JSValue obj) {
    named_object_counter_ += 1;
    std::string name = "__yt_dlp_jsinterp_obj" + std::to_string(named_object_counter_);
    if (obj.is_function() && obj.fn_) obj.fn_->repr = "F<" + std::to_string(named_object_counter_) + ">";
    ns.set(name, obj);
    return name;
}

std::string JSInterpreter::dump(JSValue obj, LocalNameSpace& ns) {
    if (obj.is_function() || obj.is_undefined() || obj.type == JSValue::Type::TypeTag)
        return named_object(ns, obj);
    std::string d = obj.dump_json();
    if (d.empty()) return named_object(ns, obj);
    return d;
}

JSValue JSInterpreter::index(const JSValue& obj, const JSValue& idx, bool allow_undefined) {
    if (idx.is_string() && idx.str_ == "length") return JSValue::integer((long long)obj.length());
    try {
        if (obj.is_array()) {
            long long i = js_to_int(idx);
            if (i < 0 || i >= (long long)obj.arr_->size()) throw std::out_of_range("list index out of range");
            return (*obj.arr_)[(size_t)i];
        }
        if (obj.is_object()) {
            std::string key = idx.js_str();
            const JSValue* v = obj.find(key);
            if (!v) throw std::out_of_range("key not found");
            return *v;
        }
        throw std::invalid_argument("not indexable");
    } catch (...) {
        if (allow_undefined) return JSValue::undefined();
        throw Exception("Cannot get index " + idx.js_str(), obj.js_str());
    }
}
JSValue JSInterpreter::index(const JSValue& obj, const std::string& idx, bool allow_undefined) {
    return index(obj, JSValue::string(idx), allow_undefined);
}

namespace {
JSValue or_zero(const JSValue& v) {
    return v.python_truthy() ? v : JSValue::number(0, true);
}
long long zeroise(const JSValue& v) {
    if (v.is_null() || v.is_undefined()) return 0;
    double d = js_to_double(v);
    if (std::isnan(d)) return 0;
    return (long long)d;
}
bool both_nullish(const JSValue& a, const JSValue& b) {
    auto n = [](const JSValue& v) { return v.is_null() || v.is_undefined(); };
    return n(a) && n(b);
}
}  // namespace

JSValue JSInterpreter::op(const std::string& op, const JSValue& left, const std::string& right_expr,
                          const std::string& expr, LocalNameSpace& local_vars, int allow_recursion) {
    if (op == "||" || op == "&&") {
        if ((op == "&&") ^ js_ternary(left)) return left;
    } else if (op == "??") {
        if (!left.is_null() && !left.is_undefined()) return left;
    } else if (op == "?") {
        auto parts = separate(right_expr, ":", 1);
        std::string chosen = js_ternary(left) ? parts[0] : (parts.size() > 1 ? parts[1] : "");
        return interpret_expression(chosen, local_vars, allow_recursion);
    }
    JSValue right = interpret_expression(right_expr, local_vars, allow_recursion);
    static const std::set<std::string> known = {"?", "??", "||", "&&", "|", "^", "&", "===", "!==",
                                                "==", "!=", "<=", ">=", "<", ">", ">>", "<<", "+", "-", "*", "%", "/", "**"};
    if (op.empty() || !known.count(op)) return right;
    if (op == "+" && (left.is_string() || right.is_string()))
        return JSValue::string(left.js_str() + right.js_str());
    try {
        if (op == "|" || op == "^" || op == "&" || op == ">>" || op == "<<") {
            long long a = int_to_int32(zeroise(left)), b = int_to_int32(zeroise(right));
            long long r = 0;
            if (op == "|") r = a | b;
            else if (op == "^") r = a ^ b;
            else if (op == "&") r = a & b;
            else if (op == ">>") r = a >> (b & 31);
            else r = a << (b & 31);
            return JSValue::integer(int_to_int32(r));
        }
        if (op == "===" || op == "!==") {
            bool eq = false;
            if (left.is_undefined() && right.is_undefined()) eq = true;
            else if (left.is_null() && right.is_null()) eq = true;
            else if (left.is_number() && right.is_number()) eq = left.num_ == right.num_;
            else if (left.is_string() && right.is_string()) eq = left.str_ == right.str_;
            else if (left.is_bool() && right.is_bool()) eq = left.bool_ == right.bool_;
            else if (left.is_array() && right.is_array()) eq = left.arr_ == right.arr_;
            else if (left.is_object() && right.is_object()) eq = left.obj_ == right.obj_;
            else if (left.is_function() && right.is_function()) eq = left.fn_ == right.fn_;
            return JSValue::boolean(op == "===" ? eq : !eq);
        }
        if (op == "==" || op == "!=") {
            bool eq = both_nullish(left, right) ? true : left.equals(right);
            return JSValue::boolean(op == "==" ? eq : !eq);
        }
        if (op == "<=" || op == ">=" || op == "<" || op == ">") {
            if (left.is_undefined() || right.is_undefined()) return JSValue::boolean(false);
            bool res = false;
            if (left.is_string() || right.is_string()) {
                std::string a = or_zero(left).js_str(), b = or_zero(right).js_str();
                if (op == "<=") res = a <= b; else if (op == ">=") res = a >= b;
                else if (op == "<") res = a < b; else res = a > b;
            } else {
                double a = js_to_double(or_zero(left)), b = js_to_double(or_zero(right));
                if (op == "<=") res = a <= b; else if (op == ">=") res = a >= b;
                else if (op == "<") res = a < b; else res = a > b;
            }
            return JSValue::boolean(res);
        }
        if (op == "+" || op == "-" || op == "*") {
            if (left.is_undefined() || right.is_undefined()) return JSValue::number(std::nan(""));
            if (left.is_string() || right.is_string()) throw std::invalid_argument("bad operand");
            double a = js_to_double(or_zero(left)), b = js_to_double(or_zero(right));
            double r = op == "+" ? a + b : op == "-" ? a - b : a * b;
            bool both_int = left.is_number() && left.is_int_ && right.is_number() && right.is_int_;
            return JSValue::number(r, both_int && r == std::trunc(r) && std::fabs(r) < 9e15);
        }
        if (op == "/") {
            if (left.is_undefined() || right.is_undefined()) return JSValue::number(std::nan(""));
            if (!left.python_truthy() && !right.python_truthy()) return JSValue::number(std::nan(""));
            double b = js_to_double(or_zero(right));
            if (b == 0) return JSValue::number(std::numeric_limits<double>::infinity());
            double a = js_to_double(or_zero(left));
            return JSValue::number(a / b);
        }
        if (op == "%") {
            if (left.is_undefined() || right.is_undefined()) return JSValue::number(std::nan(""));
            double b = js_to_double(or_zero(right));
            if (b == 0) return JSValue::number(std::nan(""));
            double a = js_to_double(or_zero(left));
            double r = std::fmod(a, b);
            if (r != 0 && ((r < 0) != (b < 0))) r += b;
            return JSValue::number(r);
        }
        if (op == "**") {
            // Python _js_exp: `if not b: return 1` — bool() of the JS value:
            // Undefined is the JS_Undefined *class* (truthy), None/0/''/[] falsy.
            auto js_bool = [](const JSValue& v) {
                if (v.is_undefined()) return true;
                return v.python_truthy();
            };
            if (!js_bool(right)) return JSValue::integer(1);
            if (left.is_undefined() || right.is_undefined()) return JSValue::number(std::nan(""));
            double a = js_to_double(or_zero(left)), b = js_to_double(right);
            double r = std::pow(a, b);
            bool both_int = left.is_number() && left.is_int_ && right.is_number() && right.is_int_;
            return JSValue::number(r, both_int && r == std::trunc(r) && std::fabs(r) < 9e15);
        }
    } catch (const Exception&) { throw; }
    catch (const std::exception& e) {
        throw Exception("Failed to evaluate " + left.js_str() + " " + op + " " + right.js_str(), expr);
    }
    return right;
}

std::pair<std::string, std::string> JSInterpreter::separate_at_paren(const std::string& expr, const std::string& delim) {
    std::string d = delim.empty() ? std::string(1, [&] {
        static const std::map<char, char> m = {{'(', ')'}, {'{', '}'}, {'[', ']'}};
        auto it = m.find(expr.empty() ? '(' : expr[0]);
        return it == m.end() ? ')' : it->second;
    }()) : delim;
    auto separated = separate(expr, d, 1);
    if (separated.size() < 2) throw Exception("No terminating paren " + d, expr);
    return {trim_str(separated[0].substr(1)), trim_str(separated[1])};
}

JSValue JSInterpreter::interpret_expression(const std::string& expr, LocalNameSpace& local_vars, int allow_recursion) {
    auto [ret, should_return] = interpret_statement(expr, local_vars, allow_recursion);
    if (should_return) throw Exception("Cannot return from an expression", expr);
    return ret;
}

std::pair<JSValue, bool> JSInterpreter::interpret_statement(const std::string& stmt_in, LocalNameSpace& local_vars,
                                                            int allow_recursion, bool is_var_declaration) {
    if (allow_recursion < 0) throw Exception("Recursion limit reached");
    allow_recursion -= 1;
    bool should_return = false;
    auto sub_statements = separate(stmt_in, ";");
    if (sub_statements.empty()) sub_statements.push_back("");
    std::string stmt = trim_str(sub_statements.back());
    sub_statements.pop_back();
    std::string expr = stmt;
    for (auto& sub_stmt : sub_statements) {
        auto [ret, sr] = interpret_statement(sub_stmt, local_vars, allow_recursion);
        if (sr) return {ret, sr};
    }

    static const std::string NAME_RE = "[a-zA-Z_$][\\w$]*";
    static const std::regex var_re(R"(((?:var|const|let)\s)|(return(?:\s+|(?=["\'])|$))|(throw\s+))");
    {
        std::smatch m;
        if (std::regex_search(stmt, m, var_re, std::regex_constants::match_continuous)) {
            expr = trim_str(stmt.substr(m[0].length()));
            if (m[3].matched) throw JSThrow(interpret_expression(expr, local_vars, allow_recursion));
            should_return = !m[1].matched;
            is_var_declaration = is_var_declaration || m[1].matched;
        }
    }
    if (expr.empty()) return {JSValue::null(), should_return};

    if (expr[0] == '\'' || expr[0] == '"' || expr[0] == '/') {
        auto parts = separate(expr, std::string(1, expr[0]), 1);
        std::string inner = parts.empty() ? "" : parts[0];
        std::string outer = parts.size() > 1 ? parts[1] : "";
        if (expr[0] == '/') {
            // regex literal: flags are the trailing [dgimsuy] letters
            static const std::map<char, int> RE_FLAGS = {{'d',1024},{'g',2048},{'i',2},{'m',4},{'s',8},{'u',16},{'y',4096}};
            int flags = 0; size_t idx = 0;
            for (; idx < outer.size(); ++idx) {
                auto it = RE_FLAGS.find(outer[idx]);
                if (it == RE_FLAGS.end()) break;
                flags |= it->second;
            }
            outer = outer.substr(idx);
            inner = inner + "/" + std::to_string(flags);
        } else {
            try {
                Value v = parse_json(js_to_json(inner + expr[0], {}, true));
                inner = v.is_string() ? v.as_string() : v.dump();
            } catch (...) {
                // fall through: keep inner raw
            }
            // Python: inner = json.loads(js_to_json(...)) — a string stays a string.
            // Recompute properly: js_to_json returns a JSON string literal.
            try {
                std::string j = js_to_json(inner + expr[0], {}, true);
                Value v = parse_json(j);
                inner = v.is_string() ? v.as_string() : v.dump();
            } catch (...) {}
        }
        if (outer.empty()) return {JSValue::string(inner), should_return};
        expr = named_object(local_vars, JSValue::string(inner)) + outer;
    }

    if (expr.rfind("new ", 0) == 0) {
        std::string obj = expr.substr(4);
        if (obj.rfind("Date(", 0) == 0) {
            auto [left, right] = separate_at_paren(obj.substr(4));
            auto date = unified_timestamp(interpret_expression(left, local_vars, allow_recursion).js_str(), false);
            // unified_timestamp takes a string; the arg may be a string value:
            // re-evaluate properly below (see note) — handled by js_str of the value.
            if (!date) throw Exception("Failed to parse date '" + left + "'", expr);
            expr = dump(JSValue::integer((long long)(*date * 1000)), local_vars) + right;
        } else throw Exception("Unsupported object " + obj, expr);
    }

    if (expr.rfind("void ", 0) == 0) {
        (void)interpret_expression(expr.substr(5), local_vars, allow_recursion);
        return {JSValue::null(), should_return};
    }

    if (!expr.empty() && expr[0] == '{') {
        auto [inner, outer] = separate_at_paren(expr);
        auto sub_exprs = separate(inner);
        bool all_kv = true;
        std::vector<std::pair<std::string, std::string>> kvs;
        for (auto& se : sub_exprs) {
            auto kv = separate(trim_str(se), ":", 1);
            if (kv.size() != 2) { all_kv = false; break; }
            kvs.emplace_back(kv[0], kv[1]);
        }
        if (all_kv) {
            std::vector<std::pair<std::string, JSValue>> obj;
            static const std::regex name_re(NAME_RE);
            for (auto& [k, v] : kvs) {
                std::string key = trim_str(k);
                JSValue val = interpret_expression(v, local_vars, allow_recursion);
                if (std::regex_search(key, name_re, std::regex_constants::match_continuous)) obj.emplace_back(key, val);
                else obj.emplace_back(interpret_expression(key, local_vars, allow_recursion).js_str(), val);
            }
            return {JSValue::object(std::move(obj)), should_return};
        }
        auto [inner_val, should_abort] = interpret_statement(inner, local_vars, allow_recursion);
        if (outer.empty() || should_abort) return {inner_val, should_abort || should_return};
        expr = dump(inner_val, local_vars) + outer;
    }

    if (!expr.empty() && expr[0] == '(') {
        auto [inner, outer] = separate_at_paren(expr);
        auto [inner_val, should_abort] = interpret_statement(inner, local_vars, allow_recursion);
        if (outer.empty() || should_abort) return {inner_val, should_abort || should_return};
        expr = dump(inner_val, local_vars) + outer;
    }

    if (!expr.empty() && expr[0] == '[') {
        auto [inner, outer] = separate_at_paren(expr);
        std::vector<JSValue> items;
        for (auto& item : separate(inner))
            items.push_back(interpret_expression(item, local_vars, allow_recursion));
        expr = named_object(local_vars, JSValue::array(std::move(items))) + outer;
    }

    static const std::regex ctrl_re(R"((try)\s*\{|(if)\s*\(|(switch)\s*\(|(for)\s*\()");
    std::smatch cm;
    bool has_ctrl = std::regex_search(expr, cm, ctrl_re, std::regex_constants::match_continuous);
    std::string md_try = has_ctrl && cm[1].matched ? "try" : "";
    std::string md_if = has_ctrl && cm[2].matched ? "if" : "";
    std::string md_switch = has_ctrl && cm[3].matched ? "switch" : "";
    std::string md_for = has_ctrl && cm[4].matched ? "for" : "";

    if (!md_if.empty()) {
        auto [cndn, rest] = separate_at_paren(expr.substr(cm[0].length() - 1));
        auto [if_expr, rest2] = separate_at_paren(rest);
        expr = rest2;
        std::string else_expr;
        static const std::regex else_re(R"(else\s*\{)");
        std::smatch em;
        if (std::regex_search(expr, em, else_re, std::regex_constants::match_continuous)) {
            auto [e, r] = separate_at_paren(expr.substr(em[0].length() - 1));
            else_expr = e; expr = r;
        }
        bool cndn_v = js_ternary(interpret_expression(cndn, local_vars, allow_recursion));
        auto [ret, should_abort] = interpret_statement(cndn_v ? if_expr : else_expr, local_vars, allow_recursion);
        if (should_abort) return {ret, true};
    }

    if (!md_try.empty()) {
        auto [try_expr, rest] = separate_at_paren(expr.substr(cm[0].length() - 1));
        expr = rest;
        bool has_err = false;
        std::optional<ExtractorError> err;
        try {
            auto [ret, should_abort] = interpret_statement(try_expr, local_vars, allow_recursion);
            if (should_abort) return {ret, true};
        } catch (ExtractorError& e) { has_err = true; err = e; }
        std::pair<JSValue, bool> pending = {JSValue::null(), false};
        static const std::regex catch_re(R"(catch\s*(\(\s*[a-zA-Z_$][\w$]*\s*\))?\{)");
        std::smatch km;
        if (std::regex_search(expr, km, catch_re, std::regex_constants::match_continuous)) {
            auto [sub_expr, r] = separate_at_paren(expr.substr(km[0].length() - 1));
            expr = r;
            if (has_err) {
                auto catch_vars = std::make_shared<LocalNameSpace::Scope>();
                if (km[1].matched) {
                    JSValue ev = JSValue::null();
                    // Python stores the *thrown* value for JS_Throw, else the exception.
                    // JSThrow is caught as ExtractorError here; recover via dynamic check below.
                    ev = JSValue::string(err->what());
                    (*catch_vars)[km[1].str()] = ev;
                }
                auto child = local_vars.new_child(catch_vars);
                has_err = false;
                pending = interpret_statement(sub_expr, child, allow_recursion);
            }
        }
        static const std::regex finally_re(R"(finally\s*\{)");
        std::smatch fm;
        if (std::regex_search(expr, fm, finally_re, std::regex_constants::match_continuous)) {
            auto [sub_expr, r] = separate_at_paren(expr.substr(fm[0].length() - 1));
            expr = r;
            auto [ret, should_abort] = interpret_statement(sub_expr, local_vars, allow_recursion);
            if (should_abort) return {ret, true};
        }
        auto [ret, should_abort] = pending;
        if (should_abort) return {ret, true};
        if (has_err) throw *err;
    } else if (!md_for.empty()) {
        auto [constructor, remaining] = separate_at_paren(expr.substr(cm[0].length() - 1));
        std::string body;
        static const std::regex switch_re(R"(switch\s*\()");
        std::smatch sm2;
        if (!remaining.empty() && remaining[0] == '{') {
            auto [b, r] = separate_at_paren(remaining);
            body = b; expr = r;
        } else if (std::regex_search(remaining, sm2, switch_re, std::regex_constants::match_continuous)) {
            auto [switch_val, rem2] = separate_at_paren(remaining.substr(sm2[0].length() - 1));
            auto [b, r] = separate_at_paren(rem2, "}");
            body = "switch(" + switch_val + "){" + b + "}";
            expr = r;
        } else { body = remaining; expr = ""; }
        auto parts = separate(constructor, ";");
        std::string start = parts.size() > 0 ? parts[0] : "";
        std::string cndn = parts.size() > 1 ? parts[1] : "";
        std::string increment = parts.size() > 2 ? parts[2] : "";
        (void)interpret_expression(start, local_vars, allow_recursion);
        while (true) {
            if (!js_ternary(interpret_expression(cndn, local_vars, allow_recursion))) break;
            try {
                auto [ret, should_abort] = interpret_statement(body, local_vars, allow_recursion);
                if (should_abort) return {ret, true};
            } catch (JSBreak&) { break; }
            catch (JSContinue&) {}
            (void)interpret_expression(increment, local_vars, allow_recursion);
        }
    } else if (!md_switch.empty()) {
        auto [switch_val_expr, remaining] = separate_at_paren(expr.substr(cm[0].length() - 1));
        JSValue switch_val = interpret_expression(switch_val_expr, local_vars, allow_recursion);
        auto [body, rest] = separate_at_paren(remaining, "}");
        expr = rest;
        std::string body2 = body;
        {
            size_t p = 0;
            while ((p = body2.find("default:", p)) != std::string::npos) { body2.replace(p, 8, "case default:"); p += 13; }
        }
        std::vector<std::string> items;
        {
            size_t pos = 0;
            while (true) {
                size_t f = body2.find("case ", pos);
                if (f == std::string::npos) break;
                size_t next = body2.find("case ", f + 5);
                items.push_back(body2.substr(f + 5, next == std::string::npos ? std::string::npos : next - f - 5));
                if (next == std::string::npos) break;
                pos = next;
            }
        }
        for (int pass = 0; pass < 2; ++pass) {
            bool is_default_pass = pass == 1;
            bool matched = false;
            bool done = false;
            for (auto& item : items) {
                auto kv = separate(item, ":", 1);
                std::string case_expr = kv.empty() ? "" : trim_str(kv[0]);
                std::string stmt2 = kv.size() > 1 ? trim_str(kv[1]) : "";
                if (is_default_pass) matched = matched || case_expr == "default";
                else if (!matched) matched = case_expr != "default" &&
                    switch_val.equals(interpret_expression(case_expr, local_vars, allow_recursion));
                if (!matched) continue;
                try {
                    auto [ret, should_abort] = interpret_statement(stmt2, local_vars, allow_recursion);
                    if (should_abort) return {ret, false};
                } catch (JSBreak&) { break; }
            }
            if (matched) break;
            (void)done;
        }
    }

    if (has_ctrl) {
        auto [ret, should_abort] = interpret_statement(expr, local_vars, allow_recursion);
        return {ret, should_abort || should_return};
    }

    // Comma separated statements
    auto sub_exprs = separate(expr);
    if (sub_exprs.size() > 1) {
        JSValue ret = JSValue::null();
        for (auto& se : sub_exprs) {
            auto [r, should_abort] = interpret_statement(se, local_vars, allow_recursion, is_var_declaration);
            if (should_abort) return {r, true};
            ret = r;
        }
        return {ret, false};
    }

    static const std::string NESTED = R"([^\[\]]+(?:\[[^\]]+(?:\[[^\]]+\])?\])?)";
    static const std::regex assign_re("^(" + NAME_RE + ")(?:\\[(" + NESTED + ")\\])?\\s*(\\?\\?|\\|\\||&&|\\*\\*|>>|<<|\\||\\^|&|\\+|-|\\*|%|/|\\?)?=(?!=)([\\s\\S]*)$");
    {
        std::smatch m;
        if (std::regex_match(expr, m, assign_re)) {
            std::string out = m[1].str();
            JSValue left_val = local_vars.get(out);
            if (!m[2].matched) {
                std::string opstr = m[3].matched ? m[3].str() : "";
                JSValue eval_result = op(opstr, left_val, m[4].str(), expr, local_vars, allow_recursion);
                if (is_var_declaration) local_vars.set_local(out, eval_result);
                else local_vars.set(out, eval_result);
                return {local_vars.get(out), should_return};
            }
            if (left_val.is_null() || left_val.is_undefined())
                throw Exception("Cannot index undefined variable " + out, expr);
            JSValue idx = interpret_expression(m[2].str(), local_vars, allow_recursion);
            if (!idx.is_number()) throw Exception("List index " + idx.js_str() + " must be integer", expr);
            long long iidx = (long long)idx.num_;
            std::string opstr = m[3].matched ? m[3].str() : "";
            JSValue new_val = op(opstr, index(left_val, idx), m[4].str(), expr, local_vars, allow_recursion);
            if (left_val.is_array()) {
                if (iidx < 0 || iidx >= (long long)left_val.arr_->size()) throw Exception("List index out of range", expr);
                (*left_val.arr_)[(size_t)iidx] = new_val;
            } else if (left_val.is_object()) {
                left_val.set(idx.js_str(), new_val);
            } else throw Exception("Cannot index undefined variable " + out, expr);
            return {new_val, should_return};
        }
    }

    static const std::regex incdec_re(R"((\+\+|--)([a-zA-Z_$][\w$]*)|([a-zA-Z_$][\w$]*)(\+\+|--))");
    // ++/-- : loop until no more matches, rewriting expr each time (like Python's finditer+rewrite, but sequential).
    while (true) {
        std::smatch m;
        if (!std::regex_search(expr, m, incdec_re)) break;
        std::string var = m[2].matched ? m[2].str() : m[3].str();
        std::string sign = m[1].matched ? m[1].str() : m[4].str();
        JSValue cur = local_vars.get(var);
        double nv = js_to_double(cur) + (sign[0] == '+' ? 1 : -1);
        local_vars.set(var, JSValue::number(nv, cur.is_number() && cur.is_int_));
        JSValue ret = m[1].matched ? local_vars.get(var) : cur;
        expr = expr.substr(0, (size_t)m.position()) + dump(ret, local_vars) + expr.substr((size_t)m.position() + m.length());
    }
    if (expr.empty()) return {JSValue::null(), should_return};

    static const std::regex final_re(
        R"((?:(?!if|return|true|false|null|undefined|NaN)([a-zA-Z_$][\w$]*)$|([a-zA-Z_$][\w$]*)(?:(\?)?\.([^(]+)|\[([^\[\]]+(?:\[[^\]]+(?:\[[^\]]+\])?\])?)\])\s*|([a-zA-Z_$][\w$]*)\[(.+)\]$|([a-zA-Z_$][\w$]*)\((.*)\)$))");
    std::smatch fm;
    bool has_final = std::regex_search(expr, fm, final_re, std::regex_constants::match_continuous);

    if (is_digit_str(expr)) return {JSValue::integer(std::stoll(expr)), should_return};
    if (expr == "break") throw JSBreak();
    if (expr == "continue") throw JSContinue();
    if (expr == "undefined") return {JSValue::undefined(), should_return};
    if (expr == "NaN") return {JSValue::number(std::nan("")), should_return};

    if (has_final && fm[1].matched) {
        std::string var = fm[1].str();
        JSValue ret;
        if (is_var_declaration) {
            ret = local_vars.get_local(var);
            local_vars.set_local(var, ret);
        } else {
            // local_vars.get with NO_DEFAULT sentinel: absent -> Undefined + record
            bool present = local_vars.contains(var);
            ret = present ? local_vars.get(var) : JSValue::undefined();
            if (!present) undefined_varnames_.insert(var);
        }
        return {ret, should_return};
    }

    try {
        Value v = parse_json(js_to_json(expr, {}, true));
        return {value_to_js(v), should_return};
    } catch (...) {}

    if (has_final && fm[6].matched) {
        JSValue val = local_vars.get(fm[6].str());
        JSValue idx = interpret_expression(fm[7].str(), local_vars, allow_recursion);
        return {index(val, idx), should_return};
    }

    static const std::vector<std::string> OPERATORS = {"?", "??", "||", "&&", "|", "^", "&", "===", "!==",
                                                       "==", "!=", "<=", ">=", "<", ">", ">>", "<<", "+", "-", "*", "%", "/", "**"};
    for (const auto& opstr : OPERATORS) {
        auto separated = separate(expr, opstr);
        std::string right_expr = separated.back();
        separated.pop_back();
        while (true) {
            // NOTE: the right_expr rebuild below runs after EVERY iteration
            // that does not break (including the pop-empty-segment branch);
            // it is not part of the elif.
            if ((opstr == "?" || opstr == "<" || opstr == ">" || opstr == "*" || opstr == "-") &&
                separated.size() > 1 && trim_str(separated.back()).empty()) {
                separated.pop_back();
            } else if (!(separated.size() && opstr == "?" && !right_expr.empty() && right_expr[0] == '.')) {
                break;
            }
            right_expr = opstr + right_expr;
            if (opstr != "-") {
                std::string popped = separated.back(); separated.pop_back();
                right_expr = popped + opstr + right_expr;
            }
        }
        if (separated.empty()) continue;
        std::string left_expr;
        for (size_t i = 0; i < separated.size(); ++i) { if (i) left_expr += opstr; left_expr += separated[i]; }
        JSValue left_val = interpret_expression(left_expr, local_vars, allow_recursion);
        return {op(opstr, left_val, right_expr, expr, local_vars, allow_recursion), should_return};
    }

    if (has_final && fm[2].matched) {
        std::string variable = fm[2].str();
        std::string member;
        bool nullish = fm[3].matched;
        bool has_member = fm[4].matched;
        if (has_member) member = fm[4].str();
        else member = interpret_expression(fm[5].str(), local_vars, allow_recursion).js_str();
        std::string arg_str;
        bool has_args = false;
        std::string remaining = expr.substr(fm[0].length());
        if (!remaining.empty() && remaining[0] == '(') {
            auto [a, r] = separate_at_paren(remaining);
            arg_str = a; remaining = r; has_args = true;
        }
        auto eval_method = [&]() -> JSValue {
            if (variable == "console" && member == "debug") return JSValue::null();
            JSValue obj = JSValue::undefined();
            static const std::map<std::string, std::string> types = {{"String", "String"}, {"Math", "Math"}, {"Array", "Array"}};
            if (local_vars.contains(variable)) obj = local_vars.get(variable);
            else if (types.count(variable)) obj = JSValue::type_tag(variable);
            else {
                if (objects_.count(variable)) obj = objects_[variable];
                else {
                    try { obj = extract_object(variable); objects_[variable] = obj; }
                    catch (const Exception&) { if (!nullish) throw; obj = JSValue::undefined(); }
                }
            }
            if (nullish && obj.is_undefined()) return JSValue::undefined();
            if (!has_args) return index(obj, member, nullish);
            std::vector<JSValue> argvals;
            for (auto& v : separate(arg_str)) argvals.push_back(interpret_expression(v, local_vars, allow_recursion));
            // Prototype fixup
            if (obj.type == JSValue::Type::TypeTag && member.rfind("prototype.", 0) == 0) {
                std::string rest = member.substr(10);
                size_t dot = rest.find('.');
                std::string new_member = dot == std::string::npos ? rest : rest.substr(0, dot);
                std::string func_proto = dot == std::string::npos ? "" : rest.substr(dot + 1);
                if (argvals.empty()) throw Exception(member + " takes one or more arguments", expr);
                bool is_instance = false;
                if (obj.tag_ == "String") is_instance = argvals[0].is_string();
                else if (obj.tag_ == "Array") is_instance = argvals[0].is_array();
                else if (obj.tag_ == "Math") is_instance = argvals[0].is_number();
                if (!is_instance) throw Exception(member + " needs binding to type " + obj.tag_, expr);
                if (func_proto == "call") { obj = argvals[0]; argvals.erase(argvals.begin()); }
                else if (func_proto == "apply") {
                    if (argvals.size() != 2) throw Exception(member + " takes two arguments", expr);
                    obj = argvals[0];
                    if (!argvals[1].is_array()) throw Exception("second argument needs to be a list", expr);
                    argvals = *argvals[1].arr_;
                } else throw Exception("Unsupported Function method " + func_proto, expr);
                member = new_member;
            }
            if (obj.type == JSValue::Type::TypeTag && obj.tag_ == "String") {
                if (member == "fromCharCode") {
                    if (argvals.empty()) throw Exception("fromCharCode takes one or more arguments", expr);
                    std::string s;
                    for (auto& a : argvals) s += utf8_encode((unsigned long)js_to_int(a));
                    return JSValue::string(s);
                }
                throw Exception("Unsupported String method " + member, expr);
            }
            if (obj.type == JSValue::Type::TypeTag && obj.tag_ == "Math") {
                if (member == "pow") {
                    if (argvals.size() != 2) throw Exception("pow takes two arguments", expr);
                    return JSValue::number(std::pow(js_to_double(argvals[0]), js_to_double(argvals[1])));
                }
                throw Exception("Unsupported Math method " + member, expr);
            }
            auto need = [&](bool c, const std::string& msg) { if (!c) throw Exception(member + " " + msg, expr); };
            if (member == "split") {
                need(!argvals.empty(), "takes one or more arguments");
                need(argvals.size() == 1, "with limit argument is not implemented");
                if (!obj.is_string()) throw Exception("split must be applied on a string", expr);
                std::string sep = argvals[0].js_str();
                if (sep.empty()) {
                    std::vector<JSValue> chars;
                    for (char c : obj.str_) chars.push_back(JSValue::string(std::string(1, c)));
                    return JSValue::array(std::move(chars));
                }
                std::vector<JSValue> parts;
                for (auto& p : split_str(obj.str_, sep)) parts.push_back(JSValue::string(p));
                return JSValue::array(std::move(parts));
            } else if (member == "join") {
                need(obj.is_array(), "must be applied on a list");
                need(argvals.size() == 1, "takes exactly one argument");
                std::string sep = argvals[0].js_str(), out;
                for (size_t i = 0; i < obj.arr_->size(); ++i) { if (i) out += sep; out += (*obj.arr_)[i].js_str(); }
                return JSValue::string(out);
            } else if (member == "reverse") {
                need(argvals.empty(), "does not take any arguments");
                if (obj.is_array()) std::reverse(obj.arr_->begin(), obj.arr_->end());
                return obj;
            } else if (member == "slice") {
                need(obj.is_array() || obj.is_string(), "must be applied on a list or string");
                need(argvals.size() <= 2, "takes between 0 and 2 arguments");
                if (obj.is_array()) return JSValue::array(py_slice_vec(*obj.arr_, argvals));
                std::vector<char> chars(obj.str_.begin(), obj.str_.end());
                auto sliced = py_slice_vec(chars, argvals);
                return JSValue::string(std::string(sliced.begin(), sliced.end()));
            } else if (member == "splice") {
                need(obj.is_array(), "must be applied on a list");
                need(!argvals.empty(), "takes one or more arguments");
                long long idx2 = argvals.size() > 0 ? js_to_int(argvals[0]) : 0;
                long long how_many = argvals.size() > 1 ? js_to_int(argvals[1]) : (long long)obj.arr_->size();
                if (idx2 < 0) idx2 += (long long)obj.arr_->size();
                std::vector<JSValue> res;
                for (long long i = idx2; i < std::min(idx2 + how_many, (long long)obj.arr_->size()); ++i)
                    res.push_back((*obj.arr_)[(size_t)idx2]), obj.arr_->erase(obj.arr_->begin() + idx2);
                // Python pops at index repeatedly; the loop above erases at idx2 each time.
                for (size_t i = 0; i + 2 < argvals.size(); ++i)
                    obj.arr_->insert(obj.arr_->begin() + idx2 + (long long)i, argvals[i + 2]);
                return JSValue::array(std::move(res));
            } else if (member == "unshift") {
                need(obj.is_array(), "must be applied on a list");
                need(!argvals.empty(), "takes one or more arguments");
                for (auto it = argvals.rbegin(); it != argvals.rend(); ++it) obj.arr_->insert(obj.arr_->begin(), *it);
                return obj;
            } else if (member == "pop") {
                need(obj.is_array(), "must be applied on a list");
                need(argvals.empty(), "does not take any arguments");
                if (obj.arr_->empty()) return JSValue::null();
                JSValue v = obj.arr_->back(); obj.arr_->pop_back(); return v;
            } else if (member == "push") {
                need(!argvals.empty(), "takes one or more arguments");
                if (!obj.is_array()) throw Exception("push must be applied on a list", expr);
                for (auto& a : argvals) obj.arr_->push_back(a);
                return obj;
            } else if (member == "forEach") {
                need(!argvals.empty(), "takes one or more arguments");
                need(argvals.size() <= 2, "takes at-most 2 arguments");
                JSValue f = argvals[0];
                JSValue this_v = argvals.size() > 1 ? argvals[1] : JSValue::string("");
                if (!f.is_function()) throw Exception("forEach callback is not a function", expr);
                std::vector<JSValue> results;
                for (size_t i = 0; i < obj.arr_->size(); ++i) {
                    std::vector<JSValue> cb_args = {(*obj.arr_)[i], JSValue::integer((long long)i), obj};
                    std::map<std::string, JSValue> kwargs = {{"this", this_v}};
                    results.push_back(f.fn_->call(cb_args, kwargs, allow_recursion));
                }
                return JSValue::array(std::move(results));
            } else if (member == "indexOf") {
                need(!argvals.empty(), "takes one or more arguments");
                need(argvals.size() <= 2, "takes at-most 2 arguments");
                long long start = argvals.size() > 1 ? js_to_int(argvals[1]) : 0;
                if (obj.is_array()) {
                    for (long long i = std::max<long long>(start, 0); i < (long long)obj.arr_->size(); ++i)
                        if ((*obj.arr_)[(size_t)i].equals(argvals[0])) return JSValue::integer(i);
                    return JSValue::integer(-1);
                }
                if (obj.is_string()) {
                    std::string needle = argvals[0].js_str();
                    size_t f = obj.str_.find(needle, (size_t)std::max<long long>(start, 0));
                    return JSValue::integer(f == std::string::npos ? -1 : (long long)f);
                }
                throw Exception("indexOf must be applied on a list or string", expr);
            } else if (member == "charCodeAt") {
                need(obj.is_string(), "must be applied on a string");
                need(argvals.size() == 1, "takes exactly one argument");
                long long idx2 = argvals[0].is_number() ? (long long)argvals[0].num_ : 0;
                if (idx2 >= (long long)obj.str_.size()) return JSValue::null();
                return JSValue::integer((unsigned char)obj.str_[(size_t)idx2]);
            }
            // Generic member call: obj[member](argvals)
            JSValue callee;
            if (obj.is_object()) {
                const JSValue* v = obj.find(member);
                if (!v) throw Exception("Cannot get index " + member, expr);
                callee = *v;
            } else if (obj.is_array() && is_digit_str(member)) {
                callee = (*obj.arr_)[(size_t)std::stoul(member)];
            } else throw Exception("Cannot get index " + member, expr);
            if (!callee.is_function()) throw Exception(member + " is not a function", expr);
            return callee.fn_->call(argvals, {}, allow_recursion);
        };
        if (!remaining.empty()) {
            auto [ret, should_abort] = interpret_statement(named_object(local_vars, eval_method()) + remaining,
                                                           local_vars, allow_recursion);
            return {ret, should_return || should_abort};
        }
        return {eval_method(), should_return};
    }

    if (has_final && fm[8].matched) {
        std::string fname = fm[8].str();
        std::vector<JSValue> argvals;
        for (auto& v : separate(fm[9].str())) argvals.push_back(interpret_expression(v, local_vars, allow_recursion));
        if (local_vars.contains(fname)) {
            JSValue f = local_vars.get(fname);
            if (!f.is_function()) throw Exception(fname + " is not a function", expr);
            return {f.fn_->call(argvals, {}, allow_recursion), should_return};
        }
        auto it = functions_.find(fname);
        if (it == functions_.end()) functions_[fname] = extract_function(fname);
        return {functions_[fname]->call(argvals, {}, allow_recursion), should_return};
    }

    throw Exception("Unsupported JS expression " + (expr != stmt ? truncate_string(expr, 20, 20) : ""), stmt);
}

namespace {
std::string regex_escape(const std::string& s) {
    static const std::string specials = ".^$|()[]{}*+?\\";
    std::string out;
    for (char c : s) { if (specials.find(c) != std::string::npos) out += '\\'; out += c; }
    return out;
}
std::vector<std::string> split_comma(const std::string& s) {
    std::vector<std::string> out;
    size_t pos = 0;
    while (true) {
        size_t f = s.find(',', pos);
        if (f == std::string::npos) { out.push_back(s.substr(pos)); break; }
        out.push_back(s.substr(pos, f - pos));
        pos = f + 1;
    }
    return out;
}
}  // namespace

std::pair<std::vector<std::string>, std::string> JSInterpreter::extract_function_code(const std::string& funcname) {
    std::string pat = R"((?:function\s+)" + regex_escape(funcname) +
        R"(|[{;,]\s*)" + regex_escape(funcname) + R"(\s*=\s*function|(?:var|const|let)\s+)" +
        regex_escape(funcname) + R"(\s*=\s*function)\s*\(([^)]*)\)\s*(\{[\s\S]+\}))";
    std::regex re(pat);
    std::smatch m;
    if (!std::regex_search(code_, m, re)) throw Exception("Could not find JS function \"" + funcname + "\"");
    std::vector<std::string> args;
    for (auto& a : split_comma(m[1].str())) args.push_back(trim_str(a));
    auto [code, rest] = separate_at_paren(m[2].str());
    (void)rest;
    return {args, code};
}

std::shared_ptr<JSFunction> JSInterpreter::extract_function(const std::string& funcname) {
    auto fn = extract_function_from_code(extract_function_code(funcname).first,
                                         extract_function_code(funcname).second);
    fn->repr = "F<" + funcname + ">";
    return fn;
}
std::shared_ptr<JSFunction> JSInterpreter::extract_function(const std::string& funcname,
                                                            const std::vector<LocalNameSpace::Scope>& global_stack) {
    std::vector<LocalNameSpace::ScopePtr> stack;
    for (auto& s : global_stack) stack.push_back(std::make_shared<LocalNameSpace::Scope>(s));
    auto [argnames, code] = extract_function_code(funcname);
    auto fn = extract_function_from_code(argnames, code, stack);
    fn->repr = "F<" + funcname + ">";
    return fn;
}

std::shared_ptr<JSFunction> JSInterpreter::extract_function_from_code(const std::vector<std::string>& argnames,
                                                                      const std::string& code) {
    return extract_function_from_code(argnames, code, {});
}
std::shared_ptr<JSFunction> JSInterpreter::extract_function_from_code(const std::vector<std::string>& argnames,
                                                                      const std::string& code,
                                                                      const std::vector<LocalNameSpace::ScopePtr>& global_stack) {
    auto local_vars = std::make_shared<LocalNameSpace::Scope>();
    std::string code2 = code;
    static const std::regex nested_re(R"(function\(([^)]*)\)\s*\{)");
    while (true) {
        std::smatch m;
        if (!std::regex_search(code2, m, nested_re)) break;
        size_t start = (size_t)m.position();
        size_t body_start = start + m.length();
        auto [body, remaining] = separate_at_paren(code2.substr(body_start - 1));
        std::vector<std::string> nested_args;
        for (auto& a : split_comma(m[1].str())) nested_args.push_back(trim_str(a));
        std::vector<LocalNameSpace::ScopePtr> stack;
        stack.push_back(local_vars);
        for (auto& s : global_stack) stack.push_back(s);
        auto nested_fn = extract_function_from_code(nested_args, body, stack);
        named_object_counter_ += 1;
        std::string name = "__yt_dlp_jsinterp_obj" + std::to_string(named_object_counter_);
        nested_fn->repr = "F<" + std::to_string(named_object_counter_) + ">";
        (*local_vars)[name] = JSValue::function(nested_fn);
        code2 = code2.substr(0, start) + name + remaining;
    }
    std::vector<LocalNameSpace::ScopePtr> stack;
    stack.push_back(local_vars);
    for (auto& s : global_stack) stack.push_back(s);
    return build_function(argnames, code2, stack);
}

std::shared_ptr<JSFunction> JSInterpreter::build_function(const std::vector<std::string>& argnames,
                                                          const std::string& code,
                                                          const std::vector<LocalNameSpace::ScopePtr>& global_stack) {
    auto stack_ptr = std::make_shared<std::vector<LocalNameSpace::ScopePtr>>(
        global_stack.empty() ? std::vector<LocalNameSpace::ScopePtr>{std::make_shared<LocalNameSpace::Scope>()}
                             : global_stack);
    auto fn = std::make_shared<JSFunction>();
    fn->call = [this, stack_ptr, argnames, code](const std::vector<JSValue>& args,
                                                 const std::map<std::string, JSValue>& kwargs, int allow_recursion) {
        auto& stack = *stack_ptr;
        for (size_t i = 0; i < argnames.size(); ++i)
            (*stack[0])[argnames[i]] = i < args.size() ? args[i] : JSValue::null();
        for (auto& kv : kwargs) (*stack[0])[kv.first] = kv.second;
        LocalNameSpace var_stack(stack);
        std::string code2 = code;
        std::replace(code2.begin(), code2.end(), '\n', ' ');
        auto [ret, should_abort] = interpret_statement(code2, var_stack, allow_recursion - 1);
        if (should_abort) return ret;
        return JSValue::null();
    };
    return fn;
}

JSValue JSInterpreter::call_function(const std::string& funcname, const std::vector<JSValue>& args) {
    return extract_function(funcname)->call(args, {}, 100);
}

JSValue JSInterpreter::extract_object(const std::string& objname) {
    return extract_object(objname, {});
}
JSValue JSInterpreter::extract_object(const std::string& objname,
                                      const std::vector<LocalNameSpace::ScopePtr>& global_stack) {
    std::string pat = regex_escape(objname) + R"(\s*=\s*\{)";
    std::regex re(pat);
    std::smatch m;
    // Python: (?<![a-zA-Z$0-9.]) before the name — lookbehind is unsupported
    // by std::regex ECMAScript, so check the preceding char manually and
    // keep searching (this skips `a.xy={}` when looking for `xy`).
    size_t search_from = 0;
    bool found = false;
    while (std::regex_search(code_.cbegin() + (long)search_from, code_.cend(), m, re)) {
        size_t pos = search_from + (size_t)m.position();
        if (pos == 0 || !(std::isalnum((unsigned char)code_[pos - 1]) || code_[pos - 1] == '$' ||
                          code_[pos - 1] == '_' || code_[pos - 1] == '.')) {
            found = true;
            break;
        }
        search_from = pos + 1;
    }
    if (!found) throw Exception("Could not find object " + objname);
    size_t brace = code_.find('{', search_from + (size_t)m.position() + m.length() - 1);
    if (brace == std::string::npos) throw Exception("Could not find object " + objname);
    int depth = 0;
    size_t end = brace;
    for (; end < code_.size(); ++end) {
        if (code_[end] == '{') ++depth;
        else if (code_[end] == '}') { --depth; if (depth == 0) break; }
    }
    std::string fields = code_.substr(brace + 1, end - brace - 1);
    static const std::string KEY = R"((?:[a-zA-Z$0-9]+|"[a-zA-Z$0-9]+"|'[a-zA-Z$0-9]+'))";
    std::regex field_re("(" + KEY + R"()\s*:\s*function\s*\(([^)]*)\)\{([^}]+)\})");
    std::vector<std::pair<std::string, JSValue>> obj;
    for (auto it = std::sregex_iterator(fields.begin(), fields.end(), field_re); it != std::sregex_iterator(); ++it) {
        auto fm = *it;
        std::vector<std::string> argnames;
        for (auto& a : split_comma(fm[2].str())) argnames.push_back(trim_str(a));
        std::string name = remove_quotes(fm[1].str());
        auto fn = build_function(argnames, fm[3].str(), global_stack);
        fn->repr = "F<" + name + ">";
        obj.emplace_back(name, JSValue::function(fn));
    }
    return JSValue::object(std::move(obj));
}


}  // namespace ytdlp
