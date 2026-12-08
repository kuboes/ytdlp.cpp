// Site extractors, group 20: the d-sites (Dacast, DailyWire, DctpTv,
// DVTV, DW, Damtomo, Digiview, Daum, DrTuber, Dropbox, Dumpert, DRTV,
// DLF, Disney, DigitalConcertHall).
// See extractor_base.hpp / extractors_group1.hpp for the conventions.
// Deviations from Python are noted at each extractor.
//
// Deferred from this range (login-gated / unported machinery):
//   DangalPlay (login via _real_initialize, token + MD5-signed playback),
//   DPlay / Discovery* / Dailymotion / Douyin / Douyu / Dropout (large /
//   DRM / signature / login machinery), DreiSat (ZDFBaseIE _call_api /
//   _extract_ptmd unported), Duoplay (video-player element + session
//   flow), DetikEmbed (_VALID_URL=False webpage extractor, no framework
//   in C++). Already ported in earlier groups: DailyMail, Daystar,
//   DemocracyNow, DeuxM, DFB, DHM, Digiteka, DLive, DRBonanza, DrTalks,
//   DTube.
#pragma once

#include <memory>
#include <vector>

#include "extractor_base.hpp"

namespace ytdlp {

void register_group20_extractors(std::vector<std::shared_ptr<InfoExtractor>>& out);

}  // namespace ytdlp
