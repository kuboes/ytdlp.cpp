// Tests for src/extractor_search.{hpp,cpp} and the GoogleSearchIE
// port (yt_dlp/extractor/googlesearch.py). The fetcher serves canned
// Google search pages, so no real site is contacted. Expectations are
// from cpp/scripts/oracle_group2.py (googlesearch / googlesearch_all).
#include "extractor_base.hpp"

#include "extractor_search.hpp"
#include "test_common.hpp"

using namespace ytdlp;

static const char* kGooglePage1 = R"PAGE(<html><body>
<div class="dXiKIc"><a href="https://www.youtube.com/watch?v=aaa111">one</a></div>
<div class="dXiKIc"><a href="https://www.youtube.com/watch?v=bbb222">two</a></div>
<a id="pnnext" href="/search?q=test&amp;start=100">Next</a>
</body></html>)PAGE";

static const char* kGooglePage2 = R"PAGE(<html><body>
<div class="dXiKIc"><a href="https://www.youtube.com/watch?v=ccc333">three</a></div>
</body></html>)PAGE";

// A search extractor with a small _MAX_RESULTS, to test clamping.
class TestSearchIE : public SearchInfoExtractor {
public:
    std::string ie_key() const override { return "TestSearch"; }
    std::string search_key() const override { return "testsearch"; }
    double max_results() const override { return 2; }
    std::vector<Value> search_results(const std::string& query, ExtractContext&,
                                      long long limit) override {
        std::vector<Value> out;
        for (int i = 1; i <= 5; ++i) {
            if (limit >= 0 && static_cast<long long>(out.size()) >= limit) break;
            out.push_back(url_result("https://example.com/" + std::to_string(i)));
        }
        (void)query;
        return out;
    }
};

static const Value& entry(const Value& info, size_t i) {
    const Value* entries = info.find("entries");
    CHECK(entries != nullptr);
    return entries->as_array().at(i);
}

int main() {
    WebpageFetcher fetch = [](const FetchRequest& req) -> std::optional<FetchResult> {
        if (req.url == "http://www.google.com/search") {
            auto it = req.query.find("start");
            std::string start = it == req.query.end() ? "0" : it->second;
            return FetchResult{start == "0" ? kGooglePage1 : kGooglePage2, req.url};
        }
        return std::nullopt;
    };
    std::vector<std::string> warnings;
    auto ctx = make_context(fetch, Value::object({}),
                            [&](const std::string& msg) { warnings.push_back(msg); });

    // ---- GoogleSearchIE via extract_url ----
    {
        Value info = extract_url("gvsearch:test query", ctx);
        CHECK_EQ(info.get_string("_type"), "playlist");
        CHECK_EQ(info.get_string("id"), "test query");
        CHECK_EQ(info.get_string("title"), "test query");
        CHECK_EQ(info.find("entries")->as_array().size(), size_t(1));
        CHECK_EQ(entry(info, 0).get_string("url"),
                 "https://www.youtube.com/watch?v=aaa111");
        CHECK_EQ(entry(info, 0).get_string("_type"), "url");
    }
    {
        Value info = extract_url("gvsearch2:test query", ctx);
        CHECK_EQ(info.find("entries")->as_array().size(), size_t(2));
        CHECK_EQ(entry(info, 1).get_string("url"),
                 "https://www.youtube.com/watch?v=bbb222");
    }
    {
        Value info = extract_url("gvsearch3:test query", ctx);
        CHECK_EQ(info.find("entries")->as_array().size(), size_t(3));
        CHECK_EQ(entry(info, 2).get_string("url"),
                 "https://www.youtube.com/watch?v=ccc333");
    }
    {
        Value info = extract_url("gvsearchall:test query", ctx);
        CHECK_EQ(info.find("entries")->as_array().size(), size_t(3));
    }
    // 'gvsearch0:' cannot match the prefix pattern at all.
    {
        CHECK_THROWS(extract_url("gvsearch0:test query", ctx));
    }
    // The search extractor is registered under its class key.
    {
        InfoExtractor* ie = find_extractor("gvsearch:test query");
        CHECK(ie != nullptr);
        CHECK_EQ(ie->ie_key(), "GoogleSearch");
    }

    // ---- _MAX_RESULTS clamping (testsearch, max 2) ----
    {
        TestSearchIE ie;
        Value info = ie.real_extract("testsearch5:q", ctx);
        CHECK_EQ(info.find("entries")->as_array().size(), size_t(2));
        CHECK_EQ(warnings.size(), size_t(1));
        CHECK(warnings[0].find("testsearch returns max 2 results") != std::string::npos);
        warnings.clear();
    }
    {
        TestSearchIE ie;
        Value info = ie.real_extract("testsearch:q", ctx);
        CHECK_EQ(info.find("entries")->as_array().size(), size_t(1));
        CHECK(warnings.empty());
    }
    {
        TestSearchIE ie;
        Value info = ie.real_extract("testsearchall:q", ctx);
        CHECK_EQ(info.find("entries")->as_array().size(), size_t(2));
    }

    return test_finish("extractor_search");
}
