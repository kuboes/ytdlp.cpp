// Site extractors, group 24: Spreaker, Art19, Jamendo, Bandlab, IMDb,
// KhanAcademy, Genius, Brightcove (legacy + new), ThePlatform (+ feed),
// SpankBang, Txxx (+ PornTop).
// See extractor_base.hpp / extractors_group1.hpp for the conventions.
// Deviations from Python are noted at each extractor.
//
// Audiomack and AltCensored are NOT here: they were already ported in
// group 10 (AudiomackIE/AudiomackAlbumIE, AltCensoredIE/
// AltCensoredChannelIE) and dispatch to those first-registered copies;
// this group adds 22 new classes (796 -> 818).
//
// Deferred from this range:
//   Nexx (free/3q/azure format extractors too heavy for this round),
//   RideHome (Art19IE is ported here, so it is unblocked for a later group).
#pragma once

#include <memory>
#include <vector>

#include "extractor_base.hpp"

namespace ytdlp {

void register_group24_extractors(std::vector<std::shared_ptr<InfoExtractor>>& out);

}  // namespace ytdlp
