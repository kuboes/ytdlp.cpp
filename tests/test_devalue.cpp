// Tests for src/devalue.{hpp,cpp} (port of yt_dlp/utils/jslib/devalue.py).
// Expected values come from the Python oracle (/tmp/oracle_nuxt.py).
#include "devalue.hpp"

#include <cmath>

#include "test_common.hpp"

using namespace ytdlp;

static Value j(const std::string& s) { return parse_json(s); }

int main() {
    // Basic: Reactive reviver (identity) resolves {"a": 2} -> "v".
    {
        DevalueRevivers rev;
        rev["Reactive"] = [](const Value& v) { return v; };
        Value v = devalue_parse(j(R"([["Reactive",1],{"a":2},"v"])"), rev);
        CHECK(v.is_object());
        CHECK_EQ(v.get_string("a"), "v");
    }
    // Date -> ISO string as-is (Python returns a datetime).
    {
        Value v = devalue_parse(j(R"([["Date","2024-01-02T03:04:05"]])"));
        CHECK_EQ(v.as_string(), "2024-01-02T03:04:05");
    }
    // Set -> array, Map -> array of pairs.
    {
        Value v = devalue_parse(j(R"([["Set",1,2],"a","b"])"));
        CHECK(v.is_array() && v.as_array().size() == 2);
        CHECK_EQ(v.as_array()[0].as_string(), "a");
        CHECK_EQ(v.as_array()[1].as_string(), "b");
        Value m = devalue_parse(j(R"([["Map",1,2,3,4],"k1","v1","k2","v2"])"));
        CHECK(m.is_array() && m.as_array().size() == 2);
        CHECK_EQ(m.as_array()[0].as_array()[0].as_string(), "k1");
        CHECK_EQ(m.as_array()[0].as_array()[1].as_string(), "v1");
        CHECK_EQ(m.as_array()[1].as_array()[0].as_string(), "k2");
    }
    // Typed array via ArrayBuffer reference.
    {
        Value v = devalue_parse(j(R"([["Uint8Array",1],["ArrayBuffer","AQID"]])"));
        CHECK(v.is_array() && v.as_array().size() == 3);
        CHECK_NEAR(v.as_array()[0].as_number(), 1, 0);
        CHECK_NEAR(v.as_array()[2].as_number(), 3, 0);
        Value w = devalue_parse(j(R"([["Int16Array",1],["ArrayBuffer","AP8A/w=="]])"));
        CHECK(w.is_array() && w.as_array().size() == 2);
        CHECK_NEAR(w.as_array()[0].as_number(), -256, 0);
        CHECK_NEAR(w.as_array()[1].as_number(), -256, 0);
        // ArrayBuffer itself -> raw-bytes string.
        Value b = devalue_parse(j(R"([["ArrayBuffer","AQID"]])"));
        CHECK(b.is_string() && b.as_string().size() == 3);
        CHECK_EQ((unsigned char)b.as_string()[0], 1u);
        CHECK_EQ((unsigned char)b.as_string()[2], 3u);
    }
    // 'null' type -> object with resolved values.
    {
        Value v = devalue_parse(j(R"([["null","k",1],"v"])"));
        CHECK_EQ(v.get_string("k"), "v");
    }
    // BigInt -> number (double; exact here).
    {
        Value v = devalue_parse(j(R"([["BigInt","123456789012345678"]])"));
        CHECK_NEAR(v.as_number(), 123456789012345678.0, 1.0);
    }
    // Special integer codes.
    {
        CHECK(devalue_parse(j("-1")).is_null());
        CHECK(std::isnan(devalue_parse(j("-3")).as_number()));
        CHECK(std::isinf(devalue_parse(j("-4")).as_number()));
        CHECK_THROWS(devalue_parse(j("0")));  // 0 is not a resolved code
        // Plain values resolve through the index table.
        Value v = devalue_parse(j(R"([1,"x"])"));
        CHECK_EQ(v.as_number(), 1.0);
    }
    // Errors: parse_iter reports the first error, parse throws it.
    {
        auto [v, err] = devalue_parse_iter(j(R"([["Nope",1],"x"])"));
        CHECK(!err.empty());
        CHECK(v.is_null());
        CHECK_THROWS(devalue_parse(j(R"([["Nope",1],"x"])")));
        CHECK_THROWS(devalue_parse(j("7")));
        CHECK_THROWS(devalue_parse(j("[]")));
        CHECK_THROWS(devalue_parse(j("-2")));
        auto [v2, err2] = devalue_parse_iter(j("5"));
        CHECK(!err2.empty());
        // A reviver that throws becomes a parse_iter error, value stays null.
        DevalueRevivers rev;
        rev["Reactive"] = [](const Value&) -> Value { throw std::runtime_error("boom"); };
        auto [v3, err3] = devalue_parse_iter(j(R"([["Reactive",1],"x"])"), rev);
        CHECK(!err3.empty());
        CHECK(v3.is_null());
    }
    // Nuxt revivers: json.loads for EmptyRef, identity for Ref.
    {
        DevalueRevivers rev;
        rev["Ref"] = [](const Value& v) { return v; };
        rev["EmptyRef"] = [](const Value& v) { return parse_json(v.as_string()); };
        Value v = devalue_parse(j(R"([["Ref",1],["EmptyRef",2],"{\"k\": 7}"])"), rev);
        CHECK_EQ(v.get_number("k"), 7.0);
    }
    return test_finish("devalue");
}
