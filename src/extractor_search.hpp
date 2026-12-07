// Search framework from yt_dlp/extractor/common.py: SearchInfoExtractor.
// A search extractor accepts URLs of the form
//   _SEARCH_KEY(|all|[0-9]):{query}
// and returns a playlist of the first N results (N=1 by default).
// Subclasses implement search_results(); pagination and the prefix
// parsing live here, like Python's _real_extract / _get_n_results.
//
// Python yields results lazily and slices with itertools.islice; here
// search_results collects up to `limit` entries (limit < 0 means
// "all", i.e. the subclass's _MAX_RESULTS or the end of pagination),
// because the ported Value model has no lazy iterators.
#pragma once

#include <limits>
#include <string>
#include <vector>

#include "extractor_base.hpp"

namespace ytdlp {

class SearchInfoExtractor : public InfoExtractor {
public:
    // Python: _SEARCH_KEY (e.g. 'gvsearch').
    virtual std::string search_key() const = 0;
    // Python: _MAX_RESULTS (default: infinity).
    virtual double max_results() const {
        return std::numeric_limits<double>::infinity();
    }
    // Python: _RETURN_TYPE (only 'playlist' is used by the ported
    // subclasses; kept for parity).
    virtual std::string return_type() const { return "playlist"; }

    std::string valid_url() const override;

    // Python: _search_results(query) — up to `limit` entries
    // (limit < 0: no limit, fetch until pagination ends).
    virtual std::vector<Value> search_results(const std::string& query,
                                              ExtractContext& ctx,
                                              long long limit) = 0;

    Value real_extract(const std::string& url, ExtractContext& ctx) override;

protected:
    // Python: _get_n_results(query, n) (n < 0 means infinity).
    Value get_n_results(const std::string& query, long long n, ExtractContext& ctx);
};

}  // namespace ytdlp
