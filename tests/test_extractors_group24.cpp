// Tests for src/extractors_group24.cpp (site extractors, group 24).
// The fetcher serves canned pages, so no real site is contacted.
// Fixtures are the same canned pages/JSON as in
// cpp/scripts/oracle_group24.py; expected values are from
// cpp/scripts/oracle_group24.out (fresh run).
#include "extractor_base.hpp"
#include "extractors_group24.hpp"
#include "utils_url.hpp"

#include <functional>
#include <memory>
#include <string>
#include <utility>

#include "test_common.hpp"

using namespace ytdlp;

static const char* kM3u8Master = R"JSON(#EXTM3U
#EXT-X-VERSION:3
#EXT-X-STREAM-INF:BANDWIDTH=800000,RESOLUTION=640x360,CODECS="avc1.4d401e,mp4a.40.2"
low.m3u8
#EXT-X-STREAM-INF:BANDWIDTH=2500000,RESOLUTION=1280x720,CODECS="avc1.64001f,mp4a.40.2"
high.m3u8
)JSON";
static const char* kMpd = R"JSON(<?xml version="1.0" encoding="UTF-8"?>
<MPD xmlns="urn:mpeg:dash:schema:mpd:2011" mediaPresentationDuration="PT60S" type="static">
  <Period id="p0" duration="PT60S">
    <AdaptationSet mimeType="video/mp4" contentType="video">
      <SegmentTemplate timescale="1" duration="6" media="seg-$Number$.m4s" initialization="init-$Bandwidth$.m4s"/>
      <Representation id="v720" bandwidth="2500000" width="1280" height="720" codecs="avc1.64001f" frameRate="30"/>
      <Representation id="v360" bandwidth="800000" width="640" height="360" codecs="avc1.4d401e"/>
    </AdaptationSet>
  </Period>
</MPD>)JSON";
static const char* kSpreakerEpisode = R"JSON({"response": {"episode": {"episode_id": 60269615, "title": "Grunge Music Origins - The Raw Sound that Defined a Generation", "description": "Spreaker desc", "published_at": "2024-06-04T10:00:00Z", "author": {"fullname": "Katie Brown 2"}, "author_id": 17733249, "duration": 818830, "download_url": "https://cdn.example.com/sp/ep.mp3", "permalink": "grunge-music-origins-the-raw-sound-that-", "image_original_url": "https://cdn.example.com/sp/thumb.jpg", "image_medium_url": "https://cdn.example.com/sp/thumb-m.jpg", "image_url": "https://cdn.example.com/sp/thumb-s.jpg", "plays_count": 1234, "likes_count": 56, "messages_count": 7, "show": {"title": "90s Grunge"}}}})JSON";
static const char* kSpreakerShowP1 = R"JSON({"response": {"pager": {"results": [{"episode_id": 60269615, "title": "Ep one", "description": "Spreaker desc", "published_at": "2024-06-04T10:00:00Z", "author": {"fullname": "Katie Brown 2"}, "author_id": 17733249, "duration": 818830, "download_url": "https://cdn.example.com/sp/ep.mp3", "permalink": "grunge-music-origins-the-raw-sound-that-", "image_original_url": "https://cdn.example.com/sp/thumb.jpg", "image_medium_url": "https://cdn.example.com/sp/thumb-m.jpg", "image_url": "https://cdn.example.com/sp/thumb-s.jpg", "plays_count": 1234, "likes_count": 56, "messages_count": 7, "show": {"title": "90s Grunge"}}, {"episode_id": 60269616, "title": "Ep two", "description": "Spreaker desc", "published_at": "2024-06-04T10:00:00Z", "author": {"fullname": "Katie Brown 2"}, "author_id": 17733249, "duration": 818830, "download_url": "https://cdn.example.com/sp/ep.mp3", "permalink": "grunge-music-origins-the-raw-sound-that-", "image_original_url": "https://cdn.example.com/sp/thumb.jpg", "image_medium_url": "https://cdn.example.com/sp/thumb-m.jpg", "image_url": "https://cdn.example.com/sp/thumb-s.jpg", "plays_count": 1234, "likes_count": 56, "messages_count": 7, "show": {"title": "90s Grunge"}}], "last_page": 2}}})JSON";
static const char* kSpreakerShowP2 = R"JSON({"response": {"pager": {"results": [{"episode_id": 60269617, "title": "Ep three", "description": "Spreaker desc", "published_at": "2024-06-04T10:00:00Z", "author": {"fullname": "Katie Brown 2"}, "author_id": 17733249, "duration": 818830, "download_url": "https://cdn.example.com/sp/ep.mp3", "permalink": "grunge-music-origins-the-raw-sound-that-", "image_original_url": "https://cdn.example.com/sp/thumb.jpg", "image_medium_url": "https://cdn.example.com/sp/thumb-m.jpg", "image_url": "https://cdn.example.com/sp/thumb-s.jpg", "plays_count": 1234, "likes_count": 56, "messages_count": 7, "show": {"title": "90s Grunge"}}], "last_page": 2}}})JSON";
static const char* kAmSong = R"JSON({"id": 310086, "artist": "Roosh Williams", "title": "Extraordinary", "url": "https://cdn.example.com/am/song.mp3"})JSON";
static const char* kAmAlbumT0 = R"JSON({"id": 900001, "artist": "Fly Tunes", "title": "Track One", "url": "https://cdn.example.com/am/t1.mp3", "album_id": 812251, "album_title": "Tha Tour: Part 2 (Official Mixtape)"})JSON";
static const char* kAmAlbumT1 = R"JSON({"id": 900002, "artist": "Fly Tunes", "title": "Track Two", "url": "https://cdn.example.com/am/t2.mp3", "album_id": 812251, "album_title": "Tha Tour: Part 2 (Official Mixtape)"})JSON";
static const char* kAmAlbumEnd = R"JSON({"url": ""})JSON";
static const char* kArt19Player = R"JSON({"episode": {"title": "Why Did DeSantis Drop Out?", "description_plain": "Art19 player desc", "id": "5ba1413c-48b8-472b-9cc3-cfd952340bdb", "episode_number": 582, "season_id": "season-uuid-1", "series_id": "ed52a0ab-08b1-4def-8afc-549e4d93296d", "created_at": "2024-01-22T10:00:00Z", "released_at": "2024-01-22T10:00:00Z", "updated_at": "2024-01-22T10:00:00Z"}})JSON";
static const char* kArt19Rss = R"JSON({"content": {"episode_title": "Why Did DeSantis Drop Out? (RSS)", "episode_description_plain": "Art19 rss desc", "episode_id": "5ba1413c-48b8-472b-9cc3-cfd952340bdb", "episode_number": 582, "season_title": "Season 6", "season_id": "season-uuid-1", "season_number": 6, "series_title": "The Daily Briefing", "series_id": "ed52a0ab-08b1-4def-8afc-549e4d93296d", "cover_image": "https://cdn.example.com/art19/cover.jpg", "duration": 527.4, "media": {"mp3": {"url": "https://cdn.example.com/art19/ep.mp3"}, "ogg": {"url": "https://cdn.example.com/art19/ep.ogg"}, "waveform_bin": {"url": "https://cdn.example.com/art19/wave.bin"}}}})JSON";
static const char* kArt19Series = R"JSON({"series": {"id": "d3c9b8ca-26b3-42f4-9bd8-21d1a9031e75", "slug": "scamfluencers", "title": "Scamfluencers", "description_plain": "Scamfluencers desc", "created_at": "2022-03-15T10:00:00Z", "updated_at": "2024-01-15T10:00:00Z", "episode_ids": ["8319b776-4153-4d22-8630-631f204a03dd", "aaaaaaaa-1111-2222-3333-444444444444"]}, "tags": [{"name": "true crime"}, {"name": "podcast"}]})JSON";
static const char* kAltcensoredPage = R"JSON(<html><head><title>AltCensored video</title></head><body>
<a href="/category/12">News &amp; Politics</a>
<p>YouTube Views: 1,234</p>
</body></html>)JSON";
static const char* kAltcensoredChannel = R"JSON(<html><head>
<meta name="altcen_title" content="Virginie Vota">
</head><body>
<a href="/channel/UCFPTO55xxHqFqkzRZHu4kcw/page/2">2</a>
</body></html>)JSON";
static const char* kAltcensoredChP1 = R"JSON(<html><body>
<a href="/watch?v=aaaa1111bbbb">one</a>
<a href="/watch?v=cccc2222dddd">two</a>
<a href="/watch?v=eeee3333ffff">three</a>
</body></html>)JSON";
static const char* kAltcensoredChP2 = R"JSON(<html><body>
</body></html>)JSON";
static const char* kJamendoTrack = R"JSON([{"id": 196219, "name": "Stories from Emona I", "artistId": 12345, "albumId": 29279, "duration": 210, "description": "Jamendo desc", "dateCreated": 1217438117, "licenseCC": ["by", "nc", "nd"], "stats": {"listenedAll": 5000, "favorited": 123, "averageNote": 4}, "tags": [{"name": "piano"}, {"name": "peaceful"}], "cover": {"album": {"size300": "https://cdn.example.com/jam/cover300.jpg", "size100": "https://cdn.example.com/jam/cover100.jpg"}}}])JSON";
static const char* kJamendoArtist = R"JSON([{"id": 12345, "name": "Maya Filipič"}])JSON";
static const char* kJamendoAlbum = R"JSON([{"id": 29279, "name": "Between two worlds"}])JSON";
static const char* kJamendoAlbumFull = R"JSON([{"id": 121486, "name": "Duck On Cover", "description": {"en": "Duck desc"}, "tracks": [{"id": 1032333}, {"id": 1032330}]}])JSON";
static const char* kBandlabPostRev = R"JSON({"revisionId": "02d7f906-fc96-ee11-b75e-000d3a428fff", "revision": {"revisionId": "02d7f906-fc96-ee11-b75e-000d3a428fff", "song": {"name": "sweet black", "picture": {"url": "https://cdn.example.com/bl/thumb.jpg"}}, "mixdown": {"file": "https://cdn.example.com/bl/song.m4a", "duration": 54.63}, "description": "composed by juanjn3737", "creator": {"name": "ender milze", "username": "ender_milze"}, "createdOn": "2023-12-10T10:00:00Z", "counters": {"plays": 100, "likes": 5, "comments": 2}, "genres": [{"name": "Lofi"}]}, "type": "Revision"})JSON";
static const char* kBandlabPostVideo = R"JSON({"id": "5cdf9036-3857-ef11-991a-6045bd36e0d9", "type": "Video", "caption": "backing vocals", "video": {"url": "https://cdn.example.com/bl/video.mp4", "duration": 44.705, "picture": {"url": "https://cdn.example.com/bl/vthumb.jpg"}, "counters": {"plays": 50, "likes": 3}}, "counters": {"comments": 1}, "creator": {"name": "auraa", "username": "marliashya"}})JSON";
static const char* kBandlabPostTrack = R"JSON({"id": "55767ac51789ea11a94c0003ffd1fc09_2f007b0a37b94ec7a69bc25ae15108a5", "type": "Track", "track": {"name": "insame", "sample": {"audioUrl": "https://cdn.example.com/bl/track.m4a", "duration": 84.03}, "picture": {"original": {"url": "https://cdn.example.com/bl/tthumb.jpg"}}}, "caption": "insame caption", "counters": {"plays": 70, "likes": 4, "comments": 1}, "creator": {"name": "Sorakime", "username": "sorakime"}, "createdOn": "2023-08-04T10:00:00Z"})JSON";
static const char* kBandlabAlbum = R"JSON({"name": "Remnants", "description": "A collection of some feel good, rock hits.", "creator": {"name": "David R Sparks", "username": "davesnothome69"}, "createdOn": "2022-10-03T10:00:00Z", "releaseDate": "2022-10-03", "picture": {"original": {"url": "https://cdn.example.com/bl/album.jpg"}}, "counters": {"likes": 10, "comments": 3, "plays": 200}, "type": "LP", "posts": [{"type": "Revision", "revision": {"revisionId": "02d7f906-fc96-ee11-b75e-000d3a428fff", "song": {"name": "sweet black", "picture": {"url": "https://cdn.example.com/bl/thumb.jpg"}}, "mixdown": {"file": "https://cdn.example.com/bl/song.m4a", "duration": 54.63}, "description": "composed by juanjn3737", "creator": {"name": "ender milze", "username": "ender_milze"}, "createdOn": "2023-12-10T10:00:00Z", "counters": {"plays": 100, "likes": 5, "comments": 2}, "genres": [{"name": "Lofi"}]}}, {"type": "Track", "id": "55767ac51789ea11a94c0003ffd1fc09_2f007b0a37b94ec7a69bc25ae15108a5", "track": {"name": "insame", "sample": {"audioUrl": "https://cdn.example.com/bl/track.m4a", "duration": 84.03}, "picture": {"original": {"url": "https://cdn.example.com/bl/tthumb.jpg"}}}, "caption": "insame caption", "counters": {"plays": 70, "likes": 4, "comments": 1}, "creator": {"name": "Sorakime", "username": "sorakime"}, "createdOn": "2023-08-04T10:00:00Z"}, {"type": "Video", "id": "5cdf9036-3857-ef11-991a-6045bd36e0d9", "caption": "backing vocals", "video": {"url": "https://cdn.example.com/bl/video.mp4", "duration": 44.705, "picture": {"url": "https://cdn.example.com/bl/vthumb.jpg"}, "counters": {"plays": 50, "likes": 3}}, "counters": {"comments": 1}, "creator": {"name": "auraa", "username": "marliashya"}}]})JSON";
static const char* kImdbPage = R"JSON(<html><head><title>IMDb</title><meta property="og:title" content="OG title"></head><body><script id="__NEXT_DATA__" type="application/json">{"props": {"pageProps": {"videoPlaybackData": {"video": {"name": {"value": "No. 2"}, "description": {"value": "IMDb video desc"}, "thumbnail": {"url": "https://cdn.example.com/imdb/thumb.jpg"}, "runtime": {"value": 152}, "playbackURLs": [{"url": "https://cdn.example.com/imdb/720.mp4", "mimeType": "video/mp4", "displayName": {"value": "720p"}, "definition": "720p"}, {"url": "https://cdn.example.com/imdb/480.mp4", "mimeType": "video/mp4", "displayName": {"value": "480p"}, "definition": "480p"}, {"url": "https://cdn.example.com/imdb/index.m3u8", "mimeType": "application/x-mpegURL", "displayName": {"value": "Auto"}, "definition": "Auto"}]}}}}}</script></body></html>)JSON";
static const char* kImdbPageNoplay = R"JSON(<html><head><title>IMDb</title></head><body><script id="__NEXT_DATA__" type="application/json">{"props": {"pageProps": {"videoPlaybackData": {"video": {"name": {"value": "Fallback title"}, "description": {"value": "Fallback desc"}, "thumbnail": {"url": "https://cdn.example.com/imdb/thumb2.jpg"}, "runtime": {"value": 100}}}}}}</script></body></html>)JSON";
static const char* kImdbVe = R"JSON([{"videoLegacyEncodings": [{"url": "https://cdn.example.com/imdb/1080.mp4", "mimeType": "video/mp4", "displayName": {"value": "1080p"}, "definition": "1080p"}, {"url": "https://cdn.example.com/imdb/360.mp4", "mimeType": "video/mp4", "displayName": {"value": "SD"}, "definition": "SD"}]}])JSON";
static const char* kImdbListPage = R"JSON(<html><head><title>IMDb list</title></head><body>
<h1 class="header">The Bourne Legacy</h1>
<div class="list-description"><p>A list of trailers, clips, and more.</p></div>
<a href="/list/ls009921623/videoplayer/vi260482329">one</a>
<a href="/list/ls009921623/videoplayer/vi260482330">two</a>
</body></html>)JSON";
static const char* kKaContentVideo = R"JSON({"data": {"contentRoute": {"listedPathData": {"content": {"youtubeId": "FlIG3TvQCBQ", "id": "716378217", "translatedTitle": "The one-time pad", "description": "The perfect cipher", "thumbnailUrls": [{"url": "https://cdn.example.com/ka/thumb.jpg"}], "duration": 176, "authorNames": ["Brit Cruise"], "dateAdded": "2012-04-11T10:00:00Z", "kaUserLicense": "cc-by-nc-sa"}}}}})JSON";
static const char* kKaContentUnit = R"JSON({"data": {"contentRoute": {"listedPathData": {"course": {"unitChildren": [{"relativeUrl": "/computing/computer-science/cryptography", "id": "x48c910b6", "translatedTitle": "Cryptography", "translatedDescription": "How have humans protected their secret messages through history?", "slug": "cryptography", "allOrderedChildren": [{"curatedChildren": [{"contentKind": "Video", "canonicalUrl": "/computing/computer-science/cryptography/crypt/v/one-time-pad", "translatedTitle": "The one-time pad"}, {"contentKind": "Article", "canonicalUrl": "/computing/computer-science/cryptography/x/article", "translatedTitle": "An article"}]}, {"curatedChildren": [{"contentKind": "Video", "canonicalUrl": "/computing/computer-science/cryptography/crypt/v/ciphers", "translatedTitle": "Ciphers"}]}]}, {"relativeUrl": "/computing/computer-science/other", "id": "x0000000", "translatedTitle": "Other", "translatedDescription": "Other desc", "slug": "other", "allOrderedChildren": []}]}}}}})JSON";
static const char* kGeniusPage = R"JSON(<html><head><title>Genius video</title></head><body>
<meta content="{&quot;video&quot;: {&quot;provider_id&quot;: &quot;6313303597112&quot;}}" itemprop="page_data">
<script>var APP_CONFIG = {"brightcove_account_id": "4863540648001", "brightcove_standard_web_player_id": "S1ZcmcOC1x"};</script>
</body></html>)JSON";
static const char* kGeniusLyricsPage = R"JSON(<html><head><title>Genius lyrics</title></head><body>
<script>window.__PRELOADED_STATE__ = JSON.parse('{"songPage": {"song": "8454545", "trackingData": [{"key": "Title", "value": "Heyy"}, {"key": "Primary Artist", "value": "Lil Baby"}]}, "entities": {"songs": {"8454545": {"media": [{"type": "video", "provider": "youtube", "url": "https://www.youtube.com/watch?v=abc123"}, {"type": "audio", "provider": "spotify", "url": "https://open.spotify.com/track/xyz"}, {"type": "audio", "provider": "soundcloud", "url": "https://soundcloud.com/lilbaby/heyy"}]}}}}');</script>
</body></html>)JSON";
static const char* kBcLegacyPlayerPage = R"JSON(<html><body><object class="BrightcoveExperience"><param name="playerKey" value="AQ~~,AAAApYJi_Ck~,GxhXCegT1Dp39ilhXuxMJxasUhVNZiil"></object></body></html>)JSON";
static const char* kBcConfig = R"JSON({"video_cloud": {"policy_key": "BCpkADawqM1BCpolicykey123"}})JSON";
static const char* kBcPlayback = R"JSON({"id": "4463358922001", "name": "Meet the man behind Popcorn Time", "description": "BC desc", "duration": 165768, "published_at": "2015-09-04T10:00:00Z", "account_id": "929656772001", "poster": "https://cdn.example.com/bc/poster_1280x720.jpg", "thumbnail": "https://cdn.example.com/bc/thumb_1280x720.jpg", "tags": ["popcorn", "time"], "sources": [{"container": "MP4", "type": "video/mp4", "src": "https://cdn.example.com/bc/720.mp4", "avg_bitrate": 2500000, "height": 720, "width": 1280, "codec": "avc1.64001f", "size": 123456}, {"container": "MP4", "type": "video/mp4", "src": "https://cdn.example.com/bc/360.mp4", "avg_bitrate": 800000, "height": 360, "width": 640, "codec": "avc1.4d401e", "size": 65432}, {"container": "M2TS", "type": "application/x-mpegURL", "src": "https://cdn.example.com/bc/index.m3u8"}, {"container": "MPD", "type": "application/dash+xml", "src": "https://cdn.example.com/bc/index.mpd"}], "text_tracks": [{"kind": "captions", "src": "https://cdn.example.com/bc/caps-en.vtt", "srclang": "en"}, {"kind": "captions", "src": "https://cdn.example.com/bc/caps-de.vtt", "label": "Deutsch"}, {"kind": "metadata", "src": "https://cdn.example.com/bc/meta.vtt", "srclang": "en"}]})JSON";
static const char* kBcPlaybackV2 = R"JSON({"id": "4463358922002", "name": "Second video", "description": "BC desc 2", "duration": 60000, "published_at": "2015-09-05T10:00:00Z", "account_id": "929656772001", "poster": "https://cdn.example.com/bc/poster2_640x360.jpg", "sources": [{"container": "MP4", "type": "video/mp4", "src": "https://cdn.example.com/bc/v2.mp4", "avg_bitrate": 1000000, "height": 360, "width": 640, "codec": "avc1.4d401e"}], "text_tracks": []})JSON";
static const char* kBcPlaylist = R"JSON({"id": "5718313430001", "name": "No Audio Playlist", "description": "BC playlist desc", "videos": [{"id": "4463358922001", "name": "Meet the man behind Popcorn Time", "description": "BC desc", "duration": 165768, "published_at": "2015-09-04T10:00:00Z", "account_id": "929656772001", "poster": "https://cdn.example.com/bc/poster_1280x720.jpg", "thumbnail": "https://cdn.example.com/bc/thumb_1280x720.jpg", "tags": ["popcorn", "time"], "sources": [{"container": "MP4", "type": "video/mp4", "src": "https://cdn.example.com/bc/720.mp4", "avg_bitrate": 2500000, "height": 720, "width": 1280, "codec": "avc1.64001f", "size": 123456}, {"container": "MP4", "type": "video/mp4", "src": "https://cdn.example.com/bc/360.mp4", "avg_bitrate": 800000, "height": 360, "width": 640, "codec": "avc1.4d401e", "size": 65432}, {"container": "M2TS", "type": "application/x-mpegURL", "src": "https://cdn.example.com/bc/index.m3u8"}, {"container": "MPD", "type": "application/dash+xml", "src": "https://cdn.example.com/bc/index.mpd"}], "text_tracks": [{"kind": "captions", "src": "https://cdn.example.com/bc/caps-en.vtt", "srclang": "en"}, {"kind": "captions", "src": "https://cdn.example.com/bc/caps-de.vtt", "label": "Deutsch"}, {"kind": "metadata", "src": "https://cdn.example.com/bc/meta.vtt", "srclang": "en"}]}, {"id": "4463358922002", "name": "Second video", "description": "BC desc 2", "duration": 60000, "published_at": "2015-09-05T10:00:00Z", "account_id": "929656772001", "poster": "https://cdn.example.com/bc/poster2_640x360.jpg", "sources": [{"container": "MP4", "type": "video/mp4", "src": "https://cdn.example.com/bc/v2.mp4", "avg_bitrate": 1000000, "height": 360, "width": 640, "codec": "avc1.4d401e"}], "text_tracks": []}]})JSON";
static const char* kTpSmil = R"JSON(<smil xmlns="http://www.w3.org/2005/SMIL21/Language">
<head><meta name="title" content="TP SMIL"/></head>
<body><switch>
<video src="https://cdn.example.com/tp/video.mp4" system-bitrate="2500000" width="1280" height="720"/>
<video src="https://cdn.example.com/tp/index.m3u8" system-bitrate="800000" width="640" height="360"/>
<video src="https://cdn.example.com/tp/video360.mp4" system-bitrate="800000" width="640" height="360"/>
</switch></body></smil>)JSON";
static const char* kTpMetadata = R"JSON({"title": "Blackberry's big, bold Z30", "description": "The Z30 is the biggest device yet.", "defaultThumbnailUrl": "https://cdn.example.com/tp/thumb.jpg", "duration": 247000, "pubDate": 1383239700000, "billingCode": "CBSI-NEW", "author": "TP Author", "categories": [{"label": "category", "name": "Tech"}], "keywords": "blackberry; z30", "ratings": [{"rating": "TV-14"}], "$seasonNumber": 2, "$episodeNumber": 5, "$show": "Tech Show", "captions": [{"src": "https://cdn.example.com/tp/caps.vtt", "lang": "en", "type": "text/vtt"}]})JSON";
static const char* kTpGuidPage = R"JSON(<html><head><title>TP guid</title></head><body>
<link href="http://link.theplatform.com/s/NnzsPC/media/guid/2410887629/2928790" type="application/smil+xml">
<script src="https://cdn.example.com/tp/first.js"></script>
<script src="https://cdn.example.com/tp/feed.js"></script>
</body></html>)JSON";
static const char* kTpFeedScript = R"JSON(var x = 1;
defaultFeedId: "msnbc_video-p-test";
)JSON";
static const char* kTpFeed = R"JSON({"entries": [{"guid": "n_hardball_5biden_140207", "plmedia$publicUrl": "http://link.theplatform.com/s/7wvmTC/media/guid/2410887629/n_hardball_5biden_140207", "media$content": [{"plfile$url": "http://link.theplatform.com/s/7wvmTC/media/guid/2410887629/n_hardball_5biden_140207?mbr=true", "plfile$duration": 467.0, "plfile$assetTypes": ["video"], "plfile$format": "MPEG4"}], "media$thumbnails": [{"plfile$url": "https://cdn.example.com/tp/feed-thumb.jpg", "plfile$width": 640, "plfile$height": 360}], "media$availableDate": 1391824260000, "media$categories": [{"media$name": "MSNBC/Issues/Democrats"}, {"media$name": "MSNBC/Issues/Elections/Election 2016"}]}]})JSON";
static const char* kSbPage = R"JSON(<html><head>
<meta property="og:title" content="SB og title">
<meta property="og:image" content="https://cdn.example.com/sb/thumb.jpg">
<meta name="rating" content="RTA-5042-1996-1400-1577-RTA">
<script type="application/ld+json">{"@context": "https://schema.org", "@type": "VideoObject", "name": "LD title", "description": "LD desc", "uploadDate": "2021-03-30T10:00:00Z", "thumbnailUrl": "https://cdn.example.com/sb/ld-thumb.jpg"}</script>
</head><body>
<h1 title="The Slut Maker HMV">The Slut Maker HMV</h1>
<div class="bottom"><p>first para</p><p>Girls getting converted into cock slaves.</p></div>
<div class="right_side"><span>11:34</span></div>
<p>1,234 plays</p>
<svg class="user">x</svg>Mindself
<a href="/profile/mindself">profile</a>
<script>
stream_url_480p = 'https://cdn.example.com/sb/480.mp4';
stream_url_720p = "https://cdn.example.com/sb/720.mp4";
stream_url_m3u8 = 'https://cdn.example.com/sb/index.m3u8';
</script>
</body></html>)JSON";
static const char* kSbPageKey = R"JSON(<html><head>
<meta property="og:title" content="SB key title">
<meta property="og:image" content="https://cdn.example.com/sb/thumb2.jpg">
</head><body>
<h1 title="Key video">Key video</h1>
<div class="bottom"><p>first para</p><p>Key desc.</p></div>
<div class="right_side"><span>5:00</span></div>
<p>99 plays</p>
<div data-streamkey="sb-stream-key-1"></div>
<script type="application/ld+json">{"@context": "https://schema.org", "@type": "VideoObject", "name": "LD key title", "uploadDate": "2022-01-01T10:00:00Z"}</script>
</body></html>)JSON";
static const char* kSbStreamJson = R"JSON({"480p": ["https://cdn.example.com/sb/k480.mp4"], "720p": "https://cdn.example.com/sb/k720.mp4", "m3u8": "https://cdn.example.com/sb/k.m3u8"})JSON";
static const char* kSbPlaylistPage = R"JSON(<html><head><title>SB playlist</title></head><body>
<h1 data-testid="playlist-title">Big Ass Titties Playlist</h1>
<a href="/ug0k-abc123/playlist/big+ass+titties">one</a>
<a href="/ug0k-def456/playlist/big+ass+titties">two</a>
</body></html>)JSON";
static const char* kTxxxVideofile = R"JSON([{"video_url": "aHR0cHM6Ly9jZG4uZXhhbXBsZS5jb20vdHgvNzIwLm1wNA==", "format": "_720p"}, {"video_url": "aHR0cHM6Ly9jZG4uZXhhbXBsZS5jb20vdHgvMzYwLm1wNA==", "format": "_360p"}, {"video_url": "", "format": "_240p"}])JSON";
static const char* kTxxxVideoinfo = R"JSON({"video": {"title": "Digital Desire - Malena Morgan", "user": {"username": "Lois Argentum"}, "duration": "11:34", "statistics": {"viewed": 100000, "likes": 500, "dislikes": 10}, "thumbsrc": "https://tn.txxx.tube/contents/videos_sources/16574000/16574965/screenshots/1.jpg"}})JSON";
static const char* kPtPage = R"JSON(<html><head><title>PornTop</title></head><body>
<script>var schemaJson = {"@context": "https://schema.org", "@type": "VideoObject", "name": "Triple Threat With Lia Lor, Malena Morgan And Dani Daniels", "description": "PT desc", "uploadDate": "2021-01-01T10:00:00Z", "thumbnailUrl": "https://tn.porntop.com/media/tn/sources/101569_1.jpg", "duration": "PT8M"};</script>
<script>window.initPlayer({"player": {"id": 1}}}, 'W3sidmlkZW9fdXJsIjogImFIUjBjSE02THk5alpHNHVaWGhoYlhCc1pTNWpiMjB2ZEhndk56SXdMbTF3TkE9PSIsICJmb3JtYXQiOiAiXzcyMHAifSwgeyJ2aWRlb191cmwiOiAiYUhSMGNITTZMeTlqWkc0dVpYaGhiWEJzWlM1amIyMHZkSGd2TXpZd0xtMXdOQT09IiwgImZvcm1hdCI6ICJfMzYwcCJ9LCB7InZpZGVvX3VybCI6ICIiLCAiZm9ybWF0IjogIl8yNDBwIn1d');</script>
</body></html>)JSON";


