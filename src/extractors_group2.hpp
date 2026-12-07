// Site extractors, group 2: standalone extractors that only depend on
// the ported helpers (common.py pure helpers, manifests, m3u8, jwplayer,
// the search framework). See extractor_base.hpp / extractors_group1.hpp
// for the conventions; the skipped standalone files are listed in
// README (SibnetEmbedIE: no _real_extract; AWSIE: base class only;
// TruNewsIE: upstream API key redacted).
#pragma once

#include <string>

#include "extractor_base.hpp"

namespace ytdlp {

void register_group2_extractors(std::vector<std::shared_ptr<InfoExtractor>>& out);

}  // namespace ytdlp
