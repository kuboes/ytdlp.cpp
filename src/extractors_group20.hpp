// Site extractors, group 20: the d-sites (Dacast, DailyWire, DctpTv,
// DVTV, DW, Damtomo, Digiview, Daum, DrTuber, Dropbox, Dumpert, DRTV,
// DLF, Disney).
// See extractor_base.hpp / extractors_group1.hpp for the conventions.
// Deviations from Python are noted at each extractor.
//
// Deferred from this range (login-gated / unported machinery):
//   Douyin (TikTokBaseIE in tiktok.py, 1749 lines, not ported),
//   DouyuTV / DouyuShow (signing runs CryptoJS MD5 JS through PhantomJS;
//   jsinterp has no native-function injection for CryptoJS).
// Ported in group 21: DangalPlay, DPlay / Discovery*, Dailymotion,
// Dropout, DreiSat (ZDFBaseIE helpers), Duoplay, DetikEmbed.
// Already ported in earlier groups: DailyMail, Daystar,
//   DemocracyNow, DeuxM, DFB, DHM, Digiteka, DLive, DRBonanza, DrTalks,
//   DTube.
#pragma once

#include <memory>
#include <vector>

#include "extractor_base.hpp"

namespace ytdlp {

void register_group20_extractors(std::vector<std::shared_ptr<InfoExtractor>>& out);

}  // namespace ytdlp
