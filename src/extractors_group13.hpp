// Site extractors, group 13: tagesschau .. tvopengr (small/simple,
// dependency-light). See extractor_base.hpp /
// extractors_group1.hpp for the conventions.
#pragma once

#include <string>
#include <vector>

#include "extractor_base.hpp"

namespace ytdlp {

void register_group13_extractors(std::vector<std::shared_ptr<InfoExtractor>>& out);
// Test hook for the embed-only extractor (its Python _real_extract
// does not exist; _extract_from_webpage is the entry point).
std::vector<Value> threeqsdn_extract_from_webpage(ExtractContext& ctx, const std::string& url,
                                                  const std::string& webpage);

}  // namespace ytdlp