static bool starts_with(const std::string& s, const std::string& prefix) {
    return s.rfind(prefix, 0) == 0;
}
static bool contains(const std::string& s, const std::string& sub) {
    return s.find(sub) != std::string::npos;
}

static ExtractContext ctx_for(const Value& params = Value::object({})) {
    WebpageFetcher fetch = [](const FetchRequest& req) -> std::optional<FetchResult> {
        std::string url = req.url;
        if (auto h = url.find('#'); h != std::string::npos) url = url.substr(0, h);
        if (!req.query.empty()) {
            url += (url.find('?') == std::string::npos) ? "?" : "&";
            bool first = true;
            for (const auto& [k, v] : req.query) {
                if (!first) url += "&";
                first = false;
                url += k + "=" + v;
            }
        }
        // Spreaker
        if (starts_with(url, "https://api.spreaker.com/v2/episodes/"))
            return FetchResult{kSpreakerEpisode, url};
        if (starts_with(url, "https://api.spreaker.com/show/4652058/episodes")) {
            if (contains(url, "page=2")) return FetchResult{kSpreakerShowP2, url};
            return FetchResult{kSpreakerShowP1, url};
        }
        // Audiomack
        if (starts_with(url, "http://www.audiomack.com/api/music/url/song/"))
            return FetchResult{kAmSong, url};
        if (starts_with(url, "http://www.audiomack.com/api/music/url/album/")) {
            if (contains(url, "/0?")) return FetchResult{kAmAlbumT0, url};
            if (contains(url, "/1?")) return FetchResult{kAmAlbumT1, url};
            return FetchResult{kAmAlbumEnd, url};
        }
        // Art19
        if (starts_with(url, "https://art19.com/episodes/"))
            return FetchResult{kArt19Player, url};
        if (starts_with(url, "https://rss.art19.com/episodes/"))
            return FetchResult{kArt19Rss, url};
        if (starts_with(url, "https://art19.com/series/"))
            return FetchResult{kArt19Series, url};
        // AltCensored
        if (starts_with(url, "https://altcensored.com/channel/") && contains(url, "/page/1"))
            return FetchResult{kAltcensoredChP1, url};
        if (starts_with(url, "https://altcensored.com/channel/") && contains(url, "/page/2"))
            return FetchResult{kAltcensoredChP2, url};
        if (starts_with(url, "https://www.altcensored.com/channel/"))
            return FetchResult{kAltcensoredChannel, url};
        // group10's AltCensoredChannelIE fetches the channel page without www
        if (starts_with(url, "https://altcensored.com/channel/"))
            return FetchResult{kAltcensoredChannel, url};
        if (starts_with(url, "https://www.altcensored.com/watch"))
            return FetchResult{kAltcensoredPage, url};
        // Jamendo
        if (starts_with(url, "https://www.jamendo.com/api/tracks"))
            return FetchResult{kJamendoTrack, url};
        if (starts_with(url, "https://www.jamendo.com/api/artists"))
            return FetchResult{kJamendoArtist, url};
        if (starts_with(url, "https://www.jamendo.com/api/albums")) {
            if (contains(url, "121486")) return FetchResult{kJamendoAlbumFull, url};
            return FetchResult{kJamendoAlbum, url};
        }
        // Bandlab
        if (starts_with(url, "https://www.bandlab.com/api/v1.3/posts/04b37e88dba24967b9dac8eb8567ff39_07d7f906fc96ee11b75e000d3a428fff"))
            return FetchResult{kBandlabPostRev, url};
        if (starts_with(url, "https://www.bandlab.com/api/v1.3/posts/5cdf9036-3857-ef11-991a-6045bd36e0d9"))
            return FetchResult{kBandlabPostVideo, url};
        if (starts_with(url, "https://www.bandlab.com/api/v1.3/posts/55767ac51789ea11a94c0003ffd1fc09_2f007b0a37b94ec7a69bc25ae15108a5"))
            return FetchResult{kBandlabPostTrack, url};
        if (starts_with(url, "https://www.bandlab.com/api/v1.3/albums/89b79ea6-de42-ed11-b495-00224845aac7"))
            return FetchResult{kBandlabAlbum, url};
        // IMDb
        if (starts_with(url, "https://www.imdb.com/video/vi2524815897"))
            return FetchResult{kImdbPage, url};
        if (starts_with(url, "https://www.imdb.com/video/vi9999999999"))
            return FetchResult{kImdbPageNoplay, url};
        if (starts_with(url, "https://www.imdb.com/ve/data/VIDEO_PLAYBACK_DATA"))
            return FetchResult{kImdbVe, url};
        if (starts_with(url, "https://www.imdb.com/list/ls009921623/"))
            return FetchResult{kImdbListPage, url};
        // Khan Academy
        if (starts_with(url, "https://www.khanacademy.org/api/internal/graphql/ContentForPath")) {
            if (contains(url, "one-time-pad")) return FetchResult{kKaContentVideo, url};
            return FetchResult{kKaContentUnit, url};
        }
        // Genius
        if (starts_with(url, "https://genius.com/videos/"))
            return FetchResult{kGeniusPage, url};
        if (starts_with(url, "https://genius.com/Lil-baby-heyy-lyrics"))
            return FetchResult{kGeniusLyricsPage, url};
        // Brightcove
        if (starts_with(url, "https://link.brightcove.com/services/player/bcpid1654948606001"))
            return FetchResult{kBcLegacyPlayerPage, url};
        if (starts_with(url, "https://players.brightcove.net/") && contains(url, "/config.json"))
            return FetchResult{kBcConfig, url};
        if (starts_with(url, "https://edge.api.brightcove.com/playback/v1/accounts/929656772001/videos/4463358922001"))
            return FetchResult{kBcPlayback, url};
        if (contains(url, "/playlists/5718313430001") && contains(url, "edge.api.brightcove.com"))
            return FetchResult{kBcPlaylist, url};
        // ThePlatform
        if (contains(url, "link.theplatform.com/s/dJ5BDC/e9I_cZgTgIPd")) {
            if (contains(url, "format=preview")) return FetchResult{kTpMetadata, url};
            return FetchResult{kTpSmil, url};
        }
        if (contains(url, "link.theplatform.com/s/7wvmTC/media/guid/2410887629/n_hardball_5biden_140207")) {
            if (contains(url, "format=preview")) return FetchResult{kTpMetadata, url};
            return FetchResult{kTpSmil, url};
        }
        if (contains(url, "link.theplatform.com/s/7wvmTC/n_hardball_5biden_140207")) {
            if (contains(url, "format=preview")) return FetchResult{kTpMetadata, url};
            return FetchResult{kTpSmil, url};
        }
        if (contains(url, "link.theplatform.com/s/NnzsPC/media/guid/2410887629/2928790")) {
            if (contains(url, "format=preview")) return FetchResult{kTpMetadata, url};
            return FetchResult{kTpSmil, url};
        }
        if (starts_with(url, "https://cdn.example.com/tp/first.js"))
            return FetchResult{"var first = 1;", url};
        if (starts_with(url, "https://cdn.example.com/tp/feed.js"))
            return FetchResult{kTpFeedScript, url};
        if (starts_with(url, "http://player.theplatform.com/p/NnzsPC/onsite_universal/select/media/guid/2410887629/2928790"))
            return FetchResult{kTpGuidPage, url};
        if (contains(url, "feed.theplatform.com/f/7wvmTC/msnbc_video-p-test"))
            return FetchResult{kTpFeed, url};
        // SpankBang
        if (starts_with(url, "https://spankbang.com/api/videos/stream"))
            return FetchResult{kSbStreamJson, url};
        if (starts_with(url, "https://spankbang.com/56b3d/video/"))
            return FetchResult{kSbPage, url};
        if (starts_with(url, "https://spankbang.com/9ab12/video/"))
            return FetchResult{kSbPageKey, url};
        if (starts_with(url, "https://spankbang.com/ug0k/playlist/"))
            return FetchResult{kSbPlaylistPage, url};
        // Txxx / PornTop
        if (starts_with(url, "https://txxx.com/api/videofile.php"))
            return FetchResult{kTxxxVideofile, url};
        if (starts_with(url, "https://txxx.com/api/json/video/"))
            return FetchResult{kTxxxVideoinfo, url};
        if (starts_with(url, "https://porntop.com/video/101569/"))
            return FetchResult{kPtPage, url};
        if (starts_with(url, "https://cdn.example.com/")) {
            if (contains(url, ".m3u8")) return FetchResult{kM3u8Master, url};
            if (contains(url, ".mpd")) return FetchResult{kMpd, url};
            return FetchResult{"", url};
        }
        if (contains(url, ".m3u8")) return FetchResult{kM3u8Master, url};
        if (contains(url, ".mpd")) return FetchResult{kMpd, url};
        return std::nullopt;
    };
    return make_context(fetch, params);
}

