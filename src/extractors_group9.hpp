// Site extractors, group 9: standalone extractors that only depend on
// the ported helpers (common.py pure helpers, manifests, m3u8/mpd,
// jwplayer url_results, json_ld, next.js data, html5 entries, js_to_json,
// traverse_obj, xml_mini). See extractor_base.hpp / extractors_group1.hpp
// for the conventions. Local helpers (rx_opt / rx_fatal / str_or_null /
// merge_override) follow the extractors_group8.cpp pattern.
#pragma once

#include <string>

#include "extractor_base.hpp"

namespace ytdlp {

void register_group9_extractors(std::vector<std::shared_ptr<InfoExtractor>>& out);

}  // namespace ytdlp
