// Site extractors, group 19: the deferred a..b sites (Bet/MTV, Box,
// BrainPOP, ABC/ABCIView, ADN) plus the dependency-light c-sites
// (Clyp, BuzzFeed, BYUtv, CanalAlpha, CanalPlus, CloudyCDN,
// CrowdBunker, ChilloutZone, Bundestag, CCC, CPAC, BrilliantPala,
// CaracolTV, Coub, CCMA, CTVNews, BibelTV, CuriosityStream, CSpan,
// CDA, Onet/ClipRs).
// See extractor_base.hpp / extractors_group1.hpp for the conventions.
// Deviations from Python are noted at each extractor.
//
// Deferred from this range (login-gated / unported machinery):
//   Cybrary (Firebase login via _real_initialize, no token in context),
//   Cellebrite (VidyardBaseIE internals live in group15's class, not
//   reusable as free functions), OnetChannelIE / OnetPlIE (channel +
//   pulsembed paths), CSpan obsolete XML path (find_xpath_attr).
#pragma once

#include <memory>
#include <vector>

#include "extractor_base.hpp"

namespace ytdlp {

void register_group19_extractors(std::vector<std::shared_ptr<InfoExtractor>>& out);

}  // namespace ytdlp