static const Value* getf(const Value& v, const char* key) { return v.find(key); }
static std::string strf(const Value& v, const char* key) {
    const Value* f = v.find(key);
    return (f && f->is_string()) ? f->as_string() : std::string();
}
static double numf(const Value& v, const char* key) {
    const Value* f = v.find(key);
    return (f && f->is_number()) ? f->as_number() : -1;
}
static int boolf(const Value& v, const char* key) {
    const Value* f = v.find(key);
    if (!f) return -1;
    if (f->is_bool()) return f->as_bool() ? 1 : 0;
    return -1;
}
static size_t arr_size(const Value& v, const char* key) {
    const Value* f = v.find(key);
    return (f && f->is_array()) ? f->as_array().size() : 0;
}
static std::string arr_str(const Value& v, const char* key, size_t i) {
    const Value* f = v.find(key);
    if (!f || !f->is_array() || i >= f->as_array().size()) return std::string("\x01");
    const Value& e = f->as_array()[i];
    return e.is_string() ? e.as_string() : std::string("\x01");
}
static std::string fmt_id(const Value& info, size_t i) {
    const Value* f = getf(info, "formats");
    if (!f || !f->is_array() || i >= f->as_array().size()) return std::string("\x01");
    return strf(f->as_array()[i], "format_id");
}
static std::string fmt_url(const Value& info, size_t i) {
    const Value* f = getf(info, "formats");
    if (!f || !f->is_array() || i >= f->as_array().size()) return std::string("\x01");
    return strf(f->as_array()[i], "url");
}
static std::string fmt_str(const Value& info, size_t i, const char* key) {
    const Value* f = getf(info, "formats");
    if (!f || !f->is_array() || i >= f->as_array().size()) return std::string("\x01");
    return strf(f->as_array()[i], key);
}
static double fmt_num(const Value& info, size_t i, const char* key) {
    const Value* f = getf(info, "formats");
    if (!f || !f->is_array() || i >= f->as_array().size()) return -1;
    return numf(f->as_array()[i], key);
}
static int fmt_bool(const Value& info, size_t i, const char* key) {
    const Value* f = getf(info, "formats");
    if (!f || !f->is_array() || i >= f->as_array().size()) return -1;
    const Value* v = f->as_array()[i].find(key);
    if (!v) return -1;
    if (v->is_bool()) return v->as_bool() ? 1 : 0;
    return -1;
}
static std::string fmt_hdr(const Value& info, size_t i, const char* key) {
    const Value* f = getf(info, "formats");
    if (!f || !f->is_array() || i >= f->as_array().size()) return std::string("\x01");
    const Value* h = f->as_array()[i].find("http_headers");
    if (!h || !h->is_object()) return std::string("\x01");
    return strf(*h, key);
}
static std::string entry_str(const Value& info, size_t i, const char* key) {
    const Value* e = getf(info, "entries");
    if (!e || !e->is_array() || i >= e->as_array().size()) return std::string("\x01");
    return strf(e->as_array()[i], key);
}
static double entry_num(const Value& info, size_t i, const char* key) {
    const Value* e = getf(info, "entries");
    if (!e || !e->is_array() || i >= e->as_array().size()) return -1;
    return numf(e->as_array()[i], key);
}
static std::string thumb_url(const Value& info, size_t i) {
    const Value* f = getf(info, "thumbnails");
    if (!f || !f->is_array() || i >= f->as_array().size()) return std::string("\x01");
    return strf(f->as_array()[i], "url");
}
static double thumb_num(const Value& info, size_t i, const char* key) {
    const Value* f = getf(info, "thumbnails");
    if (!f || !f->is_array() || i >= f->as_array().size()) return -1;
    return numf(f->as_array()[i], key);
}
static std::string thumb_str(const Value& info, size_t i, const char* key) {
    const Value* f = getf(info, "thumbnails");
    if (!f || !f->is_array() || i >= f->as_array().size()) return std::string("\x01");
    return strf(f->as_array()[i], key);
}
static bool subs_has(const Value& info, const char* key) {
    const Value* f = getf(info, "subtitles");
    return f && f->is_object() && f->find(key) != nullptr;
}
static std::string subs_url(const Value& info, const char* lang, size_t i = 0) {
    const Value* f = getf(info, "subtitles");
    if (!f || !f->is_object()) return std::string("\x01");
    const Value* arr = f->find(lang);
    if (!arr || !arr->is_array() || i >= arr->as_array().size()) return std::string("\x01");
    return strf(arr->as_array()[i], "url");
}
static std::string subs_str(const Value& info, const char* lang, size_t i, const char* key) {
    const Value* f = getf(info, "subtitles");
    if (!f || !f->is_object()) return std::string("\x01");
    const Value* arr = f->find(lang);
    if (!arr || !arr->is_array() || i >= arr->as_array().size()) return std::string("\x01");
    return strf(arr->as_array()[i], key);
}


