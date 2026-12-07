// Minimal JSON value type shared by the postprocessor / plugin ports.
// yt-dlp info dicts are arbitrary JSON-shaped data; there is no other
// JSON library in this project (cache.py keeps raw JSON text), so this
// small variant + parser/serializer lives here. Numbers are doubles
// (Python ints/floats both land here; integral doubles dump as ints).
#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace ytdlp {

class Value {
public:
    enum class Type { Null, Bool, Number, String, Array, Object };

    using Array = std::vector<Value>;
    // Objects keep insertion order (Python dicts do too).
    using Object = std::vector<std::pair<std::string, Value>>;

    Value() = default;  // null
    Value(std::nullptr_t) {}
    Value(bool b) : type_(Type::Bool), bool_(b) {}
    Value(int i) : type_(Type::Number), num_(i) {}
    Value(long long i) : type_(Type::Number), num_(static_cast<double>(i)) {}
    Value(double d) : type_(Type::Number), num_(d) {}
    Value(const char* s) : type_(Type::String), str_(s ? s : "") {}
    Value(std::string s) : type_(Type::String), str_(std::move(s)) {}
    Value(Array a) : type_(Type::Array), arr_(std::make_shared<Array>(std::move(a))) {}
    Value(Object o) : type_(Type::Object), obj_(std::make_shared<Object>(std::move(o))) {}

    static Value array(std::initializer_list<Value> items) { return Value(Array(items)); }
    static Value object(std::initializer_list<std::pair<std::string, Value>> items) {
        return Value(Object(items));
    }

    Type type() const { return type_; }
    bool is_null() const { return type_ == Type::Null; }
    bool is_bool() const { return type_ == Type::Bool; }
    bool is_number() const { return type_ == Type::Number; }
    bool is_string() const { return type_ == Type::String; }
    bool is_array() const { return type_ == Type::Array; }
    bool is_object() const { return type_ == Type::Object; }

    // Python truthiness ("" / 0 / [] / {} / null are falsy).
    bool truthy() const;

    bool as_bool() const { return bool_; }
    double as_number() const { return num_; }
    const std::string& as_string() const { return str_; }
    const Array& as_array() const { return *arr_; }
    Array& as_array() { return *arr_; }
    const Object& as_object() const { return *obj_; }
    Object& as_object() { return *obj_; }

    // Object lookup; nullptr when absent or not an object.
    const Value* find(const std::string& key) const;
    Value* find(const std::string& key);
    bool contains(const std::string& key) const { return find(key) != nullptr; }
    // Insert or replace (appends when new, like dict assignment).
    void set(const std::string& key, Value v);
    bool erase(const std::string& key);

    // Typed getters with defaults (missing / wrong type -> default).
    std::string get_string(const std::string& key, const std::string& def = "") const;
    double get_number(const std::string& key, double def = 0) const;
    bool get_bool(const std::string& key, bool def = false) const;

    // dict(d) in Python: a new object sharing the values (shallow copy).
    Value shallow_copy() const;
    // copy.deepcopy: fully independent copy.
    Value deep_copy() const;

    bool operator==(const Value& other) const;
    bool operator!=(const Value& other) const { return !(*this == other); }

    // JSON text (compact, no spaces). Throws std::invalid_argument on
    // non-finite numbers.
    std::string dump() const;

private:
    Type type_ = Type::Null;
    bool bool_ = false;
    double num_ = 0;
    std::string str_;
    std::shared_ptr<Array> arr_;
    std::shared_ptr<Object> obj_;
};

// Throws std::invalid_argument on malformed JSON. Duplicate object keys:
// last one wins (like Python's json.loads).
Value parse_json(const std::string& text);

// Escape a string as a JSON string literal (with quotes).
std::string json_escape(const std::string& s);

}  // namespace ytdlp
