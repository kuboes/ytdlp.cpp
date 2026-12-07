// Site extractors, group 17: the deferred leftovers of the x..z range
// (XHamster, Youku, Zan, YandexMusic, ZDF, ZingMp3, Zattoo,
// YahooSearchIE) plus the remaining dependency-light ones. See
// extractor_base.hpp / extractors_group1.hpp for the conventions.
// Deviations from Python are noted at each extractor.
//
// Zattoo login: the platform base needs a power_guide_hash from a
// logged-in session (Python: _perform_login / _initialize_pre_login,
// which need a cookie jar the injected fetcher has no equivalent of).
// The C++ port reads it from the context params key
// "zattoo_power_guide_hash" instead; real_extract throws a
// login-required ExtractorError when it is absent.
#pragma once

#include <memory>
#include <vector>

#include "extractor_base.hpp"

namespace ytdlp {

void register_group17_extractors(std::vector<std::shared_ptr<InfoExtractor>>& out);

}  // namespace ytdlp