int main() {
    auto ctx = ctx_for();

    {
        auto info = extract_url("https://www.spreaker.com/episode/grunge-music-origins-the-raw-sound-that-defined-a-generation--60269615", ctx);
        CHECK_EQ(numf(info, "comment_count"), 7);
        CHECK_EQ(strf(info, "container"), "mp3");
        CHECK_EQ(strf(info, "creator"), "Katie Brown 2");
        CHECK_EQ(strf(info, "description"), "Spreaker desc");
        CHECK_EQ(strf(info, "display_id"), "grunge-music-origins-the-raw-sound-that-");
        CHECK_NEAR(numf(info, "duration"), 818.83, 0.001);
        CHECK_EQ(strf(info, "ext"), "mp3");
        CHECK_EQ(strf(info, "extractor_key"), "Spreaker");
        CHECK_EQ(strf(info, "format"), "MPEG Layer 3");
        CHECK_EQ(strf(info, "format_id"), "mp3");
        CHECK_EQ(strf(info, "id"), "60269615");
        CHECK_EQ(numf(info, "like_count"), 56);
        CHECK_EQ(strf(info, "series"), "90s Grunge");
        CHECK_EQ(numf(info, "timestamp"), 1717495200);
        CHECK_EQ(strf(info, "title"), "Grunge Music Origins - The Raw Sound that Defined a Generation");
        CHECK_EQ(strf(info, "uploader"), "Katie Brown 2");
        CHECK_EQ(strf(info, "uploader_id"), "17733249");
        CHECK_EQ(strf(info, "url"), "https://cdn.example.com/sp/ep.mp3");
        CHECK_EQ(numf(info, "view_count"), 1234);
        CHECK_EQ(arr_size(info, "thumbnails"), 3u);
        CHECK_EQ(thumb_url(info, 0), "https://cdn.example.com/sp/thumb.jpg");
        CHECK_EQ(thumb_url(info, 1), "https://cdn.example.com/sp/thumb-m.jpg");
        CHECK_EQ(thumb_url(info, 2), "https://cdn.example.com/sp/thumb-s.jpg");
    }
    {
        auto info = extract_url("https://api.spreaker.com/show/4652058", ctx);
        CHECK_EQ(strf(info, "_type"), "playlist");
        CHECK_EQ(strf(info, "id"), "4652058");
        CHECK_EQ(arr_size(info, "entries"), 3u);
        const Value* entries_arr_0 = getf(info, "entries");
        if (entries_arr_0 && entries_arr_0->is_array() && entries_arr_0->as_array().size() > 0u) {
            const Value& e0_0 = entries_arr_0->as_array()[0];
            CHECK_EQ(numf(e0_0, "comment_count"), 7);
            CHECK_EQ(strf(e0_0, "container"), "mp3");
            CHECK_EQ(strf(e0_0, "creator"), "Katie Brown 2");
            CHECK_EQ(strf(e0_0, "description"), "Spreaker desc");
            CHECK_EQ(strf(e0_0, "display_id"), "grunge-music-origins-the-raw-sound-that-");
            CHECK_NEAR(numf(e0_0, "duration"), 818.83, 0.001);
            CHECK_EQ(strf(e0_0, "ext"), "mp3");
            CHECK_EQ(strf(e0_0, "extractor_key"), "Spreaker");
            CHECK_EQ(strf(e0_0, "format"), "MPEG Layer 3");
            CHECK_EQ(strf(e0_0, "format_id"), "mp3");
            CHECK_EQ(strf(e0_0, "id"), "60269615");
            CHECK_EQ(numf(e0_0, "like_count"), 56);
            CHECK_EQ(strf(e0_0, "series"), "90s Grunge");
            CHECK_EQ(numf(e0_0, "timestamp"), 1717495200);
            CHECK_EQ(strf(e0_0, "title"), "Ep one");
            CHECK_EQ(strf(e0_0, "uploader"), "Katie Brown 2");
            CHECK_EQ(strf(e0_0, "uploader_id"), "17733249");
            CHECK_EQ(strf(e0_0, "url"), "https://cdn.example.com/sp/ep.mp3");
            CHECK_EQ(numf(e0_0, "view_count"), 1234);
            CHECK_EQ(arr_size(e0_0, "thumbnails"), 3u);
            CHECK_EQ(thumb_url(e0_0, 0), "https://cdn.example.com/sp/thumb.jpg");
            CHECK_EQ(thumb_url(e0_0, 1), "https://cdn.example.com/sp/thumb-m.jpg");
            CHECK_EQ(thumb_url(e0_0, 2), "https://cdn.example.com/sp/thumb-s.jpg");
        }
        if (entries_arr_0 && entries_arr_0->is_array() && entries_arr_0->as_array().size() > 1u) {
            const Value& e0_1 = entries_arr_0->as_array()[1];
            CHECK_EQ(numf(e0_1, "comment_count"), 7);
            CHECK_EQ(strf(e0_1, "container"), "mp3");
            CHECK_EQ(strf(e0_1, "creator"), "Katie Brown 2");
            CHECK_EQ(strf(e0_1, "description"), "Spreaker desc");
            CHECK_EQ(strf(e0_1, "display_id"), "grunge-music-origins-the-raw-sound-that-");
            CHECK_NEAR(numf(e0_1, "duration"), 818.83, 0.001);
            CHECK_EQ(strf(e0_1, "ext"), "mp3");
            CHECK_EQ(strf(e0_1, "extractor_key"), "Spreaker");
            CHECK_EQ(strf(e0_1, "format"), "MPEG Layer 3");
            CHECK_EQ(strf(e0_1, "format_id"), "mp3");
            CHECK_EQ(strf(e0_1, "id"), "60269616");
            CHECK_EQ(numf(e0_1, "like_count"), 56);
            CHECK_EQ(strf(e0_1, "series"), "90s Grunge");
            CHECK_EQ(numf(e0_1, "timestamp"), 1717495200);
            CHECK_EQ(strf(e0_1, "title"), "Ep two");
            CHECK_EQ(strf(e0_1, "uploader"), "Katie Brown 2");
            CHECK_EQ(strf(e0_1, "uploader_id"), "17733249");
            CHECK_EQ(strf(e0_1, "url"), "https://cdn.example.com/sp/ep.mp3");
            CHECK_EQ(numf(e0_1, "view_count"), 1234);
            CHECK_EQ(arr_size(e0_1, "thumbnails"), 3u);
            CHECK_EQ(thumb_url(e0_1, 0), "https://cdn.example.com/sp/thumb.jpg");
            CHECK_EQ(thumb_url(e0_1, 1), "https://cdn.example.com/sp/thumb-m.jpg");
            CHECK_EQ(thumb_url(e0_1, 2), "https://cdn.example.com/sp/thumb-s.jpg");
        }
        if (entries_arr_0 && entries_arr_0->is_array() && entries_arr_0->as_array().size() > 2u) {
            const Value& e0_2 = entries_arr_0->as_array()[2];
            CHECK_EQ(numf(e0_2, "comment_count"), 7);
            CHECK_EQ(strf(e0_2, "container"), "mp3");
            CHECK_EQ(strf(e0_2, "creator"), "Katie Brown 2");
            CHECK_EQ(strf(e0_2, "description"), "Spreaker desc");
            CHECK_EQ(strf(e0_2, "display_id"), "grunge-music-origins-the-raw-sound-that-");
            CHECK_NEAR(numf(e0_2, "duration"), 818.83, 0.001);
            CHECK_EQ(strf(e0_2, "ext"), "mp3");
            CHECK_EQ(strf(e0_2, "extractor_key"), "Spreaker");
            CHECK_EQ(strf(e0_2, "format"), "MPEG Layer 3");
            CHECK_EQ(strf(e0_2, "format_id"), "mp3");
            CHECK_EQ(strf(e0_2, "id"), "60269617");
            CHECK_EQ(numf(e0_2, "like_count"), 56);
            CHECK_EQ(strf(e0_2, "series"), "90s Grunge");
            CHECK_EQ(numf(e0_2, "timestamp"), 1717495200);
            CHECK_EQ(strf(e0_2, "title"), "Ep three");
            CHECK_EQ(strf(e0_2, "uploader"), "Katie Brown 2");
            CHECK_EQ(strf(e0_2, "uploader_id"), "17733249");
            CHECK_EQ(strf(e0_2, "url"), "https://cdn.example.com/sp/ep.mp3");
            CHECK_EQ(numf(e0_2, "view_count"), 1234);
            CHECK_EQ(arr_size(e0_2, "thumbnails"), 3u);
            CHECK_EQ(thumb_url(e0_2, 0), "https://cdn.example.com/sp/thumb.jpg");
            CHECK_EQ(thumb_url(e0_2, 1), "https://cdn.example.com/sp/thumb-m.jpg");
            CHECK_EQ(thumb_url(e0_2, 2), "https://cdn.example.com/sp/thumb-s.jpg");
        }
    }
    {
        auto info = extract_url("http://www.audiomack.com/song/roosh-williams/extraordinary", ctx);
        CHECK_EQ(strf(info, "id"), "310086");
        CHECK_EQ(strf(info, "title"), "Extraordinary");
        CHECK_EQ(strf(info, "uploader"), "Roosh Williams");
        CHECK_EQ(strf(info, "url"), "https://cdn.example.com/am/song.mp3");
    }
    {
        auto info = extract_url("http://www.audiomack.com/album/flytunezcom/tha-tour-part-2-mixtape", ctx);
        CHECK_EQ(strf(info, "_type"), "playlist");
        CHECK_EQ(strf(info, "id"), "812251");
        CHECK_EQ(strf(info, "title"), "Tha Tour: Part 2 (Official Mixtape)");
        CHECK_EQ(arr_size(info, "entries"), 2u);
        const Value* entries_arr_0 = getf(info, "entries");
        if (entries_arr_0 && entries_arr_0->is_array() && entries_arr_0->as_array().size() > 0u) {
            const Value& e0_0 = entries_arr_0->as_array()[0];
            CHECK_EQ(strf(e0_0, "id"), "900001");
            CHECK_EQ(strf(e0_0, "title"), "Track One");
            CHECK_EQ(strf(e0_0, "uploader"), "Fly Tunes");
            CHECK_EQ(strf(e0_0, "url"), "https://cdn.example.com/am/t1.mp3");
        }
        if (entries_arr_0 && entries_arr_0->is_array() && entries_arr_0->as_array().size() > 1u) {
            const Value& e0_1 = entries_arr_0->as_array()[1];
            CHECK_EQ(strf(e0_1, "id"), "900002");
            CHECK_EQ(strf(e0_1, "title"), "Track Two");
            CHECK_EQ(strf(e0_1, "uploader"), "Fly Tunes");
            CHECK_EQ(strf(e0_1, "url"), "https://cdn.example.com/am/t2.mp3");
        }
    }
    {
        auto info = extract_url("https://rss.art19.com/episodes/5ba1413c-48b8-472b-9cc3-cfd952340bdb.mp3", ctx);
        CHECK_EQ(strf(info, "description"), "Art19 rss desc");
        CHECK_NEAR(numf(info, "duration"), 527.4, 0.001);
        CHECK_EQ(strf(info, "episode_id"), "5ba1413c-48b8-472b-9cc3-cfd952340bdb");
        CHECK_EQ(numf(info, "episode_number"), 582);
        CHECK_EQ(strf(info, "id"), "5ba1413c-48b8-472b-9cc3-cfd952340bdb");
        CHECK_EQ(numf(info, "modified_timestamp"), 1705917600);
        CHECK_EQ(numf(info, "release_timestamp"), 1705917600);
        CHECK_EQ(strf(info, "season"), "Season 6");
        CHECK_EQ(strf(info, "season_id"), "season-uuid-1");
        CHECK_EQ(numf(info, "season_number"), 6);
        CHECK_EQ(strf(info, "series"), "The Daily Briefing");
        CHECK_EQ(strf(info, "series_id"), "ed52a0ab-08b1-4def-8afc-549e4d93296d");
        CHECK_EQ(strf(info, "thumbnail"), "https://cdn.example.com/art19/cover.jpg");
        CHECK_EQ(numf(info, "timestamp"), 1705917600);
        CHECK_EQ(strf(info, "title"), "Why Did DeSantis Drop Out? (RSS)");
        CHECK_EQ(arr_size(info, "formats"), 3u);
        CHECK_EQ(fmt_str(info, 0, "format_id"), "direct");
        CHECK_EQ(fmt_str(info, 0, "url"), "https://rss.art19.com/episodes/5ba1413c-48b8-472b-9cc3-cfd952340bdb.mp3");
        CHECK_EQ(fmt_str(info, 0, "vcodec"), "none");
        CHECK_EQ(fmt_str(info, 0, "acodec"), "mp3");
        CHECK_EQ(fmt_str(info, 1, "format_id"), "mp3");
        CHECK_EQ(fmt_str(info, 1, "url"), "https://cdn.example.com/art19/ep.mp3");
        CHECK_EQ(fmt_num(info, 1, "quality"), -1);
        CHECK_EQ(fmt_str(info, 1, "vcodec"), "none");
        CHECK_EQ(fmt_str(info, 1, "acodec"), "mp3");
        CHECK_EQ(fmt_str(info, 2, "format_id"), "ogg");
        CHECK_EQ(fmt_str(info, 2, "url"), "https://cdn.example.com/art19/ep.ogg");
        CHECK_EQ(fmt_num(info, 2, "quality"), -2);
        CHECK_EQ(fmt_str(info, 2, "vcodec"), "none");
        CHECK_EQ(fmt_str(info, 2, "acodec"), "ogg");
    }
    {
        auto info = extract_url("https://www.art19.com/shows/scamfluencers", ctx);
        CHECK_EQ(strf(info, "_type"), "playlist");
        CHECK_EQ(strf(info, "description"), "Scamfluencers desc");
        CHECK_EQ(strf(info, "display_id"), "scamfluencers");
        CHECK_EQ(strf(info, "id"), "d3c9b8ca-26b3-42f4-9bd8-21d1a9031e75");
        CHECK_EQ(numf(info, "modified_timestamp"), 1705312800);
        CHECK_EQ(arr_size(info, "tags"), 2u);
        CHECK_EQ(arr_str(info, "tags", 0), "true crime");
        CHECK_EQ(arr_str(info, "tags", 1), "podcast");
        CHECK_EQ(numf(info, "timestamp"), 1647338400);
        CHECK_EQ(strf(info, "title"), "Scamfluencers");
        CHECK_EQ(arr_size(info, "entries"), 2u);
        const Value* entries_arr_0 = getf(info, "entries");
        if (entries_arr_0 && entries_arr_0->is_array() && entries_arr_0->as_array().size() > 0u) {
            const Value& e0_0 = entries_arr_0->as_array()[0];
            CHECK_EQ(strf(e0_0, "_type"), "url");
            CHECK_EQ(strf(e0_0, "ie_key"), "Art19");
            CHECK_EQ(strf(e0_0, "url"), "https://rss.art19.com/episodes/8319b776-4153-4d22-8630-631f204a03dd.mp3");
        }
        if (entries_arr_0 && entries_arr_0->is_array() && entries_arr_0->as_array().size() > 1u) {
            const Value& e0_1 = entries_arr_0->as_array()[1];
            CHECK_EQ(strf(e0_1, "_type"), "url");
            CHECK_EQ(strf(e0_1, "ie_key"), "Art19");
            CHECK_EQ(strf(e0_1, "url"), "https://rss.art19.com/episodes/aaaaaaaa-1111-2222-3333-444444444444.mp3");
        }
    }
    {
        auto info = extract_url("https://www.altcensored.com/watch?v=k0srjLSkga8", ctx);
        CHECK_EQ(strf(info, "_type"), "url_transparent");
        CHECK_EQ(arr_size(info, "categories"), 1u);
        CHECK_EQ(arr_str(info, "categories", 0), "News & Politics");
        CHECK_EQ(strf(info, "ie_key"), "ArchiveOrg");
        CHECK_EQ(strf(info, "url"), "https://archive.org/details/youtube-k0srjLSkga8");
        CHECK_EQ(numf(info, "view_count"), 1234);
    }
    {
        auto info = extract_url("https://www.altcensored.com/channel/UCFPTO55xxHqFqkzRZHu4kcw", ctx);
        CHECK_EQ(strf(info, "_type"), "playlist");
        CHECK_EQ(strf(info, "id"), "UCFPTO55xxHqFqkzRZHu4kcw");
        CHECK_EQ(strf(info, "title"), "Virginie Vota");
        CHECK_EQ(arr_size(info, "entries"), 3u);
        const Value* entries_arr_0 = getf(info, "entries");
        if (entries_arr_0 && entries_arr_0->is_array() && entries_arr_0->as_array().size() > 0u) {
            const Value& e0_0 = entries_arr_0->as_array()[0];
            CHECK_EQ(strf(e0_0, "_type"), "url");
            CHECK_EQ(strf(e0_0, "ie_key"), "AltCensored");
            CHECK_EQ(strf(e0_0, "url"), "https://www.altcensored.com/watch?v=aaaa1111bbbb");
        }
        if (entries_arr_0 && entries_arr_0->is_array() && entries_arr_0->as_array().size() > 1u) {
            const Value& e0_1 = entries_arr_0->as_array()[1];
            CHECK_EQ(strf(e0_1, "_type"), "url");
            CHECK_EQ(strf(e0_1, "ie_key"), "AltCensored");
            CHECK_EQ(strf(e0_1, "url"), "https://www.altcensored.com/watch?v=cccc2222dddd");
        }
        if (entries_arr_0 && entries_arr_0->is_array() && entries_arr_0->as_array().size() > 2u) {
            const Value& e0_2 = entries_arr_0->as_array()[2];
            CHECK_EQ(strf(e0_2, "_type"), "url");
            CHECK_EQ(strf(e0_2, "ie_key"), "AltCensored");
            CHECK_EQ(strf(e0_2, "url"), "https://www.altcensored.com/watch?v=eeee3333ffff");
        }
    }
    {
        auto info = extract_url("https://www.jamendo.com/track/196219/stories-from-emona-i", ctx);
        CHECK_EQ(strf(info, "album"), "Between two worlds");
        CHECK_EQ(strf(info, "artist"), "Maya Filipič");
        CHECK_EQ(numf(info, "average_rating"), 4);
        CHECK_EQ(strf(info, "description"), "Jamendo desc");
        CHECK_EQ(strf(info, "display_id"), "stories-from-emona-i");
        CHECK_EQ(numf(info, "duration"), 210);
        CHECK_EQ(strf(info, "id"), "196219");
        CHECK_EQ(strf(info, "license"), "by-nc-nd");
        CHECK_EQ(numf(info, "like_count"), 123);
        CHECK_EQ(arr_size(info, "tags"), 2u);
        CHECK_EQ(arr_str(info, "tags", 0), "piano");
        CHECK_EQ(arr_str(info, "tags", 1), "peaceful");
        CHECK_EQ(numf(info, "timestamp"), 1217438117);
        CHECK_EQ(strf(info, "title"), "Stories from Emona I");
        CHECK_EQ(strf(info, "track"), "Stories from Emona I");
        CHECK_EQ(numf(info, "view_count"), 5000);
        CHECK_EQ(arr_size(info, "thumbnails"), 2u);
        CHECK_EQ(thumb_url(info, 0), "https://cdn.example.com/jam/cover300.jpg");
        CHECK_EQ(thumb_num(info, 0, "width"), 300);
        CHECK_EQ(thumb_num(info, 0, "height"), 300);
        CHECK_EQ(thumb_str(info, 0, "id"), "size300");
        CHECK_EQ(thumb_url(info, 1), "https://cdn.example.com/jam/cover100.jpg");
        CHECK_EQ(thumb_num(info, 1, "width"), 100);
        CHECK_EQ(thumb_num(info, 1, "height"), 100);
        CHECK_EQ(thumb_str(info, 1, "id"), "size100");
        CHECK_EQ(arr_size(info, "formats"), 4u);
        CHECK_EQ(fmt_str(info, 0, "format_id"), "mp31");
        CHECK_EQ(fmt_str(info, 0, "url"), "https://mp3l.jamendo.com/?trackid=196219&format=mp31&from=app-97dab294");
        CHECK_EQ(fmt_str(info, 0, "ext"), "mp3");
        CHECK_EQ(fmt_num(info, 0, "quality"), 0);
        CHECK_EQ(fmt_str(info, 1, "format_id"), "mp32");
        CHECK_EQ(fmt_str(info, 1, "url"), "https://mp3d.jamendo.com/?trackid=196219&format=mp32&from=app-97dab294");
        CHECK_EQ(fmt_str(info, 1, "ext"), "mp3");
        CHECK_EQ(fmt_num(info, 1, "quality"), 1);
        CHECK_EQ(fmt_str(info, 2, "format_id"), "ogg1");
        CHECK_EQ(fmt_str(info, 2, "url"), "https://ogg.jamendo.com/?trackid=196219&format=ogg1&from=app-97dab294");
        CHECK_EQ(fmt_str(info, 2, "ext"), "ogg");
        CHECK_EQ(fmt_num(info, 2, "quality"), 2);
        CHECK_EQ(fmt_str(info, 3, "format_id"), "flac");
        CHECK_EQ(fmt_str(info, 3, "url"), "https://flac.jamendo.com/?trackid=196219&format=flac&from=app-97dab294");
        CHECK_EQ(fmt_str(info, 3, "ext"), "flac");
        CHECK_EQ(fmt_num(info, 3, "quality"), 3);
    }
    {
        auto info = extract_url("https://www.jamendo.com/album/121486/duck-on-cover", ctx);
        CHECK_EQ(strf(info, "_type"), "playlist");
        CHECK_EQ(strf(info, "description"), "Duck desc");
        CHECK_EQ(strf(info, "id"), "121486");
        CHECK_EQ(strf(info, "title"), "Duck On Cover");
        CHECK_EQ(arr_size(info, "entries"), 2u);
        const Value* entries_arr_0 = getf(info, "entries");
        if (entries_arr_0 && entries_arr_0->is_array() && entries_arr_0->as_array().size() > 0u) {
            const Value& e0_0 = entries_arr_0->as_array()[0];
            CHECK_EQ(strf(e0_0, "_type"), "url_transparent");
            CHECK_EQ(strf(e0_0, "album"), "Duck On Cover");
            CHECK_EQ(strf(e0_0, "id"), "1032333");
            CHECK_EQ(strf(e0_0, "ie_key"), "Jamendo");
            CHECK_EQ(strf(e0_0, "url"), "https://www.jamendo.com/track/1032333");
        }
        if (entries_arr_0 && entries_arr_0->is_array() && entries_arr_0->as_array().size() > 1u) {
            const Value& e0_1 = entries_arr_0->as_array()[1];
            CHECK_EQ(strf(e0_1, "_type"), "url_transparent");
            CHECK_EQ(strf(e0_1, "album"), "Duck On Cover");
            CHECK_EQ(strf(e0_1, "id"), "1032330");
            CHECK_EQ(strf(e0_1, "ie_key"), "Jamendo");
            CHECK_EQ(strf(e0_1, "url"), "https://www.jamendo.com/track/1032330");
        }
    }
    {
        auto info = extract_url("https://www.bandlab.com/track/04b37e88dba24967b9dac8eb8567ff39_07d7f906fc96ee11b75e000d3a428fff", ctx);
        CHECK_EQ(numf(info, "comment_count"), 2);
        CHECK_EQ(strf(info, "description"), "composed by juanjn3737");
        CHECK_NEAR(numf(info, "duration"), 54.63, 0.001);
        CHECK_EQ(strf(info, "extractor_key"), "Bandlab");
        CHECK_EQ(arr_size(info, "genres"), 1u);
        CHECK_EQ(arr_str(info, "genres", 0), "Lofi");
        CHECK_EQ(strf(info, "id"), "02d7f906-fc96-ee11-b75e-000d3a428fff");
        CHECK_EQ(numf(info, "like_count"), 5);
        CHECK_EQ(strf(info, "media_type"), "revision");
        CHECK_EQ(strf(info, "thumbnail"), "https://cdn.example.com/bl/thumb.jpg");
        CHECK_EQ(numf(info, "timestamp"), 1702202400);
        CHECK_EQ(strf(info, "title"), "sweet black");
        CHECK_EQ(strf(info, "track"), "sweet black");
        CHECK_EQ(strf(info, "uploader"), "ender milze");
        CHECK_EQ(strf(info, "uploader_id"), "ender_milze");
        CHECK_EQ(strf(info, "url"), "https://cdn.example.com/bl/song.m4a");
        CHECK_EQ(strf(info, "vcodec"), "none");
        CHECK_EQ(numf(info, "view_count"), 100);
        CHECK_EQ(strf(info, "webpage_url"), "https://www.bandlab.com/track/04b37e88dba24967b9dac8eb8567ff39_07d7f906fc96ee11b75e000d3a428fff");
    }
    {
        auto info = extract_url("https://www.bandlab.com/post/5cdf9036-3857-ef11-991a-6045bd36e0d9", ctx);
        CHECK_EQ(numf(info, "comment_count"), 1);
        CHECK_EQ(strf(info, "description"), "backing vocals");
        CHECK_NEAR(numf(info, "duration"), 44.705, 0.001);
        CHECK_EQ(strf(info, "extractor_key"), "Bandlab");
        CHECK_EQ(strf(info, "id"), "5cdf9036-3857-ef11-991a-6045bd36e0d9");
        CHECK_EQ(numf(info, "like_count"), 3);
        CHECK_EQ(strf(info, "media_type"), "video");
        CHECK_EQ(strf(info, "thumbnail"), "https://cdn.example.com/bl/vthumb.jpg");
        CHECK_EQ(strf(info, "title"), "backing vocals");
        CHECK_EQ(strf(info, "uploader"), "auraa");
        CHECK_EQ(strf(info, "uploader_id"), "marliashya");
        CHECK_EQ(strf(info, "url"), "https://cdn.example.com/bl/video.mp4");
        CHECK_EQ(numf(info, "view_count"), 50);
        CHECK_EQ(strf(info, "webpage_url"), "https://www.bandlab.com/post/5cdf9036-3857-ef11-991a-6045bd36e0d9");
    }
    {
        auto info = extract_url("https://www.bandlab.com/track/55767ac51789ea11a94c0003ffd1fc09_2f007b0a37b94ec7a69bc25ae15108a5", ctx);
        CHECK_EQ(numf(info, "comment_count"), 1);
        CHECK_EQ(strf(info, "description"), "insame caption");
        CHECK_NEAR(numf(info, "duration"), 84.03, 0.001);
        CHECK_EQ(strf(info, "extractor_key"), "Bandlab");
        CHECK_EQ(strf(info, "id"), "55767ac51789ea11a94c0003ffd1fc09_2f007b0a37b94ec7a69bc25ae15108a5");
        CHECK_EQ(numf(info, "like_count"), 4);
        CHECK_EQ(strf(info, "media_type"), "track");
        CHECK_EQ(numf(info, "timestamp"), 1691143200);
        CHECK_EQ(strf(info, "title"), "insame");
        CHECK_EQ(strf(info, "track"), "insame");
        CHECK_EQ(strf(info, "uploader"), "Sorakime");
        CHECK_EQ(strf(info, "uploader_id"), "sorakime");
        CHECK_EQ(strf(info, "url"), "https://cdn.example.com/bl/track.m4a");
        CHECK_EQ(strf(info, "vcodec"), "none");
        CHECK_EQ(numf(info, "view_count"), 70);
        CHECK_EQ(strf(info, "webpage_url"), "https://www.bandlab.com/track/55767ac51789ea11a94c0003ffd1fc09_2f007b0a37b94ec7a69bc25ae15108a5");
    }
    {
        auto info = extract_url("https://www.bandlab.com/davesnothome69/albums/89b79ea6-de42-ed11-b495-00224845aac7", ctx);
        CHECK_EQ(strf(info, "_type"), "playlist");
        CHECK_EQ(strf(info, "album"), "Remnants");
        CHECK_EQ(strf(info, "album_type"), "LP");
        CHECK_EQ(numf(info, "comment_count"), 3);
        CHECK_EQ(strf(info, "description"), "A collection of some feel good, rock hits.");
        CHECK_EQ(strf(info, "id"), "89b79ea6-de42-ed11-b495-00224845aac7");
        CHECK_EQ(numf(info, "like_count"), 10);
        CHECK_EQ(strf(info, "release_date"), "20221003");
        CHECK_EQ(numf(info, "timestamp"), 1664791200);
        CHECK_EQ(strf(info, "title"), "Remnants");
        CHECK_EQ(strf(info, "uploader"), "David R Sparks");
        CHECK_EQ(strf(info, "uploader_id"), "davesnothome69");
        CHECK_EQ(numf(info, "view_count"), 200);
        CHECK_EQ(arr_size(info, "entries"), 3u);
        const Value* entries_arr_0 = getf(info, "entries");
        if (entries_arr_0 && entries_arr_0->is_array() && entries_arr_0->as_array().size() > 0u) {
            const Value& e0_0 = entries_arr_0->as_array()[0];
            CHECK_EQ(numf(e0_0, "comment_count"), 2);
            CHECK_EQ(strf(e0_0, "description"), "composed by juanjn3737");
            CHECK_NEAR(numf(e0_0, "duration"), 54.63, 0.001);
            CHECK_EQ(strf(e0_0, "extractor_key"), "Bandlab");
            CHECK_EQ(arr_size(e0_0, "genres"), 1u);
            CHECK_EQ(arr_str(e0_0, "genres", 0), "Lofi");
            CHECK_EQ(strf(e0_0, "id"), "02d7f906-fc96-ee11-b75e-000d3a428fff");
            CHECK_EQ(numf(e0_0, "like_count"), 5);
            CHECK_EQ(strf(e0_0, "media_type"), "revision");
            CHECK_EQ(strf(e0_0, "thumbnail"), "https://cdn.example.com/bl/thumb.jpg");
            CHECK_EQ(numf(e0_0, "timestamp"), 1702202400);
            CHECK_EQ(strf(e0_0, "title"), "sweet black");
            CHECK_EQ(strf(e0_0, "track"), "sweet black");
            CHECK_EQ(strf(e0_0, "uploader"), "ender milze");
            CHECK_EQ(strf(e0_0, "uploader_id"), "ender_milze");
            CHECK_EQ(strf(e0_0, "url"), "https://cdn.example.com/bl/song.m4a");
            CHECK_EQ(strf(e0_0, "vcodec"), "none");
            CHECK_EQ(numf(e0_0, "view_count"), 100);
        }
        if (entries_arr_0 && entries_arr_0->is_array() && entries_arr_0->as_array().size() > 1u) {
            const Value& e0_1 = entries_arr_0->as_array()[1];
            CHECK_EQ(numf(e0_1, "comment_count"), 1);
            CHECK_EQ(strf(e0_1, "description"), "insame caption");
            CHECK_NEAR(numf(e0_1, "duration"), 84.03, 0.001);
            CHECK_EQ(strf(e0_1, "extractor_key"), "Bandlab");
            CHECK_EQ(strf(e0_1, "id"), "55767ac51789ea11a94c0003ffd1fc09_2f007b0a37b94ec7a69bc25ae15108a5");
            CHECK_EQ(numf(e0_1, "like_count"), 4);
            CHECK_EQ(strf(e0_1, "media_type"), "track");
            CHECK_EQ(numf(e0_1, "timestamp"), 1691143200);
            CHECK_EQ(strf(e0_1, "title"), "insame");
            CHECK_EQ(strf(e0_1, "track"), "insame");
            CHECK_EQ(strf(e0_1, "uploader"), "Sorakime");
            CHECK_EQ(strf(e0_1, "uploader_id"), "sorakime");
            CHECK_EQ(strf(e0_1, "url"), "https://cdn.example.com/bl/track.m4a");
            CHECK_EQ(strf(e0_1, "vcodec"), "none");
            CHECK_EQ(numf(e0_1, "view_count"), 70);
            CHECK_EQ(strf(e0_1, "webpage_url"), "https://www.bandlab.com/post/55767ac51789ea11a94c0003ffd1fc09_2f007b0a37b94ec7a69bc25ae15108a5");
        }
        if (entries_arr_0 && entries_arr_0->is_array() && entries_arr_0->as_array().size() > 2u) {
            const Value& e0_2 = entries_arr_0->as_array()[2];
            CHECK_EQ(numf(e0_2, "comment_count"), 1);
            CHECK_EQ(strf(e0_2, "description"), "backing vocals");
            CHECK_NEAR(numf(e0_2, "duration"), 44.705, 0.001);
            CHECK_EQ(strf(e0_2, "extractor_key"), "Bandlab");
            CHECK_EQ(strf(e0_2, "id"), "5cdf9036-3857-ef11-991a-6045bd36e0d9");
            CHECK_EQ(numf(e0_2, "like_count"), 3);
            CHECK_EQ(strf(e0_2, "media_type"), "video");
            CHECK_EQ(strf(e0_2, "thumbnail"), "https://cdn.example.com/bl/vthumb.jpg");
            CHECK_EQ(strf(e0_2, "title"), "backing vocals");
            CHECK_EQ(strf(e0_2, "uploader"), "auraa");
            CHECK_EQ(strf(e0_2, "uploader_id"), "marliashya");
            CHECK_EQ(strf(e0_2, "url"), "https://cdn.example.com/bl/video.mp4");
            CHECK_EQ(numf(e0_2, "view_count"), 50);
            CHECK_EQ(strf(e0_2, "webpage_url"), "https://www.bandlab.com/post/5cdf9036-3857-ef11-991a-6045bd36e0d9");
        }
    }
    {
        auto info = extract_url("http://www.imdb.com/video/imdb/vi2524815897", ctx);
        CHECK_EQ(strf(info, "description"), "IMDb video desc");
        CHECK_EQ(numf(info, "duration"), 152);
        CHECK_EQ(strf(info, "id"), "2524815897");
        CHECK_EQ(strf(info, "thumbnail"), "https://cdn.example.com/imdb/thumb.jpg");
        CHECK_EQ(strf(info, "title"), "No. 2");
        CHECK_EQ(arr_size(info, "formats"), 4u);
        CHECK_EQ(fmt_str(info, 0, "format_id"), "720p");
        CHECK_EQ(fmt_str(info, 0, "url"), "https://cdn.example.com/imdb/720.mp4");
        CHECK_EQ(fmt_str(info, 0, "ext"), "mp4");
        CHECK_EQ(fmt_num(info, 0, "quality"), 2);
        CHECK_EQ(fmt_str(info, 1, "format_id"), "480p");
        CHECK_EQ(fmt_str(info, 1, "url"), "https://cdn.example.com/imdb/480.mp4");
        CHECK_EQ(fmt_str(info, 1, "ext"), "mp4");
        CHECK_EQ(fmt_num(info, 1, "quality"), 1);
        CHECK_EQ(fmt_str(info, 2, "format_id"), "hls-800");
        CHECK_EQ(fmt_str(info, 2, "url"), "https://cdn.example.com/imdb/low.m3u8");
        CHECK_EQ(fmt_str(info, 2, "ext"), "mp4");
        CHECK_EQ(fmt_num(info, 2, "height"), 360);
        CHECK_EQ(fmt_num(info, 2, "width"), 640);
        CHECK_NEAR(fmt_num(info, 2, "tbr"), 800.0, 0.001);
        CHECK_EQ(fmt_num(info, 2, "preference"), 1);
        CHECK_EQ(fmt_str(info, 2, "protocol"), "m3u8_native");
        CHECK_EQ(fmt_str(info, 2, "vcodec"), "avc1.4d401e");
        CHECK_EQ(fmt_str(info, 2, "acodec"), "mp4a.40.2");
        CHECK_EQ(fmt_str(info, 2, "manifest_url"), "https://cdn.example.com/imdb/index.m3u8");
        CHECK_EQ(fmt_bool(info, 2, "has_drm"), 0);
        CHECK_EQ(fmt_str(info, 3, "format_id"), "hls-2500");
        CHECK_EQ(fmt_str(info, 3, "url"), "https://cdn.example.com/imdb/high.m3u8");
        CHECK_EQ(fmt_str(info, 3, "ext"), "mp4");
        CHECK_EQ(fmt_num(info, 3, "height"), 720);
        CHECK_EQ(fmt_num(info, 3, "width"), 1280);
        CHECK_NEAR(fmt_num(info, 3, "tbr"), 2500.0, 0.001);
        CHECK_EQ(fmt_num(info, 3, "preference"), 1);
        CHECK_EQ(fmt_str(info, 3, "protocol"), "m3u8_native");
        CHECK_EQ(fmt_str(info, 3, "vcodec"), "avc1.64001f");
        CHECK_EQ(fmt_str(info, 3, "acodec"), "mp4a.40.2");
        CHECK_EQ(fmt_str(info, 3, "manifest_url"), "https://cdn.example.com/imdb/index.m3u8");
        CHECK_EQ(fmt_bool(info, 3, "has_drm"), 0);
    }
    {
        auto info = extract_url("http://www.imdb.com/video/imdb/vi9999999999", ctx);
        CHECK_EQ(strf(info, "description"), "Fallback desc");
        CHECK_EQ(numf(info, "duration"), 100);
        CHECK_EQ(strf(info, "id"), "9999999999");
        CHECK_EQ(strf(info, "thumbnail"), "https://cdn.example.com/imdb/thumb2.jpg");
        CHECK_EQ(strf(info, "title"), "Fallback title");
        CHECK_EQ(arr_size(info, "formats"), 2u);
        CHECK_EQ(fmt_str(info, 0, "format_id"), "1080p");
        CHECK_EQ(fmt_str(info, 0, "url"), "https://cdn.example.com/imdb/1080.mp4");
        CHECK_EQ(fmt_str(info, 0, "ext"), "mp4");
        CHECK_EQ(fmt_num(info, 0, "quality"), 3);
        CHECK_EQ(fmt_str(info, 1, "format_id"), "SD");
        CHECK_EQ(fmt_str(info, 1, "url"), "https://cdn.example.com/imdb/360.mp4");
        CHECK_EQ(fmt_str(info, 1, "ext"), "mp4");
        CHECK_EQ(fmt_num(info, 1, "quality"), 0);
    }
    {
        auto info = extract_url("https://www.imdb.com/list/ls009921623/", ctx);
        CHECK_EQ(strf(info, "_type"), "playlist");
        CHECK_EQ(strf(info, "description"), "A list of trailers, clips, and more.");
        CHECK_EQ(strf(info, "id"), "009921623");
        CHECK_EQ(strf(info, "title"), "The Bourne Legacy");
        CHECK_EQ(arr_size(info, "entries"), 2u);
        const Value* entries_arr_0 = getf(info, "entries");
        if (entries_arr_0 && entries_arr_0->is_array() && entries_arr_0->as_array().size() > 0u) {
            const Value& e0_0 = entries_arr_0->as_array()[0];
            CHECK_EQ(strf(e0_0, "_type"), "url");
            CHECK_EQ(strf(e0_0, "ie_key"), "Imdb");
            CHECK_EQ(strf(e0_0, "url"), "http://www.imdb.com/list/ls009921623/videoplayer/vi260482329");
        }
        if (entries_arr_0 && entries_arr_0->is_array() && entries_arr_0->as_array().size() > 1u) {
            const Value& e0_1 = entries_arr_0->as_array()[1];
            CHECK_EQ(strf(e0_1, "_type"), "url");
            CHECK_EQ(strf(e0_1, "ie_key"), "Imdb");
            CHECK_EQ(strf(e0_1, "url"), "http://www.imdb.com/list/ls009921623/videoplayer/vi260482330");
        }
    }
    {
        auto info = extract_url("https://www.khanacademy.org/computing/computer-science/cryptography/crypt/v/one-time-pad", ctx);
        CHECK_EQ(strf(info, "_type"), "url_transparent");
        CHECK_EQ(arr_size(info, "creators"), 1u);
        CHECK_EQ(arr_str(info, "creators", 0), "Brit Cruise");
        CHECK_EQ(strf(info, "description"), "The perfect cipher");
        CHECK_EQ(strf(info, "display_id"), "716378217");
        CHECK_EQ(numf(info, "duration"), 176);
        CHECK_EQ(strf(info, "id"), "FlIG3TvQCBQ");
        CHECK_EQ(strf(info, "ie_key"), "Youtube");
        CHECK_EQ(strf(info, "license"), "cc-by-nc-sa");
        CHECK_EQ(strf(info, "thumbnail"), "https://cdn.example.com/ka/thumb.jpg");
        CHECK_EQ(numf(info, "timestamp"), 1334138400);
        CHECK_EQ(strf(info, "title"), "The one-time pad");
        CHECK_EQ(strf(info, "url"), "FlIG3TvQCBQ");
    }
    {
        auto info = extract_url("https://www.khanacademy.org/computing/computer-science/cryptography", ctx);
        CHECK_EQ(strf(info, "_type"), "playlist");
        CHECK_EQ(arr_size(info, "_old_archive_ids"), 1u);
        CHECK_EQ(arr_str(info, "_old_archive_ids", 0), "khanacademyunit cryptography");
        CHECK_EQ(strf(info, "description"), "How have humans protected their secret messages through history?");
        CHECK_EQ(strf(info, "display_id"), "computing/computer-science/cryptography");
        CHECK_EQ(strf(info, "id"), "x48c910b6");
        CHECK_EQ(strf(info, "title"), "Cryptography");
        CHECK_EQ(arr_size(info, "entries"), 2u);
        const Value* entries_arr_0 = getf(info, "entries");
        if (entries_arr_0 && entries_arr_0->is_array() && entries_arr_0->as_array().size() > 0u) {
            const Value& e0_0 = entries_arr_0->as_array()[0];
            CHECK_EQ(strf(e0_0, "_type"), "url");
            CHECK_EQ(strf(e0_0, "ie_key"), "KhanAcademy");
            CHECK_EQ(strf(e0_0, "title"), "The one-time pad");
            CHECK_EQ(strf(e0_0, "url"), "https://www.khanacademy.org/computing/computer-science/cryptography/crypt/v/one-time-pad");
        }
        if (entries_arr_0 && entries_arr_0->is_array() && entries_arr_0->as_array().size() > 1u) {
            const Value& e0_1 = entries_arr_0->as_array()[1];
            CHECK_EQ(strf(e0_1, "_type"), "url");
            CHECK_EQ(strf(e0_1, "ie_key"), "KhanAcademy");
            CHECK_EQ(strf(e0_1, "title"), "Ciphers");
            CHECK_EQ(strf(e0_1, "url"), "https://www.khanacademy.org/computing/computer-science/cryptography/crypt/v/ciphers");
        }
    }
    {
        auto info = extract_url("https://genius.com/videos/Vince-staples-breaks-down-the-meaning-of-when-sparks-fly", ctx);
        CHECK_EQ(strf(info, "_type"), "url");
        CHECK_EQ(strf(info, "id"), "6313303597112");
        CHECK_EQ(strf(info, "ie_key"), "BrightcoveNew");
        CHECK_EQ(strf(info, "url"), "https://players.brightcove.net/4863540648001/S1ZcmcOC1x_default/index.html?videoId=6313303597112#__youtubedl_smuggle=%7B%22referrer%22%3A+%22https%3A%2F%2Fgenius.com%2Fvideos%2FVince-staples-breaks-down-the-meaning-of-when-sparks-fly%22%7D");
    }
    {
        auto info = extract_url("https://genius.com/Lil-baby-heyy-lyrics", ctx);
        CHECK_EQ(strf(info, "_type"), "playlist");
        CHECK_EQ(strf(info, "description"), "Heyy by Lil Baby");
        CHECK_EQ(strf(info, "id"), "8454545");
        CHECK_EQ(strf(info, "title"), "Heyy");
        CHECK_EQ(arr_size(info, "entries"), 2u);
        const Value* entries_arr_0 = getf(info, "entries");
        if (entries_arr_0 && entries_arr_0->is_array() && entries_arr_0->as_array().size() > 0u) {
            const Value& e0_0 = entries_arr_0->as_array()[0];
            CHECK_EQ(strf(e0_0, "_type"), "url");
            CHECK_EQ(strf(e0_0, "url"), "https://www.youtube.com/watch?v=abc123");
        }
        if (entries_arr_0 && entries_arr_0->is_array() && entries_arr_0->as_array().size() > 1u) {
            const Value& e0_1 = entries_arr_0->as_array()[1];
            CHECK_EQ(strf(e0_1, "_type"), "url");
            CHECK_EQ(strf(e0_1, "url"), "https://soundcloud.com/lilbaby/heyy");
        }
    }
    {
        auto info = extract_url("http://c.brightcove.com/services/viewer/htmlFederated?playerID=1654948606001&flashID=myExperience&%40videoPlayer=2371591881001", ctx);
        CHECK_EQ(strf(info, "_type"), "url");
        CHECK_EQ(strf(info, "id"), "2371591881001");
        CHECK_EQ(strf(info, "ie_key"), "BrightcoveNew");
        CHECK_EQ(strf(info, "url"), "https://players.brightcove.net/710857129001/default_default/index.html?videoId=2371591881001#__youtubedl_smuggle=%7B%22referrer%22%3A+%22http%3A%2F%2Fc.brightcove.com%2Fservices%2Fviewer%2FhtmlFederated%3FplayerID%3D1654948606001%26flashID%3DmyExperience%26%2540videoPlayer%3D2371591881001%22%7D");
    }
    {
        auto info = extract_url("http://c.brightcove.com/services/viewer/htmlFederated?playerID=1654948606001&publisherId=1589608506001&%40videoPlayer=2371591881001", ctx);
        CHECK_EQ(strf(info, "_type"), "url");
        CHECK_EQ(strf(info, "id"), "2371591881001");
        CHECK_EQ(strf(info, "ie_key"), "BrightcoveNew");
        CHECK_EQ(strf(info, "url"), "https://players.brightcove.net/1589608506001/default_default/index.html?videoId=2371591881001#__youtubedl_smuggle=%7B%22referrer%22%3A+%22http%3A%2F%2Fc.brightcove.com%2Fservices%2Fviewer%2FhtmlFederated%3FplayerID%3D1654948606001%26publisherId%3D1589608506001%26%2540videoPlayer%3D2371591881001%22%7D");
    }
    {
        auto info = extract_url("http://players.brightcove.net/929656772001/e41d32dc-ec74-459e-a845-6c69f7b724ea_default/index.html?videoId=4463358922001", ctx);
        CHECK_EQ(strf(info, "description"), "BC desc");
        CHECK_NEAR(numf(info, "duration"), 165.768, 0.001);
        CHECK_EQ(strf(info, "id"), "4463358922001");
        CHECK_EQ(boolf(info, "is_live"), 0);
        CHECK_EQ(arr_size(info, "tags"), 2u);
        CHECK_EQ(arr_str(info, "tags", 0), "popcorn");
        CHECK_EQ(arr_str(info, "tags", 1), "time");
        CHECK_EQ(numf(info, "timestamp"), 1441360800);
        CHECK_EQ(strf(info, "title"), "Meet the man behind Popcorn Time");
        CHECK_EQ(strf(info, "uploader_id"), "929656772001");
        CHECK_EQ(arr_size(info, "thumbnails"), 9u);
        CHECK_EQ(thumb_url(info, 0), "https://cdn.example.com/bc/poster_160x90.jpg");
        CHECK_EQ(thumb_num(info, 0, "width"), 160);
        CHECK_EQ(thumb_num(info, 0, "height"), 90);
        CHECK_EQ(thumb_url(info, 1), "https://cdn.example.com/bc/poster_320x180.jpg");
        CHECK_EQ(thumb_num(info, 1, "width"), 320);
        CHECK_EQ(thumb_num(info, 1, "height"), 180);
        CHECK_EQ(thumb_url(info, 2), "https://cdn.example.com/bc/poster_480x720.jpg");
        CHECK_EQ(thumb_num(info, 2, "width"), 480);
        CHECK_EQ(thumb_num(info, 2, "height"), 720);
        CHECK_EQ(thumb_url(info, 3), "https://cdn.example.com/bc/poster_640x360.jpg");
        CHECK_EQ(thumb_num(info, 3, "width"), 640);
        CHECK_EQ(thumb_num(info, 3, "height"), 360);
        CHECK_EQ(thumb_url(info, 4), "https://cdn.example.com/bc/poster_768x432.jpg");
        CHECK_EQ(thumb_num(info, 4, "width"), 768);
        CHECK_EQ(thumb_num(info, 4, "height"), 432);
        CHECK_EQ(thumb_url(info, 5), "https://cdn.example.com/bc/poster_1024x576.jpg");
        CHECK_EQ(thumb_num(info, 5, "width"), 1024);
        CHECK_EQ(thumb_num(info, 5, "height"), 576);
        CHECK_EQ(thumb_url(info, 6), "https://cdn.example.com/bc/poster_1280x720.jpg");
        CHECK_EQ(thumb_num(info, 6, "width"), 1280);
        CHECK_EQ(thumb_num(info, 6, "height"), 720);
        CHECK_EQ(thumb_url(info, 7), "https://cdn.example.com/bc/poster_1366x768.jpg");
        CHECK_EQ(thumb_num(info, 7, "width"), 1366);
        CHECK_EQ(thumb_num(info, 7, "height"), 768);
        CHECK_EQ(thumb_url(info, 8), "https://cdn.example.com/bc/poster_1920x1080.jpg");
        CHECK_EQ(thumb_num(info, 8, "width"), 1920);
        CHECK_EQ(thumb_num(info, 8, "height"), 1080);
        CHECK_EQ(arr_size(info, "formats"), 6u);
        CHECK_EQ(fmt_str(info, 0, "format_id"), "http-2500k-720p");
        CHECK_EQ(fmt_str(info, 0, "url"), "https://cdn.example.com/bc/720.mp4");
        CHECK_EQ(fmt_str(info, 0, "ext"), "mp4");
        CHECK_EQ(fmt_num(info, 0, "height"), 720);
        CHECK_EQ(fmt_num(info, 0, "width"), 1280);
        CHECK_NEAR(fmt_num(info, 0, "tbr"), 2500.0, 0.001);
        CHECK_EQ(fmt_num(info, 0, "filesize"), 123456);
        CHECK_EQ(fmt_str(info, 0, "vcodec"), "avc1.64001f");
        CHECK_EQ(fmt_str(info, 0, "container"), "MP4");
        CHECK_EQ(fmt_num(info, 0, "source_preference"), 0);
        CHECK_EQ(fmt_hdr(info, 0, "Accept"), "application/json;pk=BCpkADawqM1BCpolicykey123");
        CHECK_EQ(fmt_str(info, 1, "format_id"), "http-800k-360p");
        CHECK_EQ(fmt_str(info, 1, "url"), "https://cdn.example.com/bc/360.mp4");
        CHECK_EQ(fmt_str(info, 1, "ext"), "mp4");
        CHECK_EQ(fmt_num(info, 1, "height"), 360);
        CHECK_EQ(fmt_num(info, 1, "width"), 640);
        CHECK_NEAR(fmt_num(info, 1, "tbr"), 800.0, 0.001);
        CHECK_EQ(fmt_num(info, 1, "filesize"), 65432);
        CHECK_EQ(fmt_str(info, 1, "vcodec"), "avc1.4d401e");
        CHECK_EQ(fmt_str(info, 1, "container"), "MP4");
        CHECK_EQ(fmt_num(info, 1, "source_preference"), 0);
        CHECK_EQ(fmt_hdr(info, 1, "Accept"), "application/json;pk=BCpkADawqM1BCpolicykey123");
        CHECK_EQ(fmt_str(info, 2, "format_id"), "hls-800");
        CHECK_EQ(fmt_str(info, 2, "url"), "https://cdn.example.com/bc/low.m3u8");
        CHECK_EQ(fmt_str(info, 2, "ext"), "mp4");
        CHECK_EQ(fmt_num(info, 2, "height"), 360);
        CHECK_EQ(fmt_num(info, 2, "width"), 640);
        CHECK_NEAR(fmt_num(info, 2, "tbr"), 800.0, 0.001);
        CHECK_EQ(fmt_str(info, 2, "protocol"), "m3u8_native");
        CHECK_EQ(fmt_str(info, 2, "vcodec"), "avc1.4d401e");
        CHECK_EQ(fmt_str(info, 2, "acodec"), "mp4a.40.2");
        CHECK_EQ(fmt_str(info, 2, "manifest_url"), "https://cdn.example.com/bc/index.m3u8");
        CHECK_EQ(fmt_bool(info, 2, "has_drm"), 0);
        CHECK_EQ(fmt_hdr(info, 2, "Accept"), "application/json;pk=BCpkADawqM1BCpolicykey123");
        CHECK_EQ(fmt_str(info, 3, "format_id"), "hls-2500");
        CHECK_EQ(fmt_str(info, 3, "url"), "https://cdn.example.com/bc/high.m3u8");
        CHECK_EQ(fmt_str(info, 3, "ext"), "mp4");
        CHECK_EQ(fmt_num(info, 3, "height"), 720);
        CHECK_EQ(fmt_num(info, 3, "width"), 1280);
        CHECK_NEAR(fmt_num(info, 3, "tbr"), 2500.0, 0.001);
        CHECK_EQ(fmt_str(info, 3, "protocol"), "m3u8_native");
        CHECK_EQ(fmt_str(info, 3, "vcodec"), "avc1.64001f");
        CHECK_EQ(fmt_str(info, 3, "acodec"), "mp4a.40.2");
        CHECK_EQ(fmt_str(info, 3, "manifest_url"), "https://cdn.example.com/bc/index.m3u8");
        CHECK_EQ(fmt_bool(info, 3, "has_drm"), 0);
        CHECK_EQ(fmt_hdr(info, 3, "Accept"), "application/json;pk=BCpkADawqM1BCpolicykey123");
        CHECK_EQ(fmt_str(info, 4, "format_id"), "dash-v720");
        CHECK_EQ(fmt_str(info, 4, "url"), "https://cdn.example.com/bc/index.mpd");
        CHECK_EQ(fmt_str(info, 4, "ext"), "mp4");
        CHECK_EQ(fmt_num(info, 4, "height"), 720);
        CHECK_EQ(fmt_num(info, 4, "width"), 1280);
        CHECK_NEAR(fmt_num(info, 4, "tbr"), 2500.0, 0.001);
        CHECK_EQ(fmt_str(info, 4, "protocol"), "http_dash_segments");
        CHECK_EQ(fmt_str(info, 4, "vcodec"), "avc1.64001f");
        CHECK_EQ(fmt_str(info, 4, "acodec"), "none");
        CHECK_EQ(fmt_str(info, 4, "format_note"), "DASH video");
        CHECK_EQ(fmt_str(info, 4, "manifest_url"), "https://cdn.example.com/bc/index.mpd");
        CHECK_EQ(fmt_str(info, 4, "container"), "mp4_dash");
        CHECK_EQ(fmt_num(info, 4, "fps"), 30);
        CHECK_NEAR(fmt_num(info, 4, "aspect_ratio"), 1.78, 0.001);
        CHECK_EQ(fmt_hdr(info, 4, "Accept"), "application/json;pk=BCpkADawqM1BCpolicykey123");
        CHECK_EQ(fmt_str(info, 5, "format_id"), "dash-v360");
        CHECK_EQ(fmt_str(info, 5, "url"), "https://cdn.example.com/bc/index.mpd");
        CHECK_EQ(fmt_str(info, 5, "ext"), "mp4");
        CHECK_EQ(fmt_num(info, 5, "height"), 360);
        CHECK_EQ(fmt_num(info, 5, "width"), 640);
        CHECK_NEAR(fmt_num(info, 5, "tbr"), 800.0, 0.001);
        CHECK_EQ(fmt_str(info, 5, "protocol"), "http_dash_segments");
        CHECK_EQ(fmt_str(info, 5, "vcodec"), "avc1.4d401e");
        CHECK_EQ(fmt_str(info, 5, "acodec"), "none");
        CHECK_EQ(fmt_str(info, 5, "format_note"), "DASH video");
        CHECK_EQ(fmt_str(info, 5, "manifest_url"), "https://cdn.example.com/bc/index.mpd");
        CHECK_EQ(fmt_str(info, 5, "container"), "mp4_dash");
        CHECK_NEAR(fmt_num(info, 5, "aspect_ratio"), 1.78, 0.001);
        CHECK_EQ(fmt_hdr(info, 5, "Accept"), "application/json;pk=BCpkADawqM1BCpolicykey123");
        CHECK(subs_has(info, "deutsch"));
        CHECK_EQ(subs_url(info, "deutsch", 0), "https://cdn.example.com/bc/caps-de.vtt");
        CHECK(subs_has(info, "en"));
        CHECK_EQ(subs_url(info, "en", 0), "https://cdn.example.com/bc/caps-en.vtt");
    }
    {
        auto info = extract_url("https://players.brightcove.net/1752604059001/S13cJdUBz_default/index.html?playlistId=5718313430001", ctx);
        CHECK_EQ(strf(info, "_type"), "playlist");
        CHECK_EQ(strf(info, "description"), "BC playlist desc");
        CHECK_EQ(strf(info, "id"), "5718313430001");
        CHECK_EQ(strf(info, "title"), "No Audio Playlist");
        CHECK_EQ(arr_size(info, "entries"), 2u);
        const Value* entries_arr_0 = getf(info, "entries");
        if (entries_arr_0 && entries_arr_0->is_array() && entries_arr_0->as_array().size() > 0u) {
            const Value& e0_0 = entries_arr_0->as_array()[0];
            CHECK_EQ(strf(e0_0, "description"), "BC desc");
            CHECK_NEAR(numf(e0_0, "duration"), 165.768, 0.001);
            CHECK_EQ(strf(e0_0, "id"), "4463358922001");
            CHECK_EQ(boolf(e0_0, "is_live"), 0);
            CHECK_EQ(arr_size(e0_0, "tags"), 2u);
            CHECK_EQ(arr_str(e0_0, "tags", 0), "popcorn");
            CHECK_EQ(arr_str(e0_0, "tags", 1), "time");
            CHECK_EQ(numf(e0_0, "timestamp"), 1441360800);
            CHECK_EQ(strf(e0_0, "title"), "Meet the man behind Popcorn Time");
            CHECK_EQ(strf(e0_0, "uploader_id"), "929656772001");
            CHECK_EQ(arr_size(e0_0, "thumbnails"), 9u);
            CHECK_EQ(thumb_url(e0_0, 0), "https://cdn.example.com/bc/poster_160x90.jpg");
            CHECK_EQ(thumb_num(e0_0, 0, "width"), 160);
            CHECK_EQ(thumb_num(e0_0, 0, "height"), 90);
            CHECK_EQ(thumb_url(e0_0, 1), "https://cdn.example.com/bc/poster_320x180.jpg");
            CHECK_EQ(thumb_num(e0_0, 1, "width"), 320);
            CHECK_EQ(thumb_num(e0_0, 1, "height"), 180);
            CHECK_EQ(thumb_url(e0_0, 2), "https://cdn.example.com/bc/poster_480x720.jpg");
            CHECK_EQ(thumb_num(e0_0, 2, "width"), 480);
            CHECK_EQ(thumb_num(e0_0, 2, "height"), 720);
            CHECK_EQ(thumb_url(e0_0, 3), "https://cdn.example.com/bc/poster_640x360.jpg");
            CHECK_EQ(thumb_num(e0_0, 3, "width"), 640);
            CHECK_EQ(thumb_num(e0_0, 3, "height"), 360);
            CHECK_EQ(thumb_url(e0_0, 4), "https://cdn.example.com/bc/poster_768x432.jpg");
            CHECK_EQ(thumb_num(e0_0, 4, "width"), 768);
            CHECK_EQ(thumb_num(e0_0, 4, "height"), 432);
            CHECK_EQ(thumb_url(e0_0, 5), "https://cdn.example.com/bc/poster_1024x576.jpg");
            CHECK_EQ(thumb_num(e0_0, 5, "width"), 1024);
            CHECK_EQ(thumb_num(e0_0, 5, "height"), 576);
            CHECK_EQ(thumb_url(e0_0, 6), "https://cdn.example.com/bc/poster_1280x720.jpg");
            CHECK_EQ(thumb_num(e0_0, 6, "width"), 1280);
            CHECK_EQ(thumb_num(e0_0, 6, "height"), 720);
            CHECK_EQ(thumb_url(e0_0, 7), "https://cdn.example.com/bc/poster_1366x768.jpg");
            CHECK_EQ(thumb_num(e0_0, 7, "width"), 1366);
            CHECK_EQ(thumb_num(e0_0, 7, "height"), 768);
            CHECK_EQ(thumb_url(e0_0, 8), "https://cdn.example.com/bc/poster_1920x1080.jpg");
            CHECK_EQ(thumb_num(e0_0, 8, "width"), 1920);
            CHECK_EQ(thumb_num(e0_0, 8, "height"), 1080);
            CHECK_EQ(arr_size(e0_0, "formats"), 6u);
            CHECK_EQ(fmt_str(e0_0, 0, "format_id"), "http-2500k-720p");
            CHECK_EQ(fmt_str(e0_0, 0, "url"), "https://cdn.example.com/bc/720.mp4");
            CHECK_EQ(fmt_str(e0_0, 0, "ext"), "mp4");
            CHECK_EQ(fmt_num(e0_0, 0, "height"), 720);
            CHECK_EQ(fmt_num(e0_0, 0, "width"), 1280);
            CHECK_NEAR(fmt_num(e0_0, 0, "tbr"), 2500.0, 0.001);
            CHECK_EQ(fmt_num(e0_0, 0, "filesize"), 123456);
            CHECK_EQ(fmt_str(e0_0, 0, "vcodec"), "avc1.64001f");
            CHECK_EQ(fmt_str(e0_0, 0, "container"), "MP4");
            CHECK_EQ(fmt_num(e0_0, 0, "source_preference"), 0);
            CHECK_EQ(fmt_hdr(e0_0, 0, "Accept"), "application/json;pk=BCpkADawqM1BCpolicykey123");
            CHECK_EQ(fmt_str(e0_0, 1, "format_id"), "http-800k-360p");
            CHECK_EQ(fmt_str(e0_0, 1, "url"), "https://cdn.example.com/bc/360.mp4");
            CHECK_EQ(fmt_str(e0_0, 1, "ext"), "mp4");
            CHECK_EQ(fmt_num(e0_0, 1, "height"), 360);
            CHECK_EQ(fmt_num(e0_0, 1, "width"), 640);
            CHECK_NEAR(fmt_num(e0_0, 1, "tbr"), 800.0, 0.001);
            CHECK_EQ(fmt_num(e0_0, 1, "filesize"), 65432);
            CHECK_EQ(fmt_str(e0_0, 1, "vcodec"), "avc1.4d401e");
            CHECK_EQ(fmt_str(e0_0, 1, "container"), "MP4");
            CHECK_EQ(fmt_num(e0_0, 1, "source_preference"), 0);
            CHECK_EQ(fmt_hdr(e0_0, 1, "Accept"), "application/json;pk=BCpkADawqM1BCpolicykey123");
            CHECK_EQ(fmt_str(e0_0, 2, "format_id"), "hls-800");
            CHECK_EQ(fmt_str(e0_0, 2, "url"), "https://cdn.example.com/bc/low.m3u8");
            CHECK_EQ(fmt_str(e0_0, 2, "ext"), "mp4");
            CHECK_EQ(fmt_num(e0_0, 2, "height"), 360);
            CHECK_EQ(fmt_num(e0_0, 2, "width"), 640);
            CHECK_NEAR(fmt_num(e0_0, 2, "tbr"), 800.0, 0.001);
            CHECK_EQ(fmt_str(e0_0, 2, "protocol"), "m3u8_native");
            CHECK_EQ(fmt_str(e0_0, 2, "vcodec"), "avc1.4d401e");
            CHECK_EQ(fmt_str(e0_0, 2, "acodec"), "mp4a.40.2");
            CHECK_EQ(fmt_str(e0_0, 2, "manifest_url"), "https://cdn.example.com/bc/index.m3u8");
            CHECK_EQ(fmt_bool(e0_0, 2, "has_drm"), 0);
            CHECK_EQ(fmt_hdr(e0_0, 2, "Accept"), "application/json;pk=BCpkADawqM1BCpolicykey123");
            CHECK_EQ(fmt_str(e0_0, 3, "format_id"), "hls-2500");
            CHECK_EQ(fmt_str(e0_0, 3, "url"), "https://cdn.example.com/bc/high.m3u8");
            CHECK_EQ(fmt_str(e0_0, 3, "ext"), "mp4");
            CHECK_EQ(fmt_num(e0_0, 3, "height"), 720);
            CHECK_EQ(fmt_num(e0_0, 3, "width"), 1280);
            CHECK_NEAR(fmt_num(e0_0, 3, "tbr"), 2500.0, 0.001);
            CHECK_EQ(fmt_str(e0_0, 3, "protocol"), "m3u8_native");
            CHECK_EQ(fmt_str(e0_0, 3, "vcodec"), "avc1.64001f");
            CHECK_EQ(fmt_str(e0_0, 3, "acodec"), "mp4a.40.2");
            CHECK_EQ(fmt_str(e0_0, 3, "manifest_url"), "https://cdn.example.com/bc/index.m3u8");
            CHECK_EQ(fmt_bool(e0_0, 3, "has_drm"), 0);
            CHECK_EQ(fmt_hdr(e0_0, 3, "Accept"), "application/json;pk=BCpkADawqM1BCpolicykey123");
            CHECK_EQ(fmt_str(e0_0, 4, "format_id"), "dash-v720");
            CHECK_EQ(fmt_str(e0_0, 4, "url"), "https://cdn.example.com/bc/index.mpd");
            CHECK_EQ(fmt_str(e0_0, 4, "ext"), "mp4");
            CHECK_EQ(fmt_num(e0_0, 4, "height"), 720);
            CHECK_EQ(fmt_num(e0_0, 4, "width"), 1280);
            CHECK_NEAR(fmt_num(e0_0, 4, "tbr"), 2500.0, 0.001);
            CHECK_EQ(fmt_str(e0_0, 4, "protocol"), "http_dash_segments");
            CHECK_EQ(fmt_str(e0_0, 4, "vcodec"), "avc1.64001f");
            CHECK_EQ(fmt_str(e0_0, 4, "acodec"), "none");
            CHECK_EQ(fmt_str(e0_0, 4, "format_note"), "DASH video");
            CHECK_EQ(fmt_str(e0_0, 4, "manifest_url"), "https://cdn.example.com/bc/index.mpd");
            CHECK_EQ(fmt_str(e0_0, 4, "container"), "mp4_dash");
            CHECK_EQ(fmt_num(e0_0, 4, "fps"), 30);
            CHECK_NEAR(fmt_num(e0_0, 4, "aspect_ratio"), 1.78, 0.001);
            CHECK_EQ(fmt_hdr(e0_0, 4, "Accept"), "application/json;pk=BCpkADawqM1BCpolicykey123");
            CHECK_EQ(fmt_str(e0_0, 5, "format_id"), "dash-v360");
            CHECK_EQ(fmt_str(e0_0, 5, "url"), "https://cdn.example.com/bc/index.mpd");
            CHECK_EQ(fmt_str(e0_0, 5, "ext"), "mp4");
            CHECK_EQ(fmt_num(e0_0, 5, "height"), 360);
            CHECK_EQ(fmt_num(e0_0, 5, "width"), 640);
            CHECK_NEAR(fmt_num(e0_0, 5, "tbr"), 800.0, 0.001);
            CHECK_EQ(fmt_str(e0_0, 5, "protocol"), "http_dash_segments");
            CHECK_EQ(fmt_str(e0_0, 5, "vcodec"), "avc1.4d401e");
            CHECK_EQ(fmt_str(e0_0, 5, "acodec"), "none");
            CHECK_EQ(fmt_str(e0_0, 5, "format_note"), "DASH video");
            CHECK_EQ(fmt_str(e0_0, 5, "manifest_url"), "https://cdn.example.com/bc/index.mpd");
            CHECK_EQ(fmt_str(e0_0, 5, "container"), "mp4_dash");
            CHECK_NEAR(fmt_num(e0_0, 5, "aspect_ratio"), 1.78, 0.001);
            CHECK_EQ(fmt_hdr(e0_0, 5, "Accept"), "application/json;pk=BCpkADawqM1BCpolicykey123");
            CHECK(subs_has(e0_0, "deutsch"));
            CHECK_EQ(subs_url(e0_0, "deutsch", 0), "https://cdn.example.com/bc/caps-de.vtt");
            CHECK(subs_has(e0_0, "en"));
            CHECK_EQ(subs_url(e0_0, "en", 0), "https://cdn.example.com/bc/caps-en.vtt");
        }
        if (entries_arr_0 && entries_arr_0->is_array() && entries_arr_0->as_array().size() > 1u) {
            const Value& e0_1 = entries_arr_0->as_array()[1];
            CHECK_EQ(strf(e0_1, "description"), "BC desc 2");
            CHECK_NEAR(numf(e0_1, "duration"), 60.0, 0.001);
            CHECK_EQ(strf(e0_1, "id"), "4463358922002");
            CHECK_EQ(boolf(e0_1, "is_live"), 0);
            CHECK_EQ(numf(e0_1, "timestamp"), 1441447200);
            CHECK_EQ(strf(e0_1, "title"), "Second video");
            CHECK_EQ(strf(e0_1, "uploader_id"), "929656772001");
            CHECK_EQ(arr_size(e0_1, "thumbnails"), 9u);
            CHECK_EQ(thumb_url(e0_1, 0), "https://cdn.example.com/bc/poster2_160x90.jpg");
            CHECK_EQ(thumb_num(e0_1, 0, "width"), 160);
            CHECK_EQ(thumb_num(e0_1, 0, "height"), 90);
            CHECK_EQ(thumb_url(e0_1, 1), "https://cdn.example.com/bc/poster2_320x180.jpg");
            CHECK_EQ(thumb_num(e0_1, 1, "width"), 320);
            CHECK_EQ(thumb_num(e0_1, 1, "height"), 180);
            CHECK_EQ(thumb_url(e0_1, 2), "https://cdn.example.com/bc/poster2_480x720.jpg");
            CHECK_EQ(thumb_num(e0_1, 2, "width"), 480);
            CHECK_EQ(thumb_num(e0_1, 2, "height"), 720);
            CHECK_EQ(thumb_url(e0_1, 3), "https://cdn.example.com/bc/poster2_640x360.jpg");
            CHECK_EQ(thumb_num(e0_1, 3, "width"), 640);
            CHECK_EQ(thumb_num(e0_1, 3, "height"), 360);
            CHECK_EQ(thumb_url(e0_1, 4), "https://cdn.example.com/bc/poster2_768x432.jpg");
            CHECK_EQ(thumb_num(e0_1, 4, "width"), 768);
            CHECK_EQ(thumb_num(e0_1, 4, "height"), 432);
            CHECK_EQ(thumb_url(e0_1, 5), "https://cdn.example.com/bc/poster2_1024x576.jpg");
            CHECK_EQ(thumb_num(e0_1, 5, "width"), 1024);
            CHECK_EQ(thumb_num(e0_1, 5, "height"), 576);
            CHECK_EQ(thumb_url(e0_1, 6), "https://cdn.example.com/bc/poster2_1280x720.jpg");
            CHECK_EQ(thumb_num(e0_1, 6, "width"), 1280);
            CHECK_EQ(thumb_num(e0_1, 6, "height"), 720);
            CHECK_EQ(thumb_url(e0_1, 7), "https://cdn.example.com/bc/poster2_1366x768.jpg");
            CHECK_EQ(thumb_num(e0_1, 7, "width"), 1366);
            CHECK_EQ(thumb_num(e0_1, 7, "height"), 768);
            CHECK_EQ(thumb_url(e0_1, 8), "https://cdn.example.com/bc/poster2_1920x1080.jpg");
            CHECK_EQ(thumb_num(e0_1, 8, "width"), 1920);
            CHECK_EQ(thumb_num(e0_1, 8, "height"), 1080);
            CHECK_EQ(arr_size(e0_1, "formats"), 1u);
            CHECK_EQ(fmt_str(e0_1, 0, "format_id"), "http-1000k-360p");
            CHECK_EQ(fmt_str(e0_1, 0, "url"), "https://cdn.example.com/bc/v2.mp4");
            CHECK_EQ(fmt_str(e0_1, 0, "ext"), "mp4");
            CHECK_EQ(fmt_num(e0_1, 0, "height"), 360);
            CHECK_EQ(fmt_num(e0_1, 0, "width"), 640);
            CHECK_NEAR(fmt_num(e0_1, 0, "tbr"), 1000.0, 0.001);
            CHECK_EQ(fmt_str(e0_1, 0, "vcodec"), "avc1.4d401e");
            CHECK_EQ(fmt_str(e0_1, 0, "container"), "MP4");
            CHECK_EQ(fmt_num(e0_1, 0, "source_preference"), 0);
            CHECK_EQ(fmt_hdr(e0_1, 0, "Accept"), "application/json;pk=BCpkADawqM1BCpolicykey123");
        }
    }
    {
        auto info = extract_url("http://link.theplatform.com/s/dJ5BDC/e9I_cZgTgIPd", ctx);
        CHECK_EQ(numf(info, "age_limit"), 14);
        CHECK_EQ(arr_size(info, "categories"), 1u);
        CHECK_EQ(arr_str(info, "categories", 0), "Tech");
        CHECK_EQ(arr_size(info, "creators"), 1u);
        CHECK_EQ(arr_str(info, "creators", 0), "TP Author");
        CHECK_EQ(strf(info, "description"), "The Z30 is the biggest device yet.");
        CHECK_NEAR(numf(info, "duration"), 247.0, 0.001);
        CHECK_EQ(strf(info, "episode"), "Blackberry's big, bold Z30");
        CHECK_EQ(numf(info, "episode_number"), 5);
        CHECK_EQ(strf(info, "id"), "e9I_cZgTgIPd");
        CHECK_EQ(numf(info, "season_number"), 2);
        CHECK_EQ(strf(info, "series"), "Tech Show");
        CHECK_EQ(arr_size(info, "tags"), 2u);
        CHECK_EQ(arr_str(info, "tags", 0), "blackberry");
        CHECK_EQ(arr_str(info, "tags", 1), "z30");
        CHECK_EQ(strf(info, "thumbnail"), "https://cdn.example.com/tp/thumb.jpg");
        CHECK_NEAR(numf(info, "timestamp"), 1383239700.0, 0.001);
        CHECK_EQ(strf(info, "title"), "Blackberry's big, bold Z30");
        CHECK_EQ(strf(info, "uploader"), "CBSI-NEW");
        CHECK_EQ(arr_size(info, "formats"), 4u);
        CHECK_EQ(fmt_str(info, 0, "format_id"), "http-2500");
        CHECK_EQ(fmt_str(info, 0, "url"), "https://cdn.example.com/tp/video.mp4");
        CHECK_EQ(fmt_str(info, 0, "ext"), "mp4");
        CHECK_EQ(fmt_num(info, 0, "height"), 720);
        CHECK_EQ(fmt_num(info, 0, "width"), 1280);
        CHECK_NEAR(fmt_num(info, 0, "tbr"), 2500.0, 0.001);
        CHECK_EQ(fmt_str(info, 1, "format_id"), "hls-800");
        CHECK_EQ(fmt_str(info, 1, "url"), "https://cdn.example.com/tp/low.m3u8");
        CHECK_EQ(fmt_str(info, 1, "ext"), "mp4");
        CHECK_EQ(fmt_num(info, 1, "height"), 360);
        CHECK_EQ(fmt_num(info, 1, "width"), 640);
        CHECK_NEAR(fmt_num(info, 1, "tbr"), 800.0, 0.001);
        CHECK_EQ(fmt_str(info, 1, "protocol"), "m3u8_native");
        CHECK_EQ(fmt_str(info, 1, "vcodec"), "avc1.4d401e");
        CHECK_EQ(fmt_str(info, 1, "acodec"), "mp4a.40.2");
        CHECK_EQ(fmt_str(info, 1, "manifest_url"), "https://cdn.example.com/tp/index.m3u8");
        CHECK_EQ(fmt_bool(info, 1, "has_drm"), 0);
        CHECK_EQ(fmt_str(info, 2, "format_id"), "hls-2500");
        CHECK_EQ(fmt_str(info, 2, "url"), "https://cdn.example.com/tp/high.m3u8");
        CHECK_EQ(fmt_str(info, 2, "ext"), "mp4");
        CHECK_EQ(fmt_num(info, 2, "height"), 720);
        CHECK_EQ(fmt_num(info, 2, "width"), 1280);
        CHECK_NEAR(fmt_num(info, 2, "tbr"), 2500.0, 0.001);
        CHECK_EQ(fmt_str(info, 2, "protocol"), "m3u8_native");
        CHECK_EQ(fmt_str(info, 2, "vcodec"), "avc1.64001f");
        CHECK_EQ(fmt_str(info, 2, "acodec"), "mp4a.40.2");
        CHECK_EQ(fmt_str(info, 2, "manifest_url"), "https://cdn.example.com/tp/index.m3u8");
        CHECK_EQ(fmt_bool(info, 2, "has_drm"), 0);
        CHECK_EQ(fmt_str(info, 3, "format_id"), "http-800");
        CHECK_EQ(fmt_str(info, 3, "url"), "https://cdn.example.com/tp/video360.mp4");
        CHECK_EQ(fmt_str(info, 3, "ext"), "mp4");
        CHECK_EQ(fmt_num(info, 3, "height"), 360);
        CHECK_EQ(fmt_num(info, 3, "width"), 640);
        CHECK_NEAR(fmt_num(info, 3, "tbr"), 800.0, 0.001);
        CHECK(subs_has(info, "en"));
        CHECK_EQ(subs_url(info, "en", 0), "https://cdn.example.com/tp/caps.vtt");
        CHECK_EQ(subs_str(info, "en", 0, "ext"), "vtt");
    }
    {
        auto info = extract_url("http://player.theplatform.com/p/NnzsPC/onsite_universal/select/media/guid/2410887629/2928790?fwsitesection=nbc_the_blacklist_video_library&autoPlay=true&carouselID=137781", ctx);
        CHECK_EQ(numf(info, "age_limit"), 14);
        CHECK_EQ(arr_size(info, "categories"), 1u);
        CHECK_EQ(arr_str(info, "categories", 0), "Tech");
        CHECK_EQ(arr_size(info, "creators"), 1u);
        CHECK_EQ(arr_str(info, "creators", 0), "TP Author");
        CHECK_EQ(strf(info, "description"), "The Z30 is the biggest device yet.");
        CHECK_NEAR(numf(info, "duration"), 247.0, 0.001);
        CHECK_EQ(strf(info, "episode"), "Blackberry's big, bold Z30");
        CHECK_EQ(numf(info, "episode_number"), 5);
        CHECK_EQ(strf(info, "id"), "2928790");
        CHECK_EQ(numf(info, "season_number"), 2);
        CHECK_EQ(strf(info, "series"), "Tech Show");
        CHECK_EQ(arr_size(info, "tags"), 2u);
        CHECK_EQ(arr_str(info, "tags", 0), "blackberry");
        CHECK_EQ(arr_str(info, "tags", 1), "z30");
        CHECK_EQ(strf(info, "thumbnail"), "https://cdn.example.com/tp/thumb.jpg");
        CHECK_NEAR(numf(info, "timestamp"), 1383239700.0, 0.001);
        CHECK_EQ(strf(info, "title"), "Blackberry's big, bold Z30");
        CHECK_EQ(strf(info, "uploader"), "CBSI-NEW");
        CHECK_EQ(arr_size(info, "formats"), 4u);
        CHECK_EQ(fmt_str(info, 0, "format_id"), "http-2500");
        CHECK_EQ(fmt_str(info, 0, "url"), "https://cdn.example.com/tp/video.mp4");
        CHECK_EQ(fmt_str(info, 0, "ext"), "mp4");
        CHECK_EQ(fmt_num(info, 0, "height"), 720);
        CHECK_EQ(fmt_num(info, 0, "width"), 1280);
        CHECK_NEAR(fmt_num(info, 0, "tbr"), 2500.0, 0.001);
        CHECK_EQ(fmt_str(info, 1, "format_id"), "hls-800");
        CHECK_EQ(fmt_str(info, 1, "url"), "https://cdn.example.com/tp/low.m3u8");
        CHECK_EQ(fmt_str(info, 1, "ext"), "mp4");
        CHECK_EQ(fmt_num(info, 1, "height"), 360);
        CHECK_EQ(fmt_num(info, 1, "width"), 640);
        CHECK_NEAR(fmt_num(info, 1, "tbr"), 800.0, 0.001);
        CHECK_EQ(fmt_str(info, 1, "protocol"), "m3u8_native");
        CHECK_EQ(fmt_str(info, 1, "vcodec"), "avc1.4d401e");
        CHECK_EQ(fmt_str(info, 1, "acodec"), "mp4a.40.2");
        CHECK_EQ(fmt_str(info, 1, "manifest_url"), "https://cdn.example.com/tp/index.m3u8");
        CHECK_EQ(fmt_bool(info, 1, "has_drm"), 0);
        CHECK_EQ(fmt_str(info, 2, "format_id"), "hls-2500");
        CHECK_EQ(fmt_str(info, 2, "url"), "https://cdn.example.com/tp/high.m3u8");
        CHECK_EQ(fmt_str(info, 2, "ext"), "mp4");
        CHECK_EQ(fmt_num(info, 2, "height"), 720);
        CHECK_EQ(fmt_num(info, 2, "width"), 1280);
        CHECK_NEAR(fmt_num(info, 2, "tbr"), 2500.0, 0.001);
        CHECK_EQ(fmt_str(info, 2, "protocol"), "m3u8_native");
        CHECK_EQ(fmt_str(info, 2, "vcodec"), "avc1.64001f");
        CHECK_EQ(fmt_str(info, 2, "acodec"), "mp4a.40.2");
        CHECK_EQ(fmt_str(info, 2, "manifest_url"), "https://cdn.example.com/tp/index.m3u8");
        CHECK_EQ(fmt_bool(info, 2, "has_drm"), 0);
        CHECK_EQ(fmt_str(info, 3, "format_id"), "http-800");
        CHECK_EQ(fmt_str(info, 3, "url"), "https://cdn.example.com/tp/video360.mp4");
        CHECK_EQ(fmt_str(info, 3, "ext"), "mp4");
        CHECK_EQ(fmt_num(info, 3, "height"), 360);
        CHECK_EQ(fmt_num(info, 3, "width"), 640);
        CHECK_NEAR(fmt_num(info, 3, "tbr"), 800.0, 0.001);
        CHECK(subs_has(info, "en"));
        CHECK_EQ(subs_url(info, "en", 0), "https://cdn.example.com/tp/caps.vtt");
        CHECK_EQ(subs_str(info, "en", 0, "ext"), "vtt");
    }
    {
        auto info = extract_url("http://feed.theplatform.com/f/7wvmTC/msnbc_video-p-test?form=json&pretty=true&range=-40&byGuid=n_hardball_5biden_140207", ctx);
        CHECK_EQ(numf(info, "age_limit"), 14);
        CHECK_EQ(arr_size(info, "categories"), 2u);
        CHECK_EQ(arr_str(info, "categories", 0), "MSNBC/Issues/Democrats");
        CHECK_EQ(arr_str(info, "categories", 1), "MSNBC/Issues/Elections/Election 2016");
        CHECK_EQ(arr_size(info, "creators"), 1u);
        CHECK_EQ(arr_str(info, "creators", 0), "TP Author");
        CHECK_EQ(strf(info, "description"), "The Z30 is the biggest device yet.");
        CHECK_NEAR(numf(info, "duration"), 467.0, 0.001);
        CHECK_EQ(strf(info, "episode"), "Blackberry's big, bold Z30");
        CHECK_EQ(numf(info, "episode_number"), 5);
        CHECK_EQ(strf(info, "id"), "n_hardball_5biden_140207");
        CHECK_EQ(numf(info, "season_number"), 2);
        CHECK_EQ(strf(info, "series"), "Tech Show");
        CHECK_EQ(arr_size(info, "tags"), 2u);
        CHECK_EQ(arr_str(info, "tags", 0), "blackberry");
        CHECK_EQ(arr_str(info, "tags", 1), "z30");
        CHECK_EQ(strf(info, "thumbnail"), "https://cdn.example.com/tp/thumb.jpg");
        CHECK_EQ(numf(info, "timestamp"), 1391824260);
        CHECK_EQ(strf(info, "title"), "Blackberry's big, bold Z30");
        CHECK_EQ(strf(info, "uploader"), "CBSI-NEW");
        CHECK_EQ(arr_size(info, "thumbnails"), 1u);
        CHECK_EQ(thumb_url(info, 0), "https://cdn.example.com/tp/feed-thumb.jpg");
        CHECK_EQ(thumb_num(info, 0, "width"), 640);
        CHECK_EQ(thumb_num(info, 0, "height"), 360);
        CHECK_EQ(arr_size(info, "formats"), 4u);
        CHECK_EQ(fmt_str(info, 0, "format_id"), "http-2500");
        CHECK_EQ(fmt_str(info, 0, "url"), "https://cdn.example.com/tp/video.mp4");
        CHECK_EQ(fmt_str(info, 0, "ext"), "mp4");
        CHECK_EQ(fmt_num(info, 0, "height"), 720);
        CHECK_EQ(fmt_num(info, 0, "width"), 1280);
        CHECK_NEAR(fmt_num(info, 0, "tbr"), 2500.0, 0.001);
        CHECK_EQ(fmt_str(info, 1, "format_id"), "hls-800");
        CHECK_EQ(fmt_str(info, 1, "url"), "https://cdn.example.com/tp/low.m3u8");
        CHECK_EQ(fmt_str(info, 1, "ext"), "mp4");
        CHECK_EQ(fmt_num(info, 1, "height"), 360);
        CHECK_EQ(fmt_num(info, 1, "width"), 640);
        CHECK_NEAR(fmt_num(info, 1, "tbr"), 800.0, 0.001);
        CHECK_EQ(fmt_str(info, 1, "protocol"), "m3u8_native");
        CHECK_EQ(fmt_str(info, 1, "vcodec"), "avc1.4d401e");
        CHECK_EQ(fmt_str(info, 1, "acodec"), "mp4a.40.2");
        CHECK_EQ(fmt_str(info, 1, "manifest_url"), "https://cdn.example.com/tp/index.m3u8");
        CHECK_EQ(fmt_bool(info, 1, "has_drm"), 0);
        CHECK_EQ(fmt_str(info, 2, "format_id"), "hls-2500");
        CHECK_EQ(fmt_str(info, 2, "url"), "https://cdn.example.com/tp/high.m3u8");
        CHECK_EQ(fmt_str(info, 2, "ext"), "mp4");
        CHECK_EQ(fmt_num(info, 2, "height"), 720);
        CHECK_EQ(fmt_num(info, 2, "width"), 1280);
        CHECK_NEAR(fmt_num(info, 2, "tbr"), 2500.0, 0.001);
        CHECK_EQ(fmt_str(info, 2, "protocol"), "m3u8_native");
        CHECK_EQ(fmt_str(info, 2, "vcodec"), "avc1.64001f");
        CHECK_EQ(fmt_str(info, 2, "acodec"), "mp4a.40.2");
        CHECK_EQ(fmt_str(info, 2, "manifest_url"), "https://cdn.example.com/tp/index.m3u8");
        CHECK_EQ(fmt_bool(info, 2, "has_drm"), 0);
        CHECK_EQ(fmt_str(info, 3, "format_id"), "http-800");
        CHECK_EQ(fmt_str(info, 3, "url"), "https://cdn.example.com/tp/video360.mp4");
        CHECK_EQ(fmt_str(info, 3, "ext"), "mp4");
        CHECK_EQ(fmt_num(info, 3, "height"), 360);
        CHECK_EQ(fmt_num(info, 3, "width"), 640);
        CHECK_NEAR(fmt_num(info, 3, "tbr"), 800.0, 0.001);
        CHECK(subs_has(info, "en"));
        CHECK_EQ(subs_url(info, "en", 0), "https://cdn.example.com/tp/caps.vtt");
        CHECK_EQ(subs_str(info, "en", 0, "ext"), "vtt");
    }
    {
        auto info = extract_url("https://spankbang.com/56b3d/video/the+slut+maker+hmv", ctx);
        CHECK_EQ(numf(info, "age_limit"), 18);
        CHECK_EQ(strf(info, "description"), "Girls getting converted into cock slaves.");
        CHECK_EQ(numf(info, "duration"), 694);
        CHECK_EQ(strf(info, "id"), "56b3d");
        CHECK_EQ(strf(info, "thumbnail"), "https://cdn.example.com/sb/thumb.jpg");
        CHECK_EQ(numf(info, "timestamp"), 1617098400);
        CHECK_EQ(strf(info, "title"), "The Slut Maker HMV");
        CHECK_EQ(strf(info, "uploader"), "Mindself");
        CHECK_EQ(strf(info, "uploader_id"), "mindself");
        CHECK_EQ(numf(info, "view_count"), 1234);
        CHECK_EQ(arr_size(info, "thumbnails"), 1u);
        CHECK_EQ(thumb_url(info, 0), "https://cdn.example.com/sb/ld-thumb.jpg");
        CHECK_EQ(arr_size(info, "formats"), 4u);
        CHECK_EQ(fmt_str(info, 0, "format_id"), "480p");
        CHECK_EQ(fmt_str(info, 0, "url"), "https://cdn.example.com/sb/480.mp4");
        CHECK_EQ(fmt_num(info, 0, "height"), 480);
        CHECK_EQ(fmt_str(info, 1, "format_id"), "720p");
        CHECK_EQ(fmt_str(info, 1, "url"), "https://cdn.example.com/sb/720.mp4");
        CHECK_EQ(fmt_num(info, 1, "height"), 720);
        CHECK_EQ(fmt_str(info, 2, "format_id"), "hls-800");
        CHECK_EQ(fmt_str(info, 2, "url"), "https://cdn.example.com/sb/low.m3u8");
        CHECK_EQ(fmt_str(info, 2, "ext"), "mp4");
        CHECK_EQ(fmt_num(info, 2, "height"), 360);
        CHECK_EQ(fmt_num(info, 2, "width"), 640);
        CHECK_NEAR(fmt_num(info, 2, "tbr"), 800.0, 0.001);
        CHECK_EQ(fmt_str(info, 2, "protocol"), "m3u8_native");
        CHECK_EQ(fmt_str(info, 2, "vcodec"), "avc1.4d401e");
        CHECK_EQ(fmt_str(info, 2, "acodec"), "mp4a.40.2");
        CHECK_EQ(fmt_str(info, 2, "manifest_url"), "https://cdn.example.com/sb/index.m3u8");
        CHECK_EQ(fmt_bool(info, 2, "has_drm"), 0);
        CHECK_EQ(fmt_str(info, 3, "format_id"), "hls-2500");
        CHECK_EQ(fmt_str(info, 3, "url"), "https://cdn.example.com/sb/high.m3u8");
        CHECK_EQ(fmt_str(info, 3, "ext"), "mp4");
        CHECK_EQ(fmt_num(info, 3, "height"), 720);
        CHECK_EQ(fmt_num(info, 3, "width"), 1280);
        CHECK_NEAR(fmt_num(info, 3, "tbr"), 2500.0, 0.001);
        CHECK_EQ(fmt_str(info, 3, "protocol"), "m3u8_native");
        CHECK_EQ(fmt_str(info, 3, "vcodec"), "avc1.64001f");
        CHECK_EQ(fmt_str(info, 3, "acodec"), "mp4a.40.2");
        CHECK_EQ(fmt_str(info, 3, "manifest_url"), "https://cdn.example.com/sb/index.m3u8");
        CHECK_EQ(fmt_bool(info, 3, "has_drm"), 0);
    }
    {
        auto info = extract_url("https://spankbang.com/9ab12/video/key+video", ctx);
        CHECK_EQ(strf(info, "description"), "Key desc.");
        CHECK_EQ(numf(info, "duration"), 300);
        CHECK_EQ(strf(info, "id"), "9ab12");
        CHECK_EQ(strf(info, "thumbnail"), "https://cdn.example.com/sb/thumb2.jpg");
        CHECK_EQ(numf(info, "timestamp"), 1641031200);
        CHECK_EQ(strf(info, "title"), "Key video");
        CHECK_EQ(numf(info, "view_count"), 99);
        CHECK_EQ(arr_size(info, "thumbnails"), 0u);
        CHECK_EQ(arr_size(info, "formats"), 4u);
        CHECK_EQ(fmt_str(info, 0, "format_id"), "480p");
        CHECK_EQ(fmt_str(info, 0, "url"), "https://cdn.example.com/sb/k480.mp4");
        CHECK_EQ(fmt_num(info, 0, "height"), 480);
        CHECK_EQ(fmt_str(info, 1, "format_id"), "720p");
        CHECK_EQ(fmt_str(info, 1, "url"), "https://cdn.example.com/sb/k720.mp4");
        CHECK_EQ(fmt_num(info, 1, "height"), 720);
        CHECK_EQ(fmt_str(info, 2, "format_id"), "hls-800");
        CHECK_EQ(fmt_str(info, 2, "url"), "https://cdn.example.com/sb/low.m3u8");
        CHECK_EQ(fmt_str(info, 2, "ext"), "mp4");
        CHECK_EQ(fmt_num(info, 2, "height"), 360);
        CHECK_EQ(fmt_num(info, 2, "width"), 640);
        CHECK_NEAR(fmt_num(info, 2, "tbr"), 800.0, 0.001);
        CHECK_EQ(fmt_str(info, 2, "protocol"), "m3u8_native");
        CHECK_EQ(fmt_str(info, 2, "vcodec"), "avc1.4d401e");
        CHECK_EQ(fmt_str(info, 2, "acodec"), "mp4a.40.2");
        CHECK_EQ(fmt_str(info, 2, "manifest_url"), "https://cdn.example.com/sb/k.m3u8");
        CHECK_EQ(fmt_bool(info, 2, "has_drm"), 0);
        CHECK_EQ(fmt_str(info, 3, "format_id"), "hls-2500");
        CHECK_EQ(fmt_str(info, 3, "url"), "https://cdn.example.com/sb/high.m3u8");
        CHECK_EQ(fmt_str(info, 3, "ext"), "mp4");
        CHECK_EQ(fmt_num(info, 3, "height"), 720);
        CHECK_EQ(fmt_num(info, 3, "width"), 1280);
        CHECK_NEAR(fmt_num(info, 3, "tbr"), 2500.0, 0.001);
        CHECK_EQ(fmt_str(info, 3, "protocol"), "m3u8_native");
        CHECK_EQ(fmt_str(info, 3, "vcodec"), "avc1.64001f");
        CHECK_EQ(fmt_str(info, 3, "acodec"), "mp4a.40.2");
        CHECK_EQ(fmt_str(info, 3, "manifest_url"), "https://cdn.example.com/sb/k.m3u8");
        CHECK_EQ(fmt_bool(info, 3, "has_drm"), 0);
    }
    {
        auto info = extract_url("https://spankbang.com/ug0k/playlist/big+ass+titties", ctx);
        CHECK_EQ(strf(info, "_type"), "playlist");
        CHECK_EQ(strf(info, "id"), "ug0k");
        CHECK_EQ(strf(info, "title"), "Big Ass Titties");
        CHECK_EQ(arr_size(info, "entries"), 2u);
        const Value* entries_arr_0 = getf(info, "entries");
        if (entries_arr_0 && entries_arr_0->is_array() && entries_arr_0->as_array().size() > 0u) {
            const Value& e0_0 = entries_arr_0->as_array()[0];
            CHECK_EQ(strf(e0_0, "_type"), "url");
            CHECK_EQ(strf(e0_0, "id"), "abc123");
            CHECK_EQ(strf(e0_0, "ie_key"), "SpankBang");
            CHECK_EQ(strf(e0_0, "url"), "https://spankbang.com/ug0k-abc123/playlist/big+ass+titties");
        }
        if (entries_arr_0 && entries_arr_0->is_array() && entries_arr_0->as_array().size() > 1u) {
            const Value& e0_1 = entries_arr_0->as_array()[1];
            CHECK_EQ(strf(e0_1, "_type"), "url");
            CHECK_EQ(strf(e0_1, "id"), "def456");
            CHECK_EQ(strf(e0_1, "ie_key"), "SpankBang");
            CHECK_EQ(strf(e0_1, "url"), "https://spankbang.com/ug0k-def456/playlist/big+ass+titties");
        }
    }
    {
        auto info = extract_url("https://txxx.com/videos/16574965/digital-desire-malena-morgan/", ctx);
        CHECK_EQ(numf(info, "age_limit"), 18);
        CHECK_EQ(numf(info, "dislike_count"), 10);
        CHECK_EQ(strf(info, "display_id"), "digital-desire-malena-morgan");
        CHECK_EQ(numf(info, "duration"), 694);
        CHECK_EQ(strf(info, "id"), "16574965");
        CHECK_EQ(numf(info, "like_count"), 500);
        CHECK_EQ(strf(info, "thumbnail"), "https://tn.txxx.tube/contents/videos_sources/16574000/16574965/screenshots/1.jpg");
        CHECK_EQ(strf(info, "title"), "Digital Desire - Malena Morgan");
        CHECK_EQ(strf(info, "uploader"), "Lois Argentum");
        CHECK_EQ(numf(info, "view_count"), 100000);
        CHECK_EQ(arr_size(info, "formats"), 2u);
        CHECK_EQ(fmt_str(info, 0, "format_id"), "720p");
        CHECK_EQ(fmt_str(info, 0, "url"), "https://cdn.example.com/tx/720.mp4");
        CHECK_EQ(fmt_num(info, 0, "quality"), 0);
        CHECK_EQ(fmt_str(info, 1, "format_id"), "360p");
        CHECK_EQ(fmt_str(info, 1, "url"), "https://cdn.example.com/tx/360.mp4");
        CHECK_EQ(fmt_num(info, 1, "quality"), 1);
    }
    {
        auto info = extract_url("https://porntop.com/video/101569/triple-threat-with-lia-lor-malena-morgan-and-dani-daniels/", ctx);
        CHECK_EQ(numf(info, "age_limit"), 18);
        CHECK_EQ(strf(info, "description"), "PT desc");
        CHECK_EQ(strf(info, "display_id"), "triple-threat-with-lia-lor-malena-morgan-and-dani-daniels");
        CHECK_EQ(numf(info, "duration"), 480);
        CHECK_EQ(strf(info, "id"), "101569");
        CHECK_EQ(numf(info, "timestamp"), 1609495200);
        CHECK_EQ(strf(info, "title"), "Triple Threat With Lia Lor, Malena Morgan And Dani Daniels");
        CHECK_EQ(arr_size(info, "thumbnails"), 1u);
        CHECK_EQ(thumb_url(info, 0), "https://tn.porntop.com/media/tn/sources/101569_1.jpg");
        CHECK_EQ(arr_size(info, "formats"), 2u);
        CHECK_EQ(fmt_str(info, 0, "format_id"), "720p");
        CHECK_EQ(fmt_str(info, 0, "url"), "https://cdn.example.com/tx/720.mp4");
        CHECK_EQ(fmt_num(info, 0, "quality"), 0);
        CHECK_EQ(fmt_str(info, 1, "format_id"), "360p");
        CHECK_EQ(fmt_str(info, 1, "url"), "https://cdn.example.com/tx/360.mp4");
        CHECK_EQ(fmt_num(info, 1, "quality"), 1);
    }
    return test_finish("test_extractors_group24");
}
