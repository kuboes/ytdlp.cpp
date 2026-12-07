// Site extractors, group 5: standalone extractors that only depend on
// the ported helpers (common.py pure helpers, manifests, m3u8, jwplayer,
// nuxt, js_to_json, next.js data). See extractor_base.hpp /
// extractors_group1.hpp for the conventions. JSON-LD is implemented
// locally in this file (json_ld_info) since common.py's _json_ld /
// _search_json_ld have no shared port yet.
#pragma once

#include <string>

#include "extractor_base.hpp"

namespace ytdlp {

void register_group5_extractors(std::vector<std::shared_ptr<InfoExtractor>>& out);

}  // namespace ytdlp
