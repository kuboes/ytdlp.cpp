// Site extractors, group 26: ComedyCentral / VH1 / Nick / SouthPark
// (via MTVServicesBaseIE, copied from group 19's local implementation
// since it lives in an anonymous namespace there).
// See extractor_base.hpp / extractors_group1.hpp for the conventions.
// Deviations from Python are noted at each extractor.
//
// Tele5 is NOT here: it was already ported in group 23.
// NationalGeographic is NOT ported: its FOXIE key is a hardcoded secret.
#pragma once

#include <memory>
#include <vector>

#include "extractor_base.hpp"

namespace ytdlp {

void register_group26_extractors(std::vector<std::shared_ptr<InfoExtractor>>& out);

}  // namespace ytdlp
