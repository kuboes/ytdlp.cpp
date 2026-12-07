// Tests for src/extractor_base.{hpp,cpp}: URL matching, match_id,
// match_valid_url, and the registry/dispatch helpers.
#include "extractor_base.hpp"

#include "test_common.hpp"

using namespace ytdlp;

namespace {
class DummyIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "Dummy"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?example\.com/watch/(?P<id>[a-z0-9]+))";
    }
    Value real_extract(const std::string& url, ExtractContext&) override {
        return Value::object({{"id", Value(match_id(url).value_or(""))}});
    }
};
class NeverIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "Never"; }
    std::string valid_url() const override { return ""; }
    Value real_extract(const std::string&, ExtractContext&) override { return Value(); }
};
}  // namespace

int main() {
    DummyIE ie;
    CHECK(ie.suitable("https://www.example.com/watch/abc123"));
    CHECK(ie.suitable("http://example.com/watch/abc123"));
    // re.match semantics: anchored at the start, trailing junk is allowed.
    CHECK(ie.suitable("https://example.com/watch/abc123/extra/ignored"));
    CHECK(!ie.suitable("https://www.example.com/other/abc123"));
    CHECK(!ie.suitable("https://www.example.com.evil.com/watch/abc123"));
    CHECK_EQ(ie.match_id("https://www.example.com/watch/abc123").value_or(""), "abc123");
    CHECK(!ie.match_id("https://www.example.com/other/abc123"));
    auto [named, groups] = ie.match_valid_url("https://www.example.com/watch/abc123");
    CHECK_EQ(named["id"], "abc123");
    CHECK_EQ(groups.size(), 2u);
    CHECK_EQ(groups[0], "https://www.example.com/watch/abc123");
    CHECK_EQ(groups[1], "abc123");
    CHECK_THROWS(ie.match_valid_url("https://www.example.com/other/abc123"));
    NeverIE never;
    CHECK(!never.suitable("https://example.com/anything"));
    CHECK_THROWS(never.match_valid_url("https://example.com/anything"));
    // Registry is non-empty and every entry has a usable key + pattern.
    // Embed-only extractors (Python _VALID_URL = False) have no pattern.
    static const std::vector<std::string> kEmbedOnly = {
        "SibnetEmbed", "Viously", "CamtasiaEmbed", "ElementorEmbed",
    };
    CHECK(!all_extractors().empty());
    for (const auto& e : all_extractors()) {
        CHECK(!e->ie_key().empty());
        bool embed_only = false;
        for (const auto& k : kEmbedOnly) embed_only |= (e->ie_key() == k);
        CHECK(embed_only || !e->valid_url().empty());
    }
    // Dispatch through a real registered extractor.
    auto ctx = make_context([](const FetchRequest&) -> std::optional<FetchResult> {
        return std::nullopt;
    });
    Value r = extract_url("https://href.li/?https://example.com/v", ctx);
    CHECK_EQ(r.get_string("url"), "https://example.com/v");
    return test_finish("extractor_base");
}
