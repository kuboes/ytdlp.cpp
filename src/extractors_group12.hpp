// Site extractors, group 12: sibnet .. stv (small/simple,
// dependency-light). See extractor_base.hpp /
// extractors_group1.hpp for the conventions.
#pragma once

#include <string>
#include <vector>

#include "extractor_base.hpp"

namespace ytdlp {

void register_group12_extractors(std::vector<std::shared_ptr<InfoExtractor>>& out);
// Test hooks for the embed-only extractors (their Python _real_extract
// does not exist; _extract_from_webpage is the entry point).
std::vector<Value> sibnet_extract_from_webpage(ExtractContext& ctx, const std::string& url,
                                               const std::string& webpage);
std::vector<Value> viously_extract_from_webpage(ExtractContext& ctx, const std::string& url,
                                                const std::string& webpage);
std::vector<Value> camtasia_extract_from_webpage(ExtractContext& ctx, const std::string& url,
                                                 const std::string& webpage);
std::vector<Value> elementor_extract_from_webpage(ExtractContext& ctx, const std::string& url,
                                                  const std::string& webpage);
std::vector<Value> mangomolo_extract_from_webpage(ExtractContext& ctx, const std::string& url,
                                                  const std::string& webpage,
                                                  const std::string& slug, bool is_live);

}  // namespace ytdlp
