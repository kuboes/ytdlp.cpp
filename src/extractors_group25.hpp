// Site extractors, group 25: Nexx (+ embed), Cellebrite (via Vidyard
// helpers), RideHome, OneNewsNZ, SampleFocus, RadioKapital (+ show),
// HSE (+ product), IHeartRadio (+ podcast), Audiodraft (+ generic),
// RinseFM (+ artist playlist), Gronkh (+ feed + vods), Markiza (+ page),
// Nate (+ program), PalcoMP3 (+ artist + video), Parti (+ livestream),
// WWE (+ playlist).
// See extractor_base.hpp / extractors_group1.hpp for the conventions.
// Deviations from Python are noted at each extractor.
//
// Funk, Vidyard and Alibaba are NOT here: they were already ported in
// group 3 (FunkIE, AlibabaIE) and group 15 (VidyardIE) and dispatch to
// those first-registered copies.
// Cellebrite duplicates the VidyardBaseIE helpers (group 15 keeps them
// in an anonymous namespace, so they are re-implemented here as file
// statics; see vidyard_* below).
// NationalGeographic is NOT ported: its FOXIE key is a hardcoded secret.
// Bet / ComedyCentral / VH1 / Nick need MTVServicesBaseIE (mtv.py) and
// Tele5 needs DiscoveryPlusBaseIE (dplay.py); both bases are unported,
// so those sites stay for a later group.
#pragma once

#include <memory>
#include <vector>

#include "extractor_base.hpp"

namespace ytdlp {

void register_group25_extractors(std::vector<std::shared_ptr<InfoExtractor>>& out);

}  // namespace ytdlp
