// Site extractors, group 23: the deferred leftovers from group 22
// (Tele5, Phoenix, TheWeatherChannel, CiscoWebex, RadioRadicale,
// Flickr, USANetwork/NBC, Cinemax/HBO, SaucePlus/Floatplane) plus the
// remaining dependency-light ones (RENTV, Screencast, HearThisAt,
// InfoQ, Nintendo, Podchaser, Npr, Sapo).
// See extractor_base.hpp / extractors_group1.hpp for the conventions.
// Deviations from Python are noted at each extractor.
//
// Deferred again from this range:
//   NationalGeographic (FOXIE: hardcoded API key + MVPD cookie auth;
//   the key is a credential and is not copied into this port),
//   Cellebrite (VidyardBaseIE still unported).
#pragma once

#include <memory>
#include <vector>

#include "extractor_base.hpp"

namespace ytdlp {

void register_group23_extractors(std::vector<std::shared_ptr<InfoExtractor>>& out);

}  // namespace ytdlp
