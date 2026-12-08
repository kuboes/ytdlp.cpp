// Site extractors, group 21: the remaining d-sites (DPlay / Discovery*,
// Dailymotion, DreiSat, Duoplay, DetikEmbed, DigitalConcertHall,
// DangalPlay, Dropout).
// See extractor_base.hpp / extractors_group1.hpp for the conventions.
// Deviations from Python are noted at each extractor.
//
// Deferred from this range:
//   Douyin (TikTokBaseIE in tiktok.py, 1749 lines, not ported),
//   DouyuTV / DouyuShow (signing runs CryptoJS MD5 JS through
//   PhantomJS; no JS-runtime port exists for it),
//   ElementorEmbed (already ported in group 12).
#pragma once

#include <memory>
#include <string>
#include <vector>

#include "extractor_base.hpp"

namespace ytdlp {

void register_group21_extractors(std::vector<std::shared_ptr<InfoExtractor>>& out);
// Test hook for the embed-only extractor (its Python _real_extract
// does not exist; _extract_from_webpage is the entry point).
std::vector<Value> detik_extract_from_webpage(ExtractContext& ctx, const std::string& url,
                                              const std::string& webpage);

}  // namespace ytdlp
