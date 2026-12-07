// Site extractors, group 15: vidlii .. wimtv (small/simple,
// dependency-light). See extractor_base.hpp /
// extractors_group1.hpp for the conventions.
#pragma once

#include <memory>
#include <vector>

#include "extractor_base.hpp"

namespace ytdlp {

void register_group15_extractors(std::vector<std::shared_ptr<InfoExtractor>>& out);

}  // namespace ytdlp
