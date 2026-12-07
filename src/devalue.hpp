// Port of yt_dlp/utils/jslib/devalue.py: parse_iter / parse.
// Devalue is the serialization format Nuxt uses for __NUXT_DATA__ payloads
// (see _resolve_nuxt_array in extractor/common.py). The Python code is a
// generator that yields errors and keeps going; parse() raises the first
// yielded error. Here parse_iter returns {value, first_error}: the value is
// the best-effort resolution (slots that failed stay null, like Python)
// and first_error is empty when nothing went wrong.
//
// Differences from Python (deliberate, Value has no such types):
//  - 'Date' -> the ISO string as-is (Python returns a datetime).
//  - 'RegExp' -> the pattern string (Python returns a compiled regex;
//    the flags in value[2] are ignored there too).
//  - 'BigInt' -> a Number (double; huge values lose precision).
//  - 'ArrayBuffer' / 'DataView' -> a raw-bytes string.
//  - Typed arrays (Int8Array etc.) -> a Value array of numbers.
//  - 'Object' is taken literally (value[1] as-is), like Python.
#pragma once

#include <functional>
#include <map>
#include <stdexcept>
#include <string>
#include <utility>

#include "infodict.hpp"

namespace ytdlp {

// Reviver: type name -> function turning the resolved child value into the
// final value (Python: revivers dict passed to parse_iter).
using DevalueRevivers = std::map<std::string, std::function<Value(const Value&)>>;

// Port of parse_iter. Returns {resolved_value, first_error}; first_error is
// empty on success. When parsed is not a list (or is empty / a bad int),
// the value is null and first_error describes the problem.
std::pair<Value, std::string> devalue_parse_iter(
    const Value& parsed, const DevalueRevivers& revivers = {});

// Port of parse: like parse_iter, but throws DevalueError on the first error.
Value devalue_parse(const Value& parsed, const DevalueRevivers& revivers = {});

struct DevalueError : std::runtime_error {
    explicit DevalueError(const std::string& msg) : std::runtime_error(msg) {}
};

}  // namespace ytdlp
