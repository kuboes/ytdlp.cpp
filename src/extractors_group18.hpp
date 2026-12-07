// Site extractors, group 18: the a..b range, dependency-light sites
// (Allstar, AMP/BleacherReport, Antenna, BFMTV, Blerp, BoxCast, Bpb,
// ACast, AcFun, Agora, AsobiChannel, Audius, BanBye, Bluesky, Boosty).
// See extractor_base.hpp / extractors_group1.hpp for the conventions.
// Deviations from Python are noted at each extractor.
//
// Deferred from this range (heavy bases / auth / unported machinery):
//   Bet (MTVServicesBaseIE: JWT auth suite + AdobePass MVPD flow),
//   Box (token flow + MPD representations; kept for a later group),
//   BrainPOP (legacy bases + JS player data), ABC/ABCIView (large,
//   Brightcove/iview API), ADN (login + token API).
#pragma once

#include <memory>
#include <vector>

#include "extractor_base.hpp"

namespace ytdlp {

void register_group18_extractors(std::vector<std::shared_ptr<InfoExtractor>>& out);

}  // namespace ytdlp
