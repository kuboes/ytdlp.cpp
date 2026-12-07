#include "extractor_search.hpp"

#include <cmath>

#include "extractor_common.hpp"
#include "utils_errors.hpp"

namespace ytdlp {

std::string SearchInfoExtractor::valid_url() const {
    return search_key() + R"((?P<prefix>|[1-9][0-9]*|all):(?P<query>[\s\S]+))";
}

Value SearchInfoExtractor::get_n_results(const std::string& query, long long n,
                                         ExtractContext& ctx) {
    auto entries = search_results(query, ctx, n);
    Value arr = Value::array({});
    for (const auto& e : entries) arr.as_array().push_back(e);
    return playlist_result(arr, query, query);
}

Value SearchInfoExtractor::real_extract(const std::string& url, ExtractContext& ctx) {
    auto [named, groups] = match_valid_url(url);
    std::string prefix = named.count("prefix") ? named["prefix"] : "";
    std::string query = named.count("query") ? named["query"] : "";
    if (prefix.empty()) {
        return get_n_results(query, 1, ctx);
    }
    if (prefix == "all") {
        double mx = max_results();
        long long n = std::isinf(mx) ? -1 : static_cast<long long>(mx);
        return get_n_results(query, n, ctx);
    }
    long long n = std::stoll(prefix);
    if (n <= 0) {
        throw ExtractorError("invalid download number " + std::to_string(n) +
                             " for query \"" + query + "\"");
    }
    double mx = max_results();
    if (!std::isinf(mx) && n > static_cast<long long>(mx)) {
        if (ctx.warn)
            ctx.warn(search_key() + " returns max " + std::to_string(static_cast<long long>(mx)) +
                     " results (you requested " + std::to_string(n) + ")");
        n = static_cast<long long>(mx);
    }
    return get_n_results(query, n, ctx);
}

}  // namespace ytdlp
