// Site extractors, group 3: standalone extractors that only depend on
// the ported helpers (common.py pure helpers, manifests, m3u8, jwplayer,
// the search framework). See extractor_base.hpp / extractors_group1.hpp
// for the conventions; the skipped standalone files are listed in
// README (SkyNewsAUIE: upstream API key redacted in the source).
#pragma once

#include <string>

#include "extractor_base.hpp"

namespace ytdlp {

void register_group3_extractors(std::vector<std::shared_ptr<InfoExtractor>>& out);

}  // namespace ytdlp
