// Site extractors, group 4: standalone extractors that only depend on
// the ported helpers (common.py pure helpers, manifests, m3u8, jwplayer,
// nuxt, js_to_json). See extractor_base.hpp / extractors_group1.hpp
// for the conventions; the skipped standalone files are listed in
// README (TruNews: upstream Zype API key redacted in the source;
// SibnetEmbed: _VALID_URL False, embed-only).
#pragma once

#include <string>

#include "extractor_base.hpp"

namespace ytdlp {

void register_group4_extractors(std::vector<std::shared_ptr<InfoExtractor>>& out);

}  // namespace ytdlp
