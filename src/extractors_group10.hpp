// Site extractors, group 10: abcnews .. blackboardcollaborate (alphabetical,
// small/simple, dependency-light). See extractor_base.hpp /
// extractors_group1.hpp for the conventions. Local helpers follow the
// extractors_group9.cpp pattern.
#pragma once

#include <string>

#include "extractor_base.hpp"

namespace ytdlp {

void register_group10_extractors(std::vector<std::shared_ptr<InfoExtractor>>& out);

}  // namespace ytdlp
