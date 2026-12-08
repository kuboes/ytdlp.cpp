// Site extractors, group 22: small standalone sites (Kompas/Jixie,
// VTM/Medialaan, RadioCanada/TouTv, Popcorntimes, NZOnScreen, Pinkbike,
// On24, Mzaalo, Expressen, Monstercat, PhilharmonieDeParis, RTL2, CNBC,
// Gaskrank, Moviepilot, StarTV, StreetVoice, MirrorCoUK, JWPlatform,
// NubilesPorn, SportBox, Meipai, Nuvid, ShemarooMe, Holodex, Scrolller,
// MediaWorksNZ, PornoVoisines, Streamable, GoPro, NDTV, ManyVids, Sina,
// Embedly, Libsyn, MuseAI, Piapro, GBNews, MediaKlikk, Pornbox,
// PodbayFM, Germanupa, MySpass, ElPais, Mux, SoftWhiteUnderbelly,
// SharePoint, PlyrEmbed).
// See extractor_base.hpp / extractors_group1.hpp for the conventions.
// Deviations from Python are noted at each extractor.
//
// Deferred from this range:
//   Tele5 (DiscoveryPlusBaseIE helpers live in group21's anonymous
//   namespace; needs _get_disco_api_info/_get_auth factored out),
//   Phoenix (needs the ZDF _extract_ptmd path from DreiSat),
//   TheWeatherChannel (needs ThePlatformIE / _extract_theplatform_smil),
//   CiscoWebex (_download_json_handle with expected_status),
//   RadioRadicale (DRUPAL _entries helper),
//   Flickr (needs _call_api reading; small, next group),
//   Sina token branch (HEAD redirect to find the video id),
//   AENetworks/NBC/FOX/HBO/Floatplane/Vidyard/Vimeo bases and their
//   dependents (USANetwork, NationalGeographic, Cinemax, SaucePlus,
//   Cellebrite, Germanupa's Vimeo side is a plain url_result).
#pragma once

#include <memory>
#include <string>
#include <vector>

#include "extractor_base.hpp"

namespace ytdlp {

void register_group22_extractors(std::vector<std::shared_ptr<InfoExtractor>>& out);
// Test hook for the embed-only extractor (its Python _real_extract
// does not exist; _extract_embed_urls is the entry point).
std::vector<Value> plyr_extract_embed_urls(const std::string& url,
                                           const std::string& webpage);

}  // namespace ytdlp
