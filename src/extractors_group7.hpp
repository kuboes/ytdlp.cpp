// Site extractors, group 7: standalone extractors that only depend on
// the ported helpers (common.py pure helpers, manifests, m3u8/mpd,
// jwplayer url_results, json_ld, next.js data, html5 entries, js_to_json,
// traverse_obj). See extractor_base.hpp / extractors_group1.hpp for the
// conventions. JSON-LD (yield_json_ld / search_json_ld) and merge_first
// are copied verbatim from extractors_group6.cpp (same local-helper
// pattern).
#pragma once

#include <string>

#include "extractor_base.hpp"

namespace ytdlp {

void register_group7_extractors(std::vector<std::shared_ptr<InfoExtractor>>& out);

}  // namespace ytdlp
