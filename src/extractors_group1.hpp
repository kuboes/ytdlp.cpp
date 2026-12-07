// Site extractors, group 1: small standalone extractors from
// yt_dlp/extractor/ (only `from .common import InfoExtractor`, no base
// class). Each _real_extract is a direct port of the Python original;
// network access is the injected ExtractContext fetcher, so tests serve
// canned pages. Extractors that delegate to another IE return url_result
// dicts (resolution happens in YoutubeDL, like Python).
//
// Differences from Python (deliberate):
//  - Patterns that use a backreference inside a lookahead
//    ((?:(?!\1).)+) cannot run on std::regex; they are rewritten as two
//    patterns, one per quote character (soundgasm, karaoketv, lcp).
//  - sexu: Python does int(None) and raises TypeError when a source label
//    has no "NNNp" height; here the height is null instead.
//  - trunews is NOT ported: its upstream Zype API key is redacted in this
//    environment, so the extractor cannot be reproduced faithfully.
//  - LcpPlayIE has no _real_extract in the original either; only LcpIE
//    is ported (its play-URL pattern is embedded literally).
#pragma once

#include "extractor_base.hpp"

namespace ytdlp {
void register_group1_extractors(std::vector<std::shared_ptr<InfoExtractor>>& out);
}  // namespace ytdlp
