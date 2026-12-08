// Site extractors, group 27: Ebay, WSJ, S4C, Ruv, LastFM, CNN, Europa,
// Rumble, TwitCasting, Mixlr, NineCNineMedia, MIT, RayWenderlich, RbgTum,
// FoxNews, PrankCast, SeznamZpravy, SenateGov, NFB.
// See extractor_base.hpp / extractors_group1.hpp for the conventions.
// Deviations from Python are noted at each extractor.
//
// Bet is NOT here: it was already ported in group 19 (BetIE +
// MTVServicesBaseIE with the JWT auth suite, tested there); the group 26
// note saying Bet was "unblocked for later" was stale.
// TheChosenIE is NOT here: already ported in group 13 (only
// TheChosenGroupIE is missing, FrontroGroupBaseIE is unported).
// AbcNewsVideoIE / AbcNewsIE are NOT here: already ported in group 10.
// Wordpress embeds and HTML5MediaEmbedIE / QuotedHTMLIE are NOT here:
// they are _VALID_URL=False embed-only extractors and the C++ port has
// no GenericIE dispatch to call them.
// NationalGeographic is NOT ported: its FOXIE key is a hardcoded secret.
#pragma once

#include <memory>
#include <vector>

#include "extractor_base.hpp"

namespace ytdlp {

void register_group27_extractors(std::vector<std::shared_ptr<InfoExtractor>>& out);

}  // namespace ytdlp
