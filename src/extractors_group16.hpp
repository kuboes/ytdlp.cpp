// Site extractors, group 16: xiaohongshu .. zype (small/simple,
// dependency-light). See extractor_base.hpp /
// extractors_group1.hpp for the conventions.
// Deferred from this range (heavy bases / auth / unported machinery):
//   XHamster (decipher_format_url + impersonate),
//   Youku (cookie + etag/cna header flow; the fetcher has no headers),
//   Zan (login CSRF flow + multiangle formats),
//   YandexMusic (8 classes, API + login),
//   ZDF (812 lines, token API),
//   ZingMp3 (11 classes),
//   Zattoo (54 classes, login + platform bases),
//   YahooSearchIE (SearchInfoExtractor subclass with its own
//     _real_extract; YahooJapanNewsIE covers the same code path).
#pragma once

#include <memory>
#include <vector>

#include "extractor_base.hpp"

namespace ytdlp {

void register_group16_extractors(std::vector<std::shared_ptr<InfoExtractor>>& out);

}  // namespace ytdlp
