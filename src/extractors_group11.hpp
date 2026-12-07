// Site extractors, group 11: euscreen .. ntvde (alphabetical-ish,
// small/simple, dependency-light). See extractor_base.hpp /
// extractors_group1.hpp for the conventions. Local helpers follow the
// extractors_group10.cpp pattern (JSON-LD copied verbatim from group6).
#pragma once

#include <string>

#include "extractor_base.hpp"

namespace ytdlp {

void register_group11_extractors(std::vector<std::shared_ptr<InfoExtractor>>& out);
// Test hook mirroring Python's LaXarxaMesIE._TOKEN class attribute.
void laxarxames_set_token(const std::string& token);

}  // namespace ytdlp
