// Tests for src/extractors_group27.cpp (site extractors, group 27, Waves 1-3).
// The fetcher serves canned pages, so no real site is contacted.
// Fixtures are the same canned pages/JSON as in
// cpp/scripts/oracle_group27.py; expected values are from
// cpp/scripts/oracle_group27.out (fresh run 2026-12-08).
#include "extractor_base.hpp"
#include "extractors_group27.hpp"
#include "utils_url.hpp"

#include <ctime>
#include <functional>
#include <memory>
#include <string>
#include <utility>

#include "test_common.hpp"

using namespace ytdlp;

static const char* kM3u8Master = R"G27(#EXTM3U
#EXT-X-VERSION:3
#EXT-X-STREAM-INF:BANDWIDTH=800000,RESOLUTION=640x360,CODECS="avc1.4d401e,mp4a.40.2"
low.m3u8
#EXT-X-STREAM-INF:BANDWIDTH=2500000,RESOLUTION=1280x720,CODECS="avc1.64001f,mp4a.40.2"
high.m3u8
)G27";
static const char* kMpd = R"G27(<?xml version="1.0" encoding="UTF-8"?>
<MPD xmlns="urn:mpeg:dash:schema:mpd:2011" mediaPresentationDuration="PT60S" type="static">
  <Period id="p0" duration="PT60S">
    <AdaptationSet mimeType="video/mp4" contentType="video">
      <SegmentTemplate timescale="1" duration="6" media="seg-$Number$.m4s" initialization="init-$Bandwidth$.m4s"/>
      <Representation id="v720" bandwidth="2500000" width="1280" height="720" codecs="avc1.64001f" frameRate="30"/>
      <Representation id="v360" bandwidth="800000" width="640" height="360" codecs="avc1.4d401e"/>
    </AdaptationSet>
  </Period>
</MPD>)G27";

// ---- ebay ----
static const char* kEbayPage = R"G27(<html><head><title>Test Item Title | eBay</title></head><body><script>"video": {"playlistMap": {"HLS": "https://cdn.example.com/ebay/master.m3u8", "DASH": "https://cdn.example.com/ebay/manifest.mpd"}}</script></body></html>)G27";
static const char* kEbayLiveRecorded = R"G27({"LiveEvent:EV123": {"state": "RECORDED", "title": "Live Show", "description": "Live description.", "watchedCount": 1234, "startTime": "2026-01-01T00:00:00Z", "vendorEventId": "ev999", "replay": {"replayUrl": "https://cdn.example.com/ebaylive/master.m3u8"}, "hosts": [{"__ref": "User:host1"}], "tags": [{"__ref": "Tag:t1"}], "previewImage": {"__ref": "Image:img1"}}, "User:host1": {"userAccountName": "Host Name"}, "Tag:t1": {"name": "TagName"}, "Image:img1": {"url": "https://cdn.example.com/ebaylive/thumb.jpg"}})G27";
static const char* kEbayLiveUpcoming = R"G27({"LiveEvent:EV124": {"state": "UPCOMING", "title": "Future Show", "startTime": "2026-06-01T12:00:00Z", "vendorEventId": "ev998"}})G27";
static const char* kEbayLiveLive = R"G27({"LiveEvent:EV125": {"state": "LIVE", "title": "Live Now Show", "description": "On air.", "watchedCount": 55, "startTime": "2026-01-01T00:00:00Z", "vendorEventId": "ev999", "hosts": [{"__ref": "User:host1"}], "tags": [], "previewImage": {"__ref": "Image:img1"}}, "User:host1": {"userAccountName": "Host Name"}, "Tag:t1": {"name": "TagName"}, "Image:img1": {"url": "https://cdn.example.com/ebaylive/thumb.jpg"}})G27";
static const char* kEbayLiveAppContext = R"G27({"shoplive": {"accessKey": "key1"}})G27";
static const char* kEbayLiveShoplive = R"G27({"liveUrl": "https://cdn.example.com/ebaylive/live-master.m3u8"})G27";
static std::string ebay_live_page(const char* data, const char* app_context = nullptr) {
    std::string s = "<html><body><script>window.__APOLLO_DATA__ = ";
    s += data;
    s += ";</script>";
    if (app_context) {
        s += "<script>window.__APP_CONTEXT__ = ";
        s += app_context;
        s += ";</script>";
    }
    s += "</body></html>";
    return s;
}

// ---- wsj ----
static const char* kWsjGuid = "11111111-2222-3333-4444-555555555555";
static const char* kWsjJson = R"G27({"items": [{"name": "WSJ Video Title", "titletag": "Alt Title", "author": "Jane Doe", "editor": "ed123", "duration": 120, "formattedCreationDate": "2026-01-02", "keywords": ["markets", "stocks"], "hls": "https://cdn.example.com/wsj/master.m3u8", "videoMP4List": [{"url": "https://cdn.example.com/wsj/720.mp4", "bitrate": 2500, "width": 1280, "height": 720, "fps": 30}], "thumbnailList": [{"url": "https://cdn.example.com/wsj/thumb.jpg", "width": 640}]}]})G27";
static std::string wsj_article_page() {
    std::string s = "<html><body><iframe data-src=\"https://video-api.wsj.com/api-video/player/iframe.html?guid=";
    s += kWsjGuid;
    s += "\"></iframe></body></html>";
    return s;
}

// ---- s4c ----
static const char* kS4cDetails = R"G27({"full_prog_details": [{"programme_title": "S4C Programme", "series_title": "S4C Series", "series_id": "99", "full_billing": "  Programme description.  ", "duration": "15", "clic_aired": "2026-01-03", "last_tx": "2026-01-04"}]})G27";
static const char* kS4cPlayerConfig = R"G27({"application": "s4chttpl", "filename": "prog123", "poster": "https://cdn.example.com/s4c/poster.jpg", "subtitles": [{"0": "https://cdn.example.com/s4c/en.vtt", "1": "English", "3": "en"}, {"0": "https://cdn.example.com/s4c/cy.vtt", "1": "Cymraeg", "3": "cy"}]})G27";
static const char* kS4cStreaming = R"G27({"hls": "https://cdn.example.com/s4c/master.m3u8"})G27";
static const char* kS4cSeries = R"G27({"full_prog_details": [{"series_title": "S4C Series"}], "other_progs_in_series": [{"id": 111}, {"id": "222"}]})G27";

// ---- ruv ----
static const char* kRuvPage = R"G27(<html><head><meta property="og:title" content="Ruv Video Title"><meta property="og:description" content="Ruv description"><meta property="og:image" content="https://cdn.example.com/ruv/thumb.jpg"><meta property="article:published_time" content="2026-01-05T12:00:00Z"><link rel="canonical" href="https://www.ruv.is/node/12345"></head><body><script>video.src = "https://cdn.example.com/ruv/master.m3u8";</script></body></html>)G27";
static const char* kRuvSpila = R"G27({"data": {"Program": {"title": "Program Title", "image": "", "description": "Program desc", "short_description": "Short", "episodes": [{"rating": 0, "title": "01.02.2022", "duration": 1800, "file": "https://cdn.example.com/ruv/spila/master.m3u8", "image": "https://cdn.example.com/ruv/$$IMAGESIZE$$/poster.jpg", "firstrun": "2022-02-01T10:05:00Z", "description": "Episode desc", "clips": [{"time": "00:01:00", "text": "Chapter 1"}, {"time": "00:05:30", "text": "Chapter 2"}], "subtitles": [{"name": "en", "value": "https://cdn.example.com/ruv/spila/en.vtt"}]}]}}})G27";

// ---- lastfm ----
static const char* kLastFmTrackPage = R"G27(<html><body><a class="header-new-playlink" href="https://www.youtube.com/watch?v=abc123xyz">Play</a></body></html>)G27";
static const char* kLastFmTagP1 = R"G27(<html><body><div data-youtube-url="https://www.youtube.com/watch?v=aaa111"></div><div data-youtube-url="https://www.youtube.com/watch?v=bbb222"></div></body></html>)G27";
static const char* kLastFmEmpty = R"G27(<html><body><p>no videos here</p></body></html>)G27";
static const char* kLastFmUserP1 = R"G27(<html><body><div data-youtube-url="https://www.youtube.com/watch?v=ccc333"></div></body></html>)G27";

// ---- cnn ----
static const char* kCnnPage = R"G27(<html><head><title>CNN Page</title></head><body><script>window.env = {"TOP_AUTH_SERVICE_APP_ID": "app123"};</script><div data-component-name="video-player" data-media-id="me111" data-headline="CNN Headline 1" data-description="CNN desc 1" data-duration="120" data-publish-date="2026-01-06T08:00:00Z" data-video-slug="slug-1" data-poster-image-override='{"big": {"uri": "https://cdn.example.com/cnn/poster.jpg"}}' data-video-resource-parent-uri="stellar://abc"></div><div data-component-name="video-player" data-media-id="me222" data-headline="CNN Headline 2" data-description="CNN desc 2" data-duration="45" data-publish-date="2026-01-06T09:00:00Z" data-video-slug="slug-2"></div></body></html>)G27";
static const char* kCnnPageSingle = R"G27(<html><head><title>CNN Single</title></head><body><script>window.env = {"TOP_AUTH_SERVICE_APP_ID": "app123"};</script><div data-component-name="video-player" data-media-id="me333" data-headline="Single Headline" data-description="Single desc" data-duration="60" data-publish-date="2026-01-06T10:00:00Z" data-video-slug="slug-3"></div></body></html>)G27";
static const char* kCnnFave = R"G27({"files": [{"fileUri": "https://cdn.example.com/cnn/640x360_1000k.mp4"}, {"fileUri": "https://cdn.example.com/cnn/1280x720_2500k.mp4"}], "closedCaptions": {"types": [{"lang": "en", "track": {"url": "https://cdn.example.com/cnn/en.vtt", "label": "English"}}]}, "dateCreated": {"uts": 1767676800000}, "description": "Video desc from API", "headline": "API Headline", "lastModified": {"uts": 1767763200000}, "trt": 125})G27";
static const char* kCnnMedium = R"G27({"media": {"desktop": {"unprotected": {"unencrypted": {"url": "https://cdn.example.com/cnn/master.m3u8"}}}}})G27";
static const char* kCnnMediumEmpty = R"G27({"media": {}})G27";
static const char* kCnnIdPage = R"G27(<html><head><meta name="keywords" content="ekopedia, subsidi bbm, subsidi"><script type="application/ld+json">{"@context": "https://schema.org", "@type": "VideoObject", "name": "CNN Indonesia Title", "description": "CNN ID desc", "thumbnailUrl": "https://cdn.example.com/cnnid/thumb.jpg", "uploadDate": "2022-09-09T21:26:35+07:00", "duration": "PT120S", "embedUrl": "https://www.youtube.com/embed/xyz123", "author": {"@type": "Person", "name": "Asfahan Yahsyi"}}</script></head><body></body></html>)G27";

// ---- europa ----
static const char* kEuropaXml = R"G27(<?xml version="1.0" encoding="UTF-8"?>
<video>
  <info>
    <title><item><lg>en</lg><label>TRADE - Wikileaks on TTIP</label></item><item><lg>fr</lg><label>Titre FR</label></item></title>
    <description><item><lg>en</lg><label>NEW LIVE EC Midday press briefing</label></item></description>
    <thumburl>https://cdn.example.com/europa/thumb.jpg</thumburl>
    <date>2015-08-11</date>
    <duration>34</duration>
    <views>12345</views>
  </info>
  <files>
    <file><url>https://cdn.example.com/europa/en.mp4</url><lg>en</lg><lglabel>English</lglabel></file>
    <file><url>https://cdn.example.com/europa/fr.mp4</url><lg>fr</lg><lglabel>French</lglabel></file>
    <file><url>https://cdn.example.com/europa/int.mp4</url><lg>int</lg><lglabel>International</lglabel></file>
  </files>
</video>)G27";
static const char* kEuroparlPage = R"G27(<html><body><script id="__NEXT_DATA__" type="application/json">{"props": {"pageProps": {"mediaItem": {"title": "Plenary session", "mediaSubType": "Video"}}}}</script></body></html>)G27";
static const char* kEuroparlJson = R"G27({"id": "62388b15-d85b-4add-99aa-ba12ccf64f0d", "startDateTime": "2022-09-14T07:04:29Z", "meetingVideo": {"hlsUrl": "https://cdn.example.com/europarl/master.m3u8"}, "meetingVideos": []})G27";

// ---- rumble (Wave 2) ----
static const char* kRumbleEmbedJson = R"G27({"title": "Rumble Test Video", "pubDate": "2019-10-20T18:00:00Z", "duration": 234, "fps": 30, "live": 0, "author": {"name": "WMAR", "url": "https://rumble.com/c/WMAR"}, "i": "https://cdn.example.com/rumble/thumb.jpg", "t": [{"i": "https://cdn.example.com/rumble/t1.jpg", "w": 640, "h": 360}], "cc": {"en": {"path": "https://cdn.example.com/rumble/en.vtt", "language": "English"}}, "ua": {"mp4": {"720": {"url": "https://cdn.example.com/rumble/720.mp4", "meta": {"h": 720, "w": 1280, "bitrate": 2500, "size": 123456}}, "360": {"url": "https://cdn.example.com/rumble/360.mp4", "meta": {"w": 640}}}, "hls": [{"url": "https://cdn.example.com/rumble/master.m3u8", "meta": {}}], "tar": [{"url": "https://cdn.example.com/rumble/video.tar", "meta": {}}], "timeline": [{"url": "https://cdn.example.com/rumble/timeline.mp4", "meta": {"h": 360}}]}})G27";
static const char* kRumbleEmbedLiveJson = R"G27({"title": "Rumble Live Video", "pubDate": "2022-08-26T10:00:00Z", "duration": 999, "live": 2, "author": {"name": "Lofi Girl", "url": "https://rumble.com/c/LofiGirl"}, "i": "https://cdn.example.com/rumble/live-thumb.jpg", "ua": {"hls": [{"url": "https://cdn.example.com/rumble/live-master.m3u8", "meta": {}}]}})G27";
static const char* kRumblePage = R"G27(<html><head><title>Rumble Page</title></head><body><script src="https://rumble.com/embed/vb0ofn"></script><div class="media-description">Moose description here</div><span data-js="rumbles_up_votes">1,234</span><span data-js="rumbles_down_votes">56</span><script type="application/ld+json">{"@type": "VideoObject", "userInteractionCount": 98765}</script>Streamed on: <time datetime="2021-02-07T10:00:00Z">Feb 7, 2021</time></body></html>)G27";
static const char* kRumbleChP1 = R"G27(<html><body><a class="videostream__link" href="/vabc123-test-video.html">V1</a><a class="videostream__link" href="/vdef456-other.html">V2</a></body></html>)G27";
static const char* kRumbleChP2 = R"G27(<html><body><a class="videostream__link" href="/vghi789-third.html">V3</a></body></html>)G27";

// ---- twitcasting (Wave 2) ----
static const char* kTcB64Dmp = "91Vf9JCO1NTbuIjclR3ch12Ln5Wa0NXYjRXa3R3Lt92YuUGbw1WY4VmLuR2Yv8iOzBHd0hmIgojIsJXdisHI6ISZjJXdvNnIgwCMwADM2AiOi42bpRXYyVHZiACLicGcq5iMi1WdoR3Ln5Wa0NXYjRXa3R3Lt92YuUGbw1WY4VmLuR2Yv8iOzBHd0hmIgojIsJXVslWYuJWb1hGdis3WgojIyIye";
static const char* kTcPage = R"G27(<html><head><title>TwitCasting</title></head><body><div id="movietitle">Live #2357609</div><div id="authorcomment">Singer description.</div><div class="tw-player-duration-time">0:32</div>Total : Views 1,234<span data-toggle="true" datetime="2011-08-22T10:00:24Z"></span><div data-movie-playlist='{"2": [{"thumbnailUrl": "https://cdn.example.com/twitcasting/thumb.jpg", "duration": 32000, "source": {"url": "https://cdn.example.com/twitcasting/master.m3u8"}}]}'></div></body></html>)G27";
static const char* kTcPageB64 = R"G27(<html><head><title>TwitCasting</title></head><body><div id="movietitle">Live #3689740</div><div id="authorcomment">B64 description.</div><div class="tw-player-duration-time">1:00</div>Total : Views 5,678<span data-toggle="true" datetime="2012-02-11T10:00:24Z"></span><div data-movie-playlist=')G27";
static const char* kTcPageB64Tail = R"G27('></div></body></html>)G27";
static const char* kTcPagePassword = R"G27(<html><body><form method="POST"><input type="password" name="password"></form></body></html>)G27";
static const char* kTcPageMulti = R"G27(<html><head><title>TwitCasting</title></head><body><div id="movietitle">Live #2357610</div><div id="authorcomment">Multi description.</div><div class="tw-player-duration-time">0:50</div>Total : Views 999<span data-toggle="true" datetime="2011-08-22T10:00:24Z"></span><div data-movie-playlist='{"2": [{"thumbnailUrl": "https://cdn.example.com/twitcasting/t1.jpg", "duration": 30000, "source": {"url": "https://cdn.example.com/twitcasting/m1.m3u8"}}, {"thumbnailUrl": "https://cdn.example.com/twitcasting/t2.jpg", "duration": 20000, "source": {"url": "https://cdn.example.com/twitcasting/m2.m3u8"}}]}'></div></body></html>)G27";
static const char* kTcLiveJson = R"G27({"is_live": true})G27";
static const char* kTcLiveOfflineJson = R"G27({"is_live": false})G27";
static const char* kTcShowPage = R"G27(<html><body><a class="tw-movie-thumbnail2" href="/ivetesangalo/movie/9999999">Live</a></body></html>)G27";
static const char* kTcUserP1 = R"G27(<html><body><a class="tw-movie-thumbnail2" href="/natsuiromatsuri/movie/1111111">A</a><a class="tw-movie-thumbnail2" href="/natsuiromatsuri/movie/2222222">B</a><a href="/natsuiromatsuri/show/1-12345">next</a></body></html>)G27";
static const char* kTcUserP2 = R"G27(<html><body><a class="tw-movie-thumbnail2" href="/natsuiromatsuri/movie/3333333">C</a></body></html>)G27";

// ---- mixlr (Wave 2) ----
static const char* kMixlrEvent = R"G27({"data": {"attributes": {"title": "SUNCITY Live", "description": "Live desc", "starts_at": "2025-07-08T10:00:00Z", "started_at": "2025-07-08T10:00:09Z", "concurrent_view_count": 42, "heart_count": 100, "artwork_url": "https://cdn.example.com/mixlr/thumb.png", "broadcaster_id": "12345"}}, "included": [{"attributes": {"title": "Included Title", "started_at": "2025-07-08T10:00:00Z", "concurrent_view_count": 10, "heart_count": 5, "live": true, "progressive_stream_url": "https://cdn.example.com/mixlr/stream.mp3"}}]})G27";
static const char* kMixlrUpcoming = R"G27({"data": {"attributes": {"title": "Future Event", "starts_at": "2025-07-09T10:00:00Z"}}, "included": []})G27";
static const char* kMixlrRecording = R"G27({"data": {"attributes": {"file_format": "mp3", "url": "https://cdn.example.com/mixlr/rec.mp3", "title": "Recording Title", "description": "Rec desc", "created_at": "2024-02-21T18:00:00Z", "duration": 10968, "artwork_url": "https://cdn.example.com/mixlr/rec.jpg", "user_id": "8659190"}}})G27";

// ---- ninecninemedia (Wave 2) ----
static const char* kF4m = R"G27(<?xml version="1.0" encoding="UTF-8"?>
<manifest xmlns="http://ns.adobe.com/f4m/1.0">
  <baseURL>https://cdn.example.com/9c9/</baseURL>
  <mimeType>video/mp4</mimeType>
  <media bitrate="800" width="640" height="360" url="low.mp4"/>
  <media bitrate="2500" width="1280" height="720" url="high.mp4"/>
</manifest>)G27";
static const char* kNc9Content = R"G27({"Name": "WATCH: Truck rips ATM", "Desc": "Desc here", "BroadcastDateTime": "2021-11-22T10:00:00Z", "Episode": 5, "Season": {"Name": "Season 0", "Number": 0, "Id": 57974}, "Media": {"Name": "CTV News Toronto"}, "Tags": [{"Name": "tag1"}, {"Name": "tag2"}], "Genres": [{"Name": "News"}], "Images": [{"Url": "https://cdn.example.com/9c9/thumb.jpg", "Width": 2000, "Height": 1125}], "ContentPackages": [{"Id": 999, "Duration": 26.86}]})G27";
static const char* kNc9Package = R"G27({"HasClosedCaptions": true, "Duration": 26.86})G27";
static const char* kCp24Page = R"G27(<html><body><script>getAuthStates("2328005", "ctv");</script></body></html>)G27";

// ---- mit (Wave 2) ----
static const char* kMitPage = R"G27(<html><head><title>MIT DNA and Protein Sets</title></head><body><!-- a comment to strip --><script>ipadUrl: 'https://d123.cloudfront.net/', bitrates: [{"label": "720p", "url": "mp4:video/720.mp4", "width": 1280, "bitrate": 2500}, {"label": "360p", "url": "mp4:video/360.mp4", "width": 640, "bitrate": 800}]</script><div id="edit-title">MIT DNA and Protein Sets</div><div id="edit-description">MIT DNA description.</div><script>playlist: [{url: 'https://cdn.example.com/mit/thumb.jpg'}]</script></body></html>)G27";
static const char* kOcwPage = R"G27(<html><head><meta name="WT.cg_s" content="Lecture 7: Multiple Variables"><meta name="Description" content="In this lecture, the professor discussed multiple random variables."></head><body><script>ocw_embed_chapter_media('container', 'https://www.youtube.com/watch?v=EObHWIEKGjA', 'youtube')</script></body></html>)G27";

// ---- raywenderlich (Wave 2) ----
static const char* kRwLessonPage = R"G27(<html><head><meta property="og:image" content="https://cdn.example.com/rw/thumb.jpg"></head><body><div data-vimeo-id="248377018"></div></body></html>)G27";
static const char* kRwLessonApiPage = R"G27(<html><head><meta property="og:image" content="https://cdn.example.com/rw/videos/777/thumb.jpg"></head><body><div data-collection="{&quot;groups&quot;: [{&quot;id&quot;: 1}], &quot;contents&quot;: [{&quot;ordinal&quot;: 2, &quot;identifier&quot;: 777}]}"></div></body></html>)G27";
static const char* kRwVideoJson = R"G27({"video": {"name": "API Lesson Title", "description": "API lesson description", "duration": 133, "created_at": "2017-12-22T10:00:00Z", "clips": [{"provider_id": 248377019}]}})G27";
static const char* kRwCoursePage = R"G27(<html><head><meta property="og:title" content="Testing in iOS"></head><body><a href="/3530-testing-in-ios/lessons/1">L1</a><a href="/3530-testing-in-ios/lessons/2">L2</a><a href="/3530-testing-in-ios/lessons/1">L1 dup</a></body></html>)G27";

// ---- rbgtum (Wave 2) ----
static const char* kRbgPage = R"G27(<html><head><title>TUM-Live | Concepts of C++ programming (IN2377)</title></head><body><h1>Lecture: October 18. 2022</h1><script>"https://cdn.example.com/rbg/master.m3u8?token=abc"</script></body></html>)G27";
static const char* kRbgCourseJson = R"G27({"Name": "Funktionale Programmierung und Verifikation (IN0003)", "Streams": [{"ID": 111}, {"ID": 222}]})G27";
static const char* kRbgCourseWebPage = R"G27(<html><head><title>TUM-Live | Web Course Title</title></head><body><a href="/w/fpv/111">L1</a><a href="/w/fpv/222">L2</a></body></html>)G27";

// ---- foxnews (Wave 3) ----
static const char* kFoxFeed = R"G27(uid_6320653836112({"channel": {"item": {"guid": "6320653836112", "title": "Tucker Carlson joins Gutfeld!", "description": "Fox desc here.", "pubDate": "Fri, 17 Feb 2023 10:00:00 GMT", "media-group": {"media-content": [{"@attributes": {"url": "https://cdn.example.com/fox/master.m3u8", "type": "application/x-mpegURL", "duration": "404"}}, {"@attributes": {"url": "https://cdn.example.com/fox/720.mp4", "type": "video/mp4", "bitrate": "2500", "fileSize": "123456", "duration": "404"}}], "media-thumbnail": {"@attributes": {"url": "https://cdn.example.com/fox/thumb.jpg", "width": "1280", "height": "720"}}, "media-subTitle": {"@attributes": {"href": "https://cdn.example.com/fox/en.vtt", "lang": "en", "type": "text/vtt"}}}}}}) )G27";
static const char* kFoxArticlePage = R"G27(<html><body><div data-video-id="5116295019001"></div></body></html>)G27";
static const char* kFoxArticleEmbedPage = R"G27(<html><body><iframe src="//video.foxnews.com/v/embed.js?video_id=5748266721001"></iframe></body></html>)G27";

// ---- prankcast (Wave 3) ----
static const char* kPcShowreel = R"G27(<html><head></head><body><script id="__NEXT_DATA__" type="application/json">{"props": {"pageProps": {"ssr_data_showreel": {"user_name": "Devonanustart", "guests_json": "[{\"name\": \"Phonelosers\"}]", "start_date": "2022-08-25T10:00:00Z", "end_date": "2022-08-25T12:11:58Z", "broadcast_title": "Beverly is back like a heart attack!", "broadcast_url": "https://cdn.example.com/prankcast/audio/", "recording_hash": "abc123", "user_id": 4, "broadcast_description": "", "broadcast_category": "prank", "broadcast_tags": "prank call,prank,live show"}}}}</script></body></html>)G27";
static const char* kPcPost = R"G27(<html><head></head><body><script id="__NEXT_DATA__" type="application/json">{"props": {"pageProps": {"ssr_data_posts": {"post_title": "Happy National Rachel Day!", "post_body": "", "post_tags": "prank, fun, ", "user_id": 4, "user_name": "Devonanustart", "post_contents_json": "[{\"secure_url\": \"https://cdn.example.com/prankcast/post.mp3\", \"start_date\": \"2024-01-04 10:00:00\", \"duration\": 13175, \"category\": \"prank call\", \"guests_json\": \"[]\"}]"}}}}</script></body></html>)G27";

// ---- seznamzpravy (Wave 3) ----
static const char* kSznSdn = R"G27({"data": {"mp4": {"720p": {"url": "video/720.mp4", "resolution": [1280, 720], "bandwidth": 2500000, "codec": "avc1.64001f,mp4a.40.2"}, "360p": {"url": "video/360.mp4", "resolution": [640, 360], "bandwidth": 800000, "codec": "avc1.4d401e,mp4a.40.2"}}}, "pls": {"dash": {"url": "manifest.mpd"}, "hls": {"url": "master.m3u8"}}})G27";
static const char* kSznSdnLoc = R"G27({"Location": "https://live-a.sdn.szn.cz/v_39/59e468fe454f8472a96af9fa?fl=mdk,5c1e2840%7C"})G27";
static const char* kSznArticlePage = R"G27(<html><head><script type="application/ld+json">{"@context": "https://schema.org", "@type": "VideoObject", "name": "Article Title", "description": "Article description."}</script></head><body><iframe src="//www.seznamzpravy.cz/iframe/player?duration=241&src=https%3A%2F%2Fexample.com%2Fx"></iframe><iframe src="//www.seznamzpravy.cz/iframe/player?duration=100&src=https%3A%2F%2Fexample.com%2Fy"></iframe></body></html>)G27";
static const char* kSznUrl1 = "https://www.seznamzpravy.cz/iframe/player?duration=241&serviceSlug=zpravy&src=https%3A%2F%2Fv39-a.sdn.szn.cz%2Fv_39%2Fvmd%2F5999c902ea707c67d8e267a9%3Ffl%3Dmdk%2C432f65a0%257C&itemType=video&autoPlay=false&title=Sv%C4%9Bt+bez+obalu%3A+%C4%8Ce%C5%A1t%C3%AD+voj%C3%A1ci+na+mis%C3%ADch+%28kr%C3%A1tk%C3%A1+verze%29&series=Sv%C4%9Bt+bez+obalu&serviceName=Seznam+Zpr%C3%A1vy&poster=%2F%2Fd39-a.sdn.szn.cz%2Fd_39%2Fc_img_F_I%2FR5puJ.jpeg%3Ffl%3Dcro%2C0%2C0%2C1920%2C1080%257Cres%2C1200%2C%2C1%257Cjpg%2C80%2C%2C1&contentId=170889&splVersion=VOD";
static const char* kSznUrl2 = "https://www.seznamzpravy.cz/iframe/player?duration=null&serviceSlug=zpravy&src=https%3A%2F%2Fv39-a.sdn.szn.cz%2Fv_39%2Fvmd%2F5999c902ea707c67d8e267b%3Ffl%3Dmdk%2C432f65a0%257C&itemType=video&autoPlay=false&title=Live+Title&series=Live+Series&poster=%2F%2Fd39-a.sdn.szn.cz%2Fd_39%2Fc_img_F_I%2FR5puJ.jpeg%3Ffl%3Dcro%2C0%2C0%2C1920%2C1080%257Cres%2C1200%2C%2C1%257Cjpg%2C80%2C%2C1&contentId=185688&splVersion=VOD";

// ---- senategov (Wave 3) ----
static const char* kSenateIsvpPage = R"G27(<html><head><title>ISVP</title></head><body>player</body></html>)G27";
static const char* kSenateGovPage = R"G27(<html><head><meta property="og:title" content="Vaccines: Saving Lives, Ensuring Confidence, and Protecting Public Health | U.S. Senate Committee on Health, Education, Labor and Pensions"><meta property="og:description" content="Full Committee Hearing on September 9, 2020 at 6:00 AM"><meta property="og:image" content="https://www.help.senate.gov/assets/images/video-poster.png"><title>Vaccines: Saving Lives | HELP</title></head><body><iframe src="https://www.senate.gov/isvp/?auto_play=false&comm=help&filename=help090920&poster=https://www.help.senate.gov/assets/images/video-poster.png&stt=950"></iframe></body></html>)G27";

// ---- nfb (Wave 3) ----
static const char* kNfbFilmPage = R"G27(<html><head><script type="application/ld+json">{"@context": "https://schema.org", "@type": "VideoObject", "name": "Trafficopter", "description": "Film description.", "duration": "PT600S", "uploadDate": "1972-01-01", "thumbnailUrl": "https://cdn.example.com/nfb/thumb.jpg"}</script></head><body><script>window.PLAYER_OPTIONS["player-1"] = {"overlay": {"url": "https://www.nfb.ca/film/trafficopter/"}, "source": "https://cdn.example.com/nfb/master.m3u8", "dvSource": "https://cdn.example.com/nfb/dv.m3u8", "poster": "https://cdn.example.com/nfb/thumb.jpg"};</script><script>'nfb_version_title': 'Trafficopter', 'nfb_version_year': '1972'</script><div id="tabSynopsis"><p>Film description.</p></div><span itemprop="director">Barrie Howells</span></body></html>)G27";
static const char* kNfbEpPage = R"G27(<html><head></head><body><script>window.PLAYER_OPTIONS["player-1"] = {"overlay": {"url": "https://www.nfb.ca/film/true-north-episode9-true-north-finale-making-it/"}, "source": "https://cdn.example.com/nfb/master.m3u8", "poster": "https://cdn.example.com/nfb/ep9.jpg"};</script><script>episodesData: {"ep9": {"embed_url": "https://www.nfb.ca/film/true-north-episode9-true-north-finale-making-it/", "description": "We catch up with each player in the midst of their journey.", "thumbnail_url": "https://cdn.example.com/nfb/ep9.jpg", "data_layer": {"episodeMaker": "Ryan Sidhoo", "episodeYear": 2018, "episodeTitle": "Finale: Making It", "seasonTitle": "Season 1", "seriesTitle": "True North: Inside the Rise of Toronto Basketball"}}}</script></body></html>)G27";
static const char* kNfbNorthPage = R"G27(<html><head></head><body><script>window.PLAYER_OPTIONS["player-1"] = {"overlay": {"url": "https://www.nfb.ca/film/north-star-episode-1-observation/"}, "source": "https://cdn.example.com/nfb/master.m3u8", "poster": "https://cdn.example.com/nfb/north1.jpg"};</script><script>episodesData: {"ep1": {"embed_url": "https://www.nfb.ca/film/north-star-episode-1-observation/", "description": "North Star episode description.", "thumbnail_url": "https://cdn.example.com/nfb/north1.jpg", "data_layer": {"episodeMaker": "Patrick Bossé", "episodeYear": 2023, "episodeTitle": "Observation", "seasonTitle": "Season 1", "seriesTitle": "North Star"}}}</script></body></html>)G27";
static const char* kNfbSeriesPage = R"G27(<html><head></head><body><script>window.PLAYER_OPTIONS["player-1"] = {"overlay": {"url": "https://www.nfb.ca/film/true-north-episode9-true-north-finale-making-it/"}, "source": "https://cdn.example.com/nfb/master.m3u8", "poster": "https://cdn.example.com/nfb/ep9.jpg"};</script><script>episodesData: {"ep9": {"embed_url": "https://www.nfb.ca/film/true-north-episode9-true-north-finale-making-it/", "description": "We catch up with each player in the midst of their journey.", "thumbnail_url": "https://cdn.example.com/nfb/ep9.jpg", "data_layer": {"episodeMaker": "Ryan Sidhoo", "episodeYear": 2018, "episodeTitle": "Finale: Making It", "seasonTitle": "Season 1", "seriesTitle": "True North: Inside the Rise of Toronto Basketball"}}, "ep1": {"embed_url": "https://www.nfb.ca/film/true-north-episode1-true-north-beginnings/", "description": "Episode 1 description.", "thumbnail_url": "https://cdn.example.com/nfb/ep1.jpg", "data_layer": {"episodeMaker": "Ryan Sidhoo", "episodeYear": 2018, "episodeTitle": "Beginnings", "seasonTitle": "Season 1", "seriesTitle": "True North: Inside the Rise of Toronto Basketball"}}, "other": {"embed_url": "https://example.com/other-video", "description": "Not an NFB video.", "thumbnail_url": "https://example.com/other.jpg", "data_layer": {"episodeMaker": "Someone"}}}</script></body></html>)G27";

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
        // ebay
        if (starts_with(url, "https://www.ebay.com/itm/123456789012"))
            return FetchResult{kEbayPage, url};
        if (starts_with(url, "https://www.ebay.com/ebaylive/events/EV123"))
            return FetchResult{ebay_live_page(kEbayLiveRecorded), url};
        if (starts_with(url, "https://www.ebay.com/ebaylive/events/EV124"))
            return FetchResult{ebay_live_page(kEbayLiveUpcoming), url};
        if (starts_with(url, "https://www.ebay.com/ebaylive/events/EV125"))
            return FetchResult{ebay_live_page(kEbayLiveLive, kEbayLiveAppContext), url};
        if (starts_with(url, "https://config.shoplive.cloud/key1/ev999.json"))
            return FetchResult{kEbayLiveShoplive, url};
        if (starts_with(url, "https://cdn.example.com/ebay/master.m3u8"))
            return FetchResult{kM3u8Master, url};
        if (starts_with(url, "https://cdn.example.com/ebay/manifest.mpd"))
            return FetchResult{kMpd, url};
        if (starts_with(url, "https://cdn.example.com/ebaylive/master.m3u8"))
            return FetchResult{kM3u8Master, url};
        if (starts_with(url, "https://cdn.example.com/ebaylive/live-master.m3u8"))
            return FetchResult{kM3u8Master, url};
        // wsj
        if (starts_with(url, "http://video-api.wsj.com/api-video/find_all_videos.asp"))
            return FetchResult{kWsjJson, url};
        if (starts_with(url, "https://www.wsj.com/articles/test-article"))
            return FetchResult{wsj_article_page(), url};
        if (starts_with(url, "https://cdn.example.com/wsj/master.m3u8"))
            return FetchResult{kM3u8Master, url};
        // s4c
        if (starts_with(url, "https://www.s4c.cymru/df/full_prog_details"))
            return FetchResult{kS4cDetails, url};
        if (starts_with(url, "https://player-api.s4c-cdn.co.uk/player-configuration/prod"))
            return FetchResult{kS4cPlayerConfig, url};
        if (starts_with(url, "https://player-api.s4c-cdn.co.uk/streaming-urls/prod"))
            return FetchResult{kS4cStreaming, url};
        if (starts_with(url, "https://www.s4c.cymru/df/series_details"))
            return FetchResult{kS4cSeries, url};
        if (starts_with(url, "https://cdn.example.com/s4c/master.m3u8"))
            return FetchResult{kM3u8Master, url};
        // ruv
        if (starts_with(url, "https://www.ruv.is/node/test123"))
            return FetchResult{kRuvPage, url};
        if (starts_with(url, "https://www.ruv.is/gql/"))
            return FetchResult{kRuvSpila, url};
        if (starts_with(url, "https://cdn.example.com/ruv/master.m3u8"))
            return FetchResult{kM3u8Master, url};
        if (starts_with(url, "https://cdn.example.com/ruv/spila/master.m3u8"))
            return FetchResult{kM3u8Master, url};
        // lastfm
        if (starts_with(url, "https://www.last.fm/music/Artist/Album/TrackName"))
            return FetchResult{kLastFmTrackPage, url};
        if (starts_with(url, "https://www.last.fm/tag/rock")) {
            if (contains(url, "page=2")) return FetchResult{kLastFmEmpty, url};
            return FetchResult{kLastFmTagP1, url};
        }
        if (starts_with(url, "https://www.last.fm/user/someuser/playlists/abc123")) {
            if (contains(url, "page=2")) return FetchResult{kLastFmEmpty, url};
            return FetchResult{kLastFmUserP1, url};
        }
        // cnn
        if (starts_with(url, "https://edition.cnn.com/2024/06/11/politics/video/test-video-digvid"))
            return FetchResult{kCnnPage, url};
        if (starts_with(url, "https://edition.cnn.com/2026/01/06/media/single-video-digvid"))
            return FetchResult{kCnnPageSingle, url};
        if (starts_with(url, "https://fave.api.cnn.io/v1/video"))
            return FetchResult{kCnnFave, url};
        if (starts_with(url, "https://medium.ngtv.io/v2/media/me111/desktop"))
            return FetchResult{kCnnMedium, url};
        if (starts_with(url, "https://medium.ngtv.io/v2/media/me222/desktop"))
            return FetchResult{kCnnMediumEmpty, url};
        if (starts_with(url, "https://medium.ngtv.io/v2/media/me333/desktop"))
            return FetchResult{kCnnMediumEmpty, url};
        if (starts_with(url, "https://cdn.example.com/cnn/master.m3u8"))
            return FetchResult{kM3u8Master, url};
        if (starts_with(url, "https://www.cnnindonesia.com/ekonomi/20220909212635-89-845885/"))
            return FetchResult{kCnnIdPage, url};
        // europa
        if (starts_with(url, "http://ec.europa.eu/avservices/video/player/playlist.cfm"))
            return FetchResult{kEuropaXml, url};
        if (starts_with(url, "https://multimedia.europarl.europa.eu/en/webstreaming/plenary-session_20220914-0900-PLENARY"))
            return FetchResult{kEuroparlPage, url};
        if (starts_with(url, "https://acs-api.europarl.connectedviews.eu/api/FullMeeting"))
            return FetchResult{kEuroparlJson, url};
        if (starts_with(url, "https://cdn.example.com/europarl/master.m3u8"))
            return FetchResult{kM3u8Master, url};
        // rumble (Wave 2)
        if (starts_with(url, "https://rumble.com/embedJS/u3/"))
            return FetchResult{url.find("v5pv5f") != std::string::npos ? kRumbleEmbedJson : kRumbleEmbedLiveJson, url};
        if (starts_with(url, "https://www.rumble.com/vdmum1-moose-the-dog.html"))
            return FetchResult{kRumblePage, url};
        if (starts_with(url, "https://rumble.com/c/Styxhexenhammer666")) {
            if (contains(url, "page=3")) return std::nullopt;
            if (contains(url, "page=2")) return FetchResult{kRumbleChP2, url};
            return FetchResult{kRumbleChP1, url};
        }
        if (starts_with(url, "https://cdn.example.com/rumble/master.m3u8"))
            return FetchResult{kM3u8Master, url};
        if (starts_with(url, "https://cdn.example.com/rumble/live-master.m3u8"))
            return FetchResult{kM3u8Master, url};
        // twitcasting (Wave 2)
        if (starts_with(url, "https://twitcasting.tv/ivetesangalo/movie/2357609"))
            return FetchResult{kTcPage, url};
        if (starts_with(url, "https://twitcasting.tv/ivetesangalo/movie/2357610"))
            return FetchResult{kTcPageMulti, url};
        if (starts_with(url, "https://twitcasting.tv/mttbernardini/movie/3689740"))
            return FetchResult{std::string(kTcPageB64) + kTcB64Dmp + kTcPageB64Tail, url};
        if (starts_with(url, "https://twitcasting.tv/someone/movie/1"))
            return FetchResult{kTcPagePassword, url};
        if (starts_with(url, "https://frontendapi.twitcasting.tv/watch/user/ivetesangalo"))
            return FetchResult{kTcLiveJson, url};
        if (starts_with(url, "https://frontendapi.twitcasting.tv/watch/user/c:unusedlive"))
            return FetchResult{kTcLiveOfflineJson, url};
        if (starts_with(url, "https://twitcasting.tv/ivetesangalo/show/"))
            return FetchResult{kTcShowPage, url};
        if (starts_with(url, "https://twitcasting.tv/natsuiromatsuri/show/1-12345"))
            return FetchResult{kTcUserP2, url};
        if (starts_with(url, "https://twitcasting.tv/natsuiromatsuri/show"))
            return FetchResult{kTcUserP1, url};
        if (starts_with(url, "https://cdn.example.com/twitcasting/master.m3u8"))
            return FetchResult{kM3u8Master, url};
        if (starts_with(url, "https://cdn.example.com/twitcasting/master2.m3u8"))
            return FetchResult{kM3u8Master, url};
        if (starts_with(url, "https://cdn.example.com/twitcasting/m1.m3u8"))
            return FetchResult{kM3u8Master, url};
        if (starts_with(url, "https://cdn.example.com/twitcasting/m2.m3u8"))
            return FetchResult{kM3u8Master, url};
        // mixlr (Wave 2)
        if (starts_with(url, "https://api.mixlr.com/v3/channels/suncity-104-9fm/events/4387115"))
            return FetchResult{kMixlrEvent, url};
        if (starts_with(url, "https://api.mixlr.com/v3/channels/brcountdown/events/4395480"))
            return FetchResult{kMixlrUpcoming, url};
        if (starts_with(url, "https://api.mixlr.com/v3/channels/biblewayng/recordings/2375193"))
            return FetchResult{kMixlrRecording, url};
        // ninecninemedia (Wave 2): manifest branches before the package branch.
        if (starts_with(url, "http://capi.9c9media.com/destinations/ctv/platforms/desktop/contents/2328005/contentpackages/999/manifest.m3u8"))
            return FetchResult{kM3u8Master, url};
        if (starts_with(url, "http://capi.9c9media.com/destinations/ctv/platforms/desktop/contents/2328005/contentpackages/999/manifest.f4m"))
            return FetchResult{kF4m, url};
        if (starts_with(url, "http://capi.9c9media.com/destinations/ctv/platforms/desktop/contents/2328005/contentpackages/999/manifest.mpd"))
            return FetchResult{kMpd, url};
        if (starts_with(url, "http://capi.9c9media.com/destinations/ctv/platforms/desktop/contents/2328005/contentpackages/999/"))
            return FetchResult{kNc9Package, url};
        if (starts_with(url, "http://capi.9c9media.com/destinations/ctv/platforms/desktop/contents/2328005/"))
            return FetchResult{kNc9Content, url};
        if (starts_with(url, "https://www.cp24.com/news/video-shows-atm"))
            return FetchResult{kCp24Page, url};
        // mit (Wave 2)
        if (starts_with(url, "http://techtv.mit.edu/videos/25418"))
            return FetchResult{kMitPage, url};
        if (starts_with(url, "http://ocw.mit.edu/courses/electrical-engineering-and-computer-science/6-041-probabilistic-systems-analysis-and-applied-probability-fall-2010/video-lectures/lecture-7-multiple-variables-expectations-independence/"))
            return FetchResult{kOcwPage, url};
        // raywenderlich (Wave 2): lesson branches before the course branch.
        if (starts_with(url, "https://www.raywenderlich.com/3530-testing-in-ios/lessons/1"))
            return FetchResult{kRwLessonPage, url};
        if (starts_with(url, "https://www.raywenderlich.com/3530-testing-in-ios/lessons/2"))
            return FetchResult{kRwLessonApiPage, url};
        if (starts_with(url, "https://videos.raywenderlich.com/api/v1/videos/777.json"))
            return FetchResult{kRwVideoJson, url};
        if (starts_with(url, "https://www.raywenderlich.com/3530-testing-in-ios"))
            return FetchResult{kRwCoursePage, url};
        // rbgtum (Wave 2)
        if (starts_with(url, "https://live.rbg.tum.de/w/cpp/22128"))
            return FetchResult{kRbgPage, url};
        if (starts_with(url, "https://cdn.example.com/rbg/master.m3u8"))
            return FetchResult{kM3u8Master, url};
        if (starts_with(url, "https://live.rbg.tum.de/api/courses/fpv/"))
            return FetchResult{kRbgCourseJson, url};
        if (starts_with(url, "https://live.rbg.tum.de/api/courses/webtest/"))
            return FetchResult{"{}", url};
        if (starts_with(url, "https://live.rbg.tum.de/old/course/2023/W/webtest"))
            return FetchResult{kRbgCourseWebPage, url};
        // foxnews (Wave 3)
        if (starts_with(url, "https://api.foxnews.com/v3/video-player/6320653836112"))
            return FetchResult{kFoxFeed, url};
        if (starts_with(url, "https://cdn.example.com/fox/master.m3u8"))
            return FetchResult{kM3u8Master, url};
        if (starts_with(url, "https://www.foxnews.com/politics/2016/09/08/buzz-about-bud"))
            return FetchResult{kFoxArticlePage, url};
        if (starts_with(url, "https://www.foxnews.com/us/2018/03/09/parkland-survivor"))
            return FetchResult{kFoxArticleEmbedPage, url};
        // prankcast (Wave 3)
        if (starts_with(url, "https://prankcast.com/Devonanustart/showreel/1561-"))
            return FetchResult{kPcShowreel, url};
        if (starts_with(url, "https://prankcast.com/devonanustart/posts/6214-"))
            return FetchResult{kPcPost, url};
        // seznamzpravy (Wave 3)
        if (starts_with(url, "https://v39-a.sdn.szn.cz/v_39/vmd/5999c902ea707c67d8e267a9"))
            return FetchResult{kSznSdn, url};
        if (starts_with(url, "https://v39-a.sdn.szn.cz/v_39/vmd/5999c902ea707c67d8e267b"))
            return FetchResult{kSznSdnLoc, url};
        if (starts_with(url, "https://live-a.sdn.szn.cz/v_39/59e468fe454f8472a96af9fa"))
            return FetchResult{kSznSdn, url};
        if (starts_with(url, "https://v39-a.sdn.szn.cz/v_39/vmd/master.m3u8"))
            return FetchResult{kM3u8Master, url};
        if (starts_with(url, "https://live-a.sdn.szn.cz/v_39/master.m3u8"))
            return FetchResult{kM3u8Master, url};
        if (starts_with(url, "https://www.seznamzpravy.cz/clanek/jejich-svet"))
            return FetchResult{kSznArticlePage, url};
        // senategov (Wave 3): the first m3u8 alternative is not served (fails,
        // fatal=False), the second (msl3archive) is.
        if (starts_with(url, "http://www.senate.gov/isvp/?comm=judiciary"))
            return FetchResult{kSenateIsvpPage, url};
        if (starts_with(url, "https://www-senate-gov-msl3archive.akamaized.net/judiciary/judiciary031715_1/master.m3u8"))
            return FetchResult{kM3u8Master, url};
        if (starts_with(url, "https://www.help.senate.gov/hearings/vaccines-saving-lives"))
            return FetchResult{kSenateGovPage, url};
        if (starts_with(url, "https://www.senate.gov/isvp/?auto_play=false&comm=help"))
            return FetchResult{kSenateIsvpPage, url};
        if (starts_with(url, "https://www-senate-gov-msl3archive.akamaized.net/help/help090920_1/master.m3u8"))
            return FetchResult{kM3u8Master, url};
        // nfb (Wave 3)
        if (starts_with(url, "https://www.nfb.ca/film/trafficopter/"))
            return FetchResult{kNfbFilmPage, url};
        if (starts_with(url, "https://www.nfb.ca/series/true-north-inside-the-rise-of-toronto-basketball/season1/episode9/"))
            return FetchResult{kNfbEpPage, url};
        if (starts_with(url, "https://www.nfb.ca/film/north-star-episode-1-observation/"))
            return FetchResult{kNfbNorthPage,
                              "https://www.nfb.ca/series/north-star/season1/episode1/"};
        if (starts_with(url, "https://www.nfb.ca/series/true-north-inside-the-rise-of-toronto-basketball/season1/episode1"))
            return FetchResult{kNfbSeriesPage, url};
        if (starts_with(url, "https://cdn.example.com/nfb/master.m3u8"))
            return FetchResult{kM3u8Master, url};
        if (starts_with(url, "https://cdn.example.com/nfb/dv.m3u8"))
            return FetchResult{kM3u8Master, url};
        if (url.size() >= 4 && url.compare(url.size() - 4, 4, ".mpd") == 0)
            return FetchResult{kMpd, url};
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
static double fmt_num(const Value& info, size_t i, const char* key) {
    const Value* f = getf(info, "formats");
    if (!f || !f->is_array() || i >= f->as_array().size()) return -1;
    return numf(f->as_array()[i], key);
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
static double chapter_num(const Value& info, size_t i, const char* key) {
    const Value* f = getf(info, "chapters");
    if (!f || !f->is_array() || i >= f->as_array().size()) return -1;
    return numf(f->as_array()[i], key);
}
static std::string chapter_str(const Value& info, size_t i, const char* key) {
    const Value* f = getf(info, "chapters");
    if (!f || !f->is_array() || i >= f->as_array().size()) return std::string("\x01");
    return strf(f->as_array()[i], key);
}

int main() {
    auto ctx = ctx_for();

    // ---- ebay ----
    {
        auto info = extract_url("https://www.ebay.com/itm/123456789012", ctx);
        CHECK_EQ(strf(info, "id"), "123456789012");
        CHECK_EQ(strf(info, "title"), "Test Item Title");
        CHECK_EQ(arr_size(info, "formats"), 4);
        CHECK_EQ(fmt_id(info, 0), "800");
        CHECK_EQ(fmt_url(info, 0), "https://cdn.example.com/ebay/low.m3u8");
        CHECK_EQ(fmt_id(info, 1), "2500");
        CHECK_EQ(fmt_url(info, 1), "https://cdn.example.com/ebay/high.m3u8");
        CHECK_EQ(fmt_id(info, 2), "v720");
        CHECK_EQ(fmt_id(info, 3), "v360");
    }
    {
        auto info = extract_url("https://www.ebay.com/ebaylive/events/EV123", ctx);
        CHECK_EQ(strf(info, "id"), "EV123");
        CHECK_EQ(strf(info, "live_status"), "was_live");
        CHECK_EQ(strf(info, "title"), "Live Show");
        CHECK_EQ(strf(info, "description"), "Live description.");
        CHECK_EQ(strf(info, "uploader"), "Host Name");
        CHECK_EQ(strf(info, "uploader_id"), "host1");
        CHECK_EQ(strf(info, "thumbnail"), "https://cdn.example.com/ebaylive/thumb.jpg");
        CHECK_EQ(arr_size(info, "tags"), 1);
        CHECK_EQ(arr_str(info, "tags", 0), "TagName");
        CHECK_NEAR(numf(info, "view_count"), 1234, 0.001);
        CHECK_NEAR(numf(info, "release_timestamp"), 1767225600, 0.001);
        CHECK_EQ(arr_size(info, "formats"), 2);
        CHECK_EQ(fmt_id(info, 0), "800");
        CHECK_EQ(fmt_url(info, 1), "https://cdn.example.com/ebaylive/high.m3u8");
    }
    {
        // Upcoming with a start time: Python raises raise_no_formats
        // (expected ExtractorError); the C++ port throws the same kind.
        CHECK_THROWS(extract_url("https://www.ebay.com/ebaylive/events/EV124", ctx));
    }
    {
        auto info = extract_url("https://www.ebay.com/ebaylive/events/EV125", ctx);
        CHECK_EQ(strf(info, "id"), "EV125");
        CHECK_EQ(strf(info, "live_status"), "is_live");
        CHECK_EQ(strf(info, "title"), "Live Now Show");
        CHECK_NEAR(numf(info, "view_count"), 55, 0.001);
        CHECK_EQ(arr_size(info, "formats"), 2);
        CHECK_EQ(fmt_url(info, 0), "https://cdn.example.com/ebaylive/low.m3u8");
    }

    // ---- wsj ----
    {
        auto info = extract_url("https://video-api.wsj.com/api-video/player/iframe.html?guid=11111111-2222-3333-4444-555555555555", ctx);
        CHECK_EQ(strf(info, "id"), "11111111-2222-3333-4444-555555555555");
        CHECK_EQ(strf(info, "title"), "WSJ Video Title");
        CHECK_EQ(strf(info, "creator"), "Jane Doe");
        CHECK_EQ(strf(info, "uploader_id"), "ed123");
        CHECK_EQ(strf(info, "upload_date"), "20260102");
        CHECK_NEAR(numf(info, "duration"), 120, 0.001);
        CHECK_EQ(arr_size(info, "categories"), 2);
        CHECK_EQ(arr_str(info, "categories", 0), "markets");
        CHECK_EQ(thumb_url(info, 0), "https://cdn.example.com/wsj/thumb.jpg");
        CHECK_EQ(arr_size(info, "formats"), 3);
        CHECK_EQ(fmt_id(info, 0), "hls-800");
        CHECK_EQ(fmt_url(info, 0), "https://cdn.example.com/wsj/low.m3u8");
        CHECK_EQ(fmt_id(info, 1), "hls-2500");
        CHECK_EQ(fmt_id(info, 2), "http-2500");
        CHECK_EQ(fmt_url(info, 2), "https://cdn.example.com/wsj/720.mp4");
        CHECK_NEAR(fmt_num(info, 2, "tbr"), 2500, 0.001);
    }
    {
        auto info = extract_url("https://www.wsj.com/articles/test-article", ctx);
        CHECK_EQ(strf(info, "_type"), "url");
        CHECK_EQ(strf(info, "ie_key"), "WSJ");
        CHECK_EQ(strf(info, "url"), "wsj:11111111-2222-3333-4444-555555555555");
        CHECK_EQ(strf(info, "id"), "11111111-2222-3333-4444-555555555555");
    }

    // ---- s4c ----
    {
        auto info = extract_url("https://www.s4c.cymru/clic/programme/12345", ctx);
        CHECK_EQ(strf(info, "id"), "12345");
        CHECK_EQ(strf(info, "title"), "S4C Programme");
        CHECK_EQ(strf(info, "description"), "Programme description.");
        CHECK_EQ(strf(info, "series"), "S4C Series");
        CHECK_EQ(strf(info, "series_id"), "99");
        CHECK_EQ(strf(info, "upload_date"), "20260103");
        CHECK_EQ(strf(info, "release_date"), "20260104");
        CHECK_NEAR(numf(info, "duration"), 900, 0.001);
        CHECK_EQ(strf(info, "thumbnail"), "https://cdn.example.com/s4c/poster.jpg");
        CHECK_EQ(subs_url(info, "en"), "https://cdn.example.com/s4c/en.vtt");
        CHECK_EQ(subs_str(info, "en", 0, "name"), "English");
        CHECK_EQ(subs_url(info, "cy"), "https://cdn.example.com/s4c/cy.vtt");
        CHECK_EQ(arr_size(info, "formats"), 2);
        CHECK_EQ(fmt_id(info, 0), "hls-800");
        CHECK_EQ(fmt_url(info, 1), "https://cdn.example.com/s4c/high.m3u8");
    }
    {
        auto info = extract_url("https://www.s4c.cymru/clic/series/777", ctx);
        CHECK_EQ(strf(info, "_type"), "playlist");
        CHECK_EQ(strf(info, "id"), "777");
        CHECK_EQ(strf(info, "title"), "S4C Series");
        CHECK_EQ(arr_size(info, "entries"), 2);
        CHECK_EQ(entry_str(info, 0, "url"), "https://www.s4c.cymru/clic/programme/111");
        CHECK_EQ(entry_str(info, 0, "ie_key"), "S4C");
        CHECK_EQ(entry_str(info, 0, "id"), "111");
        CHECK_EQ(entry_str(info, 1, "id"), "222");
    }

    // ---- ruv ----
    {
        auto info = extract_url("https://www.ruv.is/node/test123", ctx);
        CHECK_EQ(strf(info, "id"), "12345");
        CHECK_EQ(strf(info, "display_id"), "test123");
        CHECK_EQ(strf(info, "title"), "Ruv Video Title");
        CHECK_EQ(strf(info, "description"), "Ruv description");
        CHECK_EQ(strf(info, "thumbnail"), "https://cdn.example.com/ruv/thumb.jpg");
        CHECK_NEAR(numf(info, "timestamp"), 1767614400, 0.001);
        CHECK_EQ(arr_size(info, "formats"), 2);
        CHECK_EQ(fmt_id(info, 0), "hls-800");
        CHECK_EQ(fmt_url(info, 1), "https://cdn.example.com/ruv/high.m3u8");
    }
    {
        auto info = extract_url("https://www.ruv.is/sjonvarp/spila/ithrottir/30657/9jcnd4", ctx);
        CHECK_EQ(strf(info, "id"), "9jcnd4");
        CHECK_EQ(strf(info, "title"), "01.02.2022");
        CHECK_EQ(strf(info, "description"), "Episode desc");
        CHECK_EQ(strf(info, "thumbnail"), "https://cdn.example.com/ruv/1960/poster.jpg");
        CHECK_NEAR(numf(info, "timestamp"), 1643709900, 0.001);
        CHECK_NEAR(numf(info, "age_limit"), 0, 0.001);
        CHECK_EQ(subs_url(info, "en"), "https://cdn.example.com/ruv/spila/en.vtt");
        CHECK_EQ(subs_str(info, "en", 0, "ext"), "vtt");
        CHECK_EQ(arr_size(info, "chapters"), 2);
        CHECK_NEAR(chapter_num(info, 0, "start_time"), 60, 0.001);
        CHECK_EQ(chapter_str(info, 0, "title"), "Chapter 1");
        CHECK_NEAR(chapter_num(info, 1, "start_time"), 330, 0.001);
        CHECK_EQ(arr_size(info, "formats"), 2);
        CHECK_EQ(fmt_id(info, 0), "800");
        CHECK_EQ(fmt_url(info, 1), "https://cdn.example.com/ruv/spila/high.m3u8");
    }

    // ---- lastfm ----
    {
        auto info = extract_url("https://www.last.fm/music/Artist/Album/TrackName", ctx);
        CHECK_EQ(strf(info, "_type"), "url");
        CHECK_EQ(strf(info, "ie_key"), "Youtube");
        CHECK_EQ(strf(info, "url"), "https://www.youtube.com/watch?v=abc123xyz");
    }
    {
        auto info = extract_url("https://www.last.fm/tag/rock", ctx);
        CHECK_EQ(strf(info, "_type"), "playlist");
        CHECK_EQ(strf(info, "id"), "rock");
        CHECK_EQ(arr_size(info, "entries"), 2);
        CHECK_EQ(entry_str(info, 0, "url"), "https://www.youtube.com/watch?v=aaa111");
        CHECK_EQ(entry_str(info, 0, "ie_key"), "Youtube");
        CHECK_EQ(entry_str(info, 1, "url"), "https://www.youtube.com/watch?v=bbb222");
    }
    {
        auto info = extract_url("https://www.last.fm/user/someuser/playlists/abc123", ctx);
        CHECK_EQ(strf(info, "_type"), "playlist");
        CHECK_EQ(strf(info, "id"), "abc123");
        CHECK_EQ(arr_size(info, "entries"), 1);
        CHECK_EQ(entry_str(info, 0, "url"), "https://www.youtube.com/watch?v=ccc333");
    }

    // ---- cnn ----
    {
        auto info = extract_url("https://edition.cnn.com/2024/06/11/politics/video/test-video-digvid", ctx);
        CHECK_EQ(strf(info, "_type"), "playlist");
        CHECK_EQ(strf(info, "id"), "2024/06/11/politics/video/test-video-digvid");
        CHECK_EQ(arr_size(info, "entries"), 2);
        const Value* e0 = getf(info, "entries")->as_array().data();
        CHECK_EQ(strf(*e0, "id"), "me111");
        CHECK_EQ(strf(*e0, "display_id"), "slug-1");
        CHECK_EQ(strf(*e0, "title"), "API Headline");
        CHECK_EQ(strf(*e0, "description"), "Video desc from API");
        CHECK_NEAR(numf(*e0, "duration"), 125, 0.001);
        CHECK_NEAR(numf(*e0, "timestamp"), 1767676800, 0.001);
        CHECK_NEAR(numf(*e0, "modified_timestamp"), 1767763200, 0.001);
        CHECK_EQ(strf(*e0, "thumbnail"), "https://cdn.example.com/cnn/poster.jpg?c=original");
        CHECK_EQ(arr_size(*e0, "formats"), 4);
        CHECK_EQ(fmt_id(*e0, 0), "direct");
        CHECK_EQ(fmt_url(*e0, 0), "https://cdn.example.com/cnn/640x360_1000k.mp4");
        CHECK_EQ(fmt_id(*e0, 1), "direct");
        CHECK_EQ(fmt_url(*e0, 1), "https://cdn.example.com/cnn/1280x720_2500k.mp4");
        CHECK_EQ(fmt_id(*e0, 2), "hls-800");
        CHECK_EQ(fmt_url(*e0, 3), "https://cdn.example.com/cnn/high.m3u8");
        CHECK_EQ(subs_url(*e0, "en"), "https://cdn.example.com/cnn/en.vtt");
        CHECK_EQ(subs_str(*e0, "en", 0, "name"), "English");
        const Value* e1 = getf(info, "entries")->as_array().data() + 1;
        CHECK_EQ(strf(*e1, "id"), "me222");
        CHECK_EQ(strf(*e1, "title"), "CNN Headline 2");
        CHECK_NEAR(numf(*e1, "duration"), 45, 0.001);
        CHECK_NEAR(numf(*e1, "timestamp"), 1767690000, 0.001);
        CHECK_EQ(arr_size(*e1, "formats"), 0);
    }
    {
        auto info = extract_url("https://edition.cnn.com/2026/01/06/media/single-video-digvid", ctx);
        CHECK_EQ(strf(info, "id"), "me333");
        CHECK_EQ(strf(info, "display_id"), "2026/01/06/media/single-video-digvid");
        CHECK_EQ(strf(info, "title"), "Single Headline");
        CHECK_EQ(strf(info, "description"), "Single desc");
        CHECK_NEAR(numf(info, "duration"), 60, 0.001);
        CHECK_NEAR(numf(info, "timestamp"), 1767693600, 0.001);
        CHECK_EQ(arr_size(info, "formats"), 0);
    }
    {
        auto info = extract_url("https://www.cnnindonesia.com/ekonomi/20220909212635-89-845885/alasan-harga-bbm", ctx);
        CHECK_EQ(strf(info, "_type"), "url_transparent");
        CHECK_EQ(strf(info, "url"), "https://www.youtube.com/embed/xyz123");
        CHECK_EQ(strf(info, "id"), "845885");
        CHECK_EQ(strf(info, "upload_date"), "20220909");
        CHECK_EQ(strf(info, "title"), "CNN Indonesia Title");
        CHECK_EQ(strf(info, "description"), "CNN ID desc");
        CHECK_EQ(strf(info, "uploader"), "Asfahan Yahsyi");
        CHECK_NEAR(numf(info, "timestamp"), 1662733595, 0.001);
        CHECK_NEAR(numf(info, "duration"), 120, 0.001);
        CHECK_EQ(arr_size(info, "tags"), 3);
        CHECK_EQ(arr_str(info, "tags", 0), "ekopedia");
        CHECK_EQ(arr_str(info, "tags", 2), "subsidi");
        CHECK_EQ(thumb_url(info, 0), "https://cdn.example.com/cnnid/thumb.jpg");
    }

    // ---- europa ----
    {
        auto info = extract_url("http://ec.europa.eu/avservices/video/player.cfm?sitelang=fr&ref=I107758", ctx);
        CHECK_EQ(strf(info, "id"), "I107758");
        CHECK_EQ(strf(info, "title"), "Titre FR");
        CHECK_EQ(strf(info, "description"), "NEW LIVE EC Midday press briefing");
        CHECK_EQ(strf(info, "thumbnail"), "https://cdn.example.com/europa/thumb.jpg");
        CHECK_EQ(strf(info, "upload_date"), "20150811");
        CHECK_NEAR(numf(info, "duration"), 34, 0.001);
        CHECK_NEAR(numf(info, "view_count"), 12345, 0.001);
        CHECK_EQ(arr_size(info, "formats"), 3);
        CHECK_EQ(fmt_id(info, 0), "en");
        CHECK_EQ(fmt_url(info, 0), "https://cdn.example.com/europa/en.mp4");
        CHECK_NEAR(fmt_num(info, 0, "language_preference"), 1, 0.001);
        CHECK_EQ(fmt_id(info, 1), "fr");
        CHECK_NEAR(fmt_num(info, 1, "language_preference"), 2, 0.001);
        CHECK_EQ(fmt_id(info, 2), "int");
        CHECK_NEAR(fmt_num(info, 2, "language_preference"), 0, 0.001);
    }
    {
        auto info = extract_url("https://multimedia.europarl.europa.eu/en/webstreaming/plenary-session_20220914-0900-PLENARY", ctx);
        CHECK_EQ(strf(info, "id"), "62388b15-d85b-4add-99aa-ba12ccf64f0d");
        CHECK_EQ(strf(info, "display_id"), "20220914-0900-PLENARY");
        CHECK_EQ(strf(info, "title"), "Plenary session");
        CHECK_NEAR(numf(info, "release_timestamp"), 1663139069, 0.001);
        CHECK_EQ(boolf(info, "is_live"), 0);
        CHECK_EQ(arr_size(info, "formats"), 2);
        CHECK_EQ(fmt_id(info, 0), "800");
        CHECK_EQ(fmt_url(info, 1), "https://cdn.example.com/europarl/high.m3u8");
    }

    // ---- rumble (Wave 2) ----
    {
        auto info = extract_url("https://rumble.com/embed/v5pv5f", ctx);
        CHECK_EQ(strf(info, "id"), "v5pv5f");
        CHECK_EQ(strf(info, "title"), "Rumble Test Video");
        CHECK_NEAR(numf(info, "timestamp"), 1571594400, 0.001);
        CHECK_NEAR(numf(info, "duration"), 234, 0.001);
        CHECK_EQ(strf(info, "channel"), "WMAR");
        CHECK_EQ(strf(info, "channel_url"), "https://rumble.com/c/WMAR");
        CHECK_EQ(strf(info, "uploader"), "WMAR");
        CHECK_EQ(strf(info, "live_status"), "not_live");
        CHECK_EQ(arr_size(info, "formats"), 5);
        CHECK_EQ(fmt_id(info, 0), "mp4-720p");
        CHECK_EQ(fmt_url(info, 0), "https://cdn.example.com/rumble/720.mp4");
        CHECK_NEAR(fmt_num(info, 0, "tbr"), 2500, 0.001);
        CHECK_NEAR(fmt_num(info, 0, "filesize"), 123456, 0.001);
        CHECK_NEAR(fmt_num(info, 0, "fps"), 30, 0.001);
        CHECK_NEAR(fmt_num(info, 0, "height"), 720, 0.001);
        CHECK_NEAR(fmt_num(info, 0, "width"), 1280, 0.001);
        CHECK_EQ(fmt_id(info, 1), "mp4-360p");
        CHECK_NEAR(fmt_num(info, 1, "height"), 360, 0.001);
        CHECK_NEAR(fmt_num(info, 1, "width"), 640, 0.001);
        CHECK_EQ(fmt_id(info, 2), "hls-800");
        CHECK_EQ(fmt_id(info, 3), "hls-2500");
        CHECK_EQ(fmt_id(info, 4), "timeline-360p");
        const Value* fmts = getf(info, "formats");
        CHECK_EQ(strf(fmts->as_array()[4], "acodec"), "none");
        CHECK_EQ(strf(fmts->as_array()[4], "format_note"), "Timeline");
        CHECK_EQ(thumb_url(info, 0), "https://cdn.example.com/rumble/t1.jpg");
        const Value* thumbs = getf(info, "thumbnails");
        CHECK_NEAR(numf(thumbs->as_array()[0], "width"), 640, 0.001);
        CHECK_NEAR(numf(thumbs->as_array()[0], "height"), 360, 0.001);
        CHECK_EQ(subs_url(info, "en", 0), "https://cdn.example.com/rumble/en.vtt");
        CHECK_EQ(subs_str(info, "en", 0, "name"), "English");
    }
    {
        auto info = extract_url("https://rumble.com/embed/v1essrt", ctx);
        CHECK_EQ(strf(info, "id"), "v1essrt");
        CHECK_EQ(strf(info, "title"), "Rumble Live Video");
        CHECK_EQ(strf(info, "live_status"), "is_live");
        CHECK_EQ(numf(info, "duration"), -1);
        CHECK_NEAR(numf(info, "timestamp"), 1661508000, 0.001);
        CHECK_EQ(arr_size(info, "formats"), 2);
        CHECK_EQ(fmt_id(info, 0), "hls");
        CHECK_EQ(fmt_id(info, 1), "hls");
        CHECK_EQ(fmt_url(info, 0), "https://cdn.example.com/rumble/low.m3u8");
        CHECK_EQ(fmt_url(info, 1), "https://cdn.example.com/rumble/high.m3u8");
        CHECK_EQ(thumb_url(info, 0), "https://cdn.example.com/rumble/live-thumb.jpg");
    }
    {
        auto info = extract_url("https://www.rumble.com/vdmum1-moose-the-dog.html", ctx);
        CHECK_EQ(strf(info, "_type"), "url_transparent");
        CHECK_EQ(strf(info, "ie_key"), "RumbleEmbed");
        CHECK_EQ(strf(info, "url"), "https://rumble.com/embed/vb0ofn");
        CHECK_EQ(strf(info, "id"), "");
        CHECK_NEAR(numf(info, "release_timestamp"), 1612692000, 0.001);
        CHECK_NEAR(numf(info, "view_count"), 98765, 0.001);
        CHECK_NEAR(numf(info, "like_count"), 1234, 0.001);
        CHECK_NEAR(numf(info, "dislike_count"), 56, 0.001);
        CHECK_EQ(strf(info, "description"), "Moose description here");
    }
    {
        auto info = extract_url("https://rumble.com/c/Styxhexenhammer666", ctx);
        CHECK_EQ(strf(info, "_type"), "playlist");
        CHECK_EQ(strf(info, "id"), "Styxhexenhammer666");
        CHECK_EQ(arr_size(info, "entries"), 3);
        CHECK_EQ(entry_str(info, 0, "ie_key"), "Rumble");
        CHECK_EQ(entry_str(info, 0, "url"), "https://rumble.com/vabc123-test-video.html");
        CHECK_EQ(entry_str(info, 1, "url"), "https://rumble.com/vdef456-other.html");
        CHECK_EQ(entry_str(info, 2, "url"), "https://rumble.com/vghi789-third.html");
    }
    // ---- twitcasting (Wave 2) ----
    {
        auto info = extract_url("https://twitcasting.tv/ivetesangalo/movie/2357609", ctx);
        CHECK_EQ(strf(info, "id"), "2357609");
        CHECK_EQ(strf(info, "title"), "Live #2357609");
        CHECK_EQ(strf(info, "uploader_id"), "ivetesangalo");
        CHECK_EQ(strf(info, "description"), "Singer description.");
        CHECK_EQ(strf(info, "thumbnail"), "https://cdn.example.com/twitcasting/thumb.jpg");
        CHECK_NEAR(numf(info, "timestamp"), 1314007224, 0.001);
        CHECK_NEAR(numf(info, "duration"), 32.0, 0.001);
        CHECK_NEAR(numf(info, "view_count"), 1234, 0.001);
        CHECK_EQ(boolf(info, "is_live"), 0);
        CHECK_EQ(arr_size(info, "formats"), 2);
        CHECK_EQ(fmt_id(info, 0), "hls-800");
        CHECK_EQ(fmt_id(info, 1), "hls-2500");
    }
    {
        auto info = extract_url("https://twitcasting.tv/mttbernardini/movie/3689740", ctx);
        CHECK_EQ(strf(info, "id"), "3689740");
        CHECK_EQ(strf(info, "title"), "Live #3689740");
        CHECK_EQ(strf(info, "description"), "B64 description.");
        CHECK_EQ(strf(info, "thumbnail"), "https://cdn.example.com/twitcasting/thumb2.jpg");
        CHECK_NEAR(numf(info, "timestamp"), 1328954424, 0.001);
        CHECK_NEAR(numf(info, "duration"), 60.0, 0.001);
        CHECK_NEAR(numf(info, "view_count"), 5678, 0.001);
        CHECK_EQ(arr_size(info, "formats"), 2);
    }
    {
        CHECK_THROWS(extract_url("https://twitcasting.tv/someone/movie/1", ctx));
    }
    {
        auto info = extract_url("https://twitcasting.tv/ivetesangalo/movie/2357610", ctx);
        CHECK_EQ(strf(info, "_type"), "multi_video");
        CHECK_EQ(strf(info, "id"), "2357610");
        CHECK_NEAR(numf(info, "duration"), 50.0, 0.001);
        CHECK_EQ(arr_size(info, "entries"), 2);
        CHECK_EQ(entry_str(info, 0, "id"), "2357610-0");
        CHECK_EQ(entry_str(info, 0, "url"), "https://cdn.example.com/twitcasting/m1.m3u8");
        CHECK_EQ(entry_str(info, 0, "ext"), "mp4");
        CHECK_EQ(entry_str(info, 0, "protocol"), "m3u8");
        CHECK_EQ(entry_str(info, 1, "id"), "2357610-1");
        CHECK_EQ(entry_str(info, 1, "url"), "https://cdn.example.com/twitcasting/m2.m3u8");
        CHECK_NEAR(entry_num(info, 0, "duration"), 50.0, 0.001);
        CHECK_EQ(entry_str(info, 0, "thumbnail"), "https://cdn.example.com/twitcasting/t1.jpg");
    }
    {
        auto info = extract_url("https://twitcasting.tv/ivetesangalo", ctx);
        CHECK_EQ(strf(info, "_type"), "url");
        CHECK_EQ(strf(info, "ie_key"), "TwitCasting");
        CHECK_EQ(strf(info, "url"), "https://twitcasting.tv/ivetesangalo/movie/9999999");
        CHECK_EQ(strf(info, "id"), "");
    }
    {
        CHECK_THROWS(extract_url("https://twitcasting.tv/c:unusedlive", ctx));
    }
    {
        auto info = extract_url("https://twitcasting.tv/natsuiromatsuri/show", ctx);
        CHECK_EQ(strf(info, "_type"), "playlist");
        CHECK_EQ(strf(info, "id"), "natsuiromatsuri");
        CHECK_EQ(strf(info, "title"), "natsuiromatsuri - Live History");
        CHECK_EQ(arr_size(info, "entries"), 3);
        CHECK_EQ(entry_str(info, 0, "url"), "https://twitcasting.tv/natsuiromatsuri/movie/1111111");
        CHECK_EQ(entry_str(info, 0, "ie_key"), "");
        CHECK_EQ(entry_str(info, 2, "url"), "https://twitcasting.tv/natsuiromatsuri/movie/3333333");
    }
    // ---- mixlr (Wave 2) ----
    {
        auto info = extract_url("https://suncity-104-9fm.mixlr.com/events/4387115", ctx);
        CHECK_EQ(strf(info, "id"), "4387115");
        CHECK_EQ(strf(info, "uploader"), "suncity-104-9fm");
        CHECK_EQ(strf(info, "title"), "SUNCITY Live");
        CHECK_EQ(strf(info, "description"), "Live desc");
        CHECK_NEAR(numf(info, "release_timestamp"), 1751968800, 0.001);
        CHECK_NEAR(numf(info, "timestamp"), 1751968809, 0.001);
        CHECK_NEAR(numf(info, "concurrent_view_count"), 42, 0.001);
        CHECK_NEAR(numf(info, "like_count"), 100, 0.001);
        CHECK_EQ(boolf(info, "is_live"), 1);
        CHECK_EQ(strf(info, "thumbnail"), "https://cdn.example.com/mixlr/thumb.png");
        CHECK_EQ(strf(info, "uploader_id"), "12345");
        CHECK_EQ(arr_size(info, "formats"), 1);
        CHECK_EQ(fmt_url(info, 0), "https://cdn.example.com/mixlr/stream.mp3");
        // Deviation: Python's ext is null here (fake HEAD response has no
        // Content-Type); C++ derives ext from the URL instead.
        const Value* fmts = getf(info, "formats");
        CHECK_EQ(strf(fmts->as_array()[0], "ext"), "mp3");
        CHECK_EQ(strf(fmts->as_array()[0], "vcodec"), "none");
    }
    {
        CHECK_THROWS(extract_url("https://brcountdown.mixlr.com/events/4395480", ctx));
    }
    {
        auto info = extract_url("https://biblewayng.mixlr.com/recordings/2375193", ctx);
        CHECK_EQ(strf(info, "id"), "2375193");
        CHECK_EQ(strf(info, "ext"), "mp3");
        CHECK_EQ(strf(info, "url"), "https://cdn.example.com/mixlr/rec.mp3");
        CHECK_EQ(strf(info, "title"), "Recording Title");
        CHECK_EQ(strf(info, "description"), "Rec desc");
        CHECK_NEAR(numf(info, "timestamp"), 1708538400, 0.001);
        CHECK_NEAR(numf(info, "duration"), 10968, 0.001);
        CHECK_EQ(strf(info, "thumbnail"), "https://cdn.example.com/mixlr/rec.jpg");
        CHECK_EQ(strf(info, "uploader_id"), "8659190");
    }
    // ---- ninecninemedia (Wave 2) ----
    {
        auto info = extract_url("9c9media:ctv:2328005", ctx);
        CHECK_EQ(strf(info, "id"), "2328005");
        CHECK_EQ(strf(info, "title"), "WATCH: Truck rips ATM");
        CHECK_EQ(strf(info, "description"), "Desc here");
        CHECK_NEAR(numf(info, "timestamp"), 1637575200, 0.001);
        CHECK_NEAR(numf(info, "duration"), 26.86, 0.001);
        CHECK_NEAR(numf(info, "episode_number"), 5, 0.001);
        CHECK_EQ(strf(info, "season"), "Season 0");
        CHECK_NEAR(numf(info, "season_number"), 0, 0.001);
        CHECK_EQ(strf(info, "season_id"), "57974");
        CHECK_EQ(strf(info, "series"), "CTV News Toronto");
        CHECK_EQ(arr_str(info, "tags", 0), "tag1");
        CHECK_EQ(arr_str(info, "tags", 1), "tag2");
        CHECK_EQ(arr_str(info, "categories", 0), "News");
        CHECK_EQ(thumb_url(info, 0), "https://cdn.example.com/9c9/thumb.jpg");
        const Value* thumbs = getf(info, "thumbnails");
        CHECK_NEAR(numf(thumbs->as_array()[0], "width"), 2000, 0.001);
        CHECK_NEAR(numf(thumbs->as_array()[0], "height"), 1125, 0.001);
        CHECK_EQ(arr_size(info, "formats"), 6);
        CHECK_EQ(fmt_id(info, 0), "hls-800");
        CHECK_EQ(fmt_id(info, 1), "hls-2500");
        CHECK_EQ(fmt_id(info, 2), "hds-800");
        CHECK_EQ(fmt_id(info, 3), "hds-2500");
        CHECK_EQ(fmt_id(info, 4), "dash-v720");
        CHECK_EQ(fmt_id(info, 5), "dash-v360");
        CHECK_EQ(subs_url(info, "en", 0), "http://capi.9c9media.com/destinations/ctv/platforms/desktop/contents/2328005/contentpackages/999/manifest.vtt");
        CHECK_EQ(subs_str(info, "en", 0, "ext"), "vtt");
        CHECK_EQ(subs_url(info, "en", 1), "http://capi.9c9media.com/destinations/ctv/platforms/desktop/contents/2328005/contentpackages/999/manifest.srt");
        CHECK_EQ(subs_str(info, "en", 1, "ext"), "srt");
    }
    {
        auto info = extract_url("https://www.cp24.com/news/video-shows-atm-being-ripped-out-of-business-by-pickup-truck-driver-in-mississauga-1.5676877", ctx);
        CHECK_EQ(strf(info, "_type"), "url");
        CHECK_EQ(strf(info, "ie_key"), "NineCNineMedia");
        CHECK_EQ(strf(info, "url"), "9c9media:ctv:2328005");
        CHECK_EQ(strf(info, "id"), "2328005");
    }
    // ---- mit (Wave 2) ----
    {
        auto info = extract_url("http://techtv.mit.edu/videos/25418-mit-dna-learning-center-set", ctx);
        CHECK_EQ(strf(info, "id"), "25418");
        CHECK_EQ(strf(info, "title"), "MIT DNA and Protein Sets");
        CHECK_EQ(strf(info, "description"), "MIT DNA description.");
        CHECK_EQ(strf(info, "thumbnail"), "https://cdn.example.com/mit/thumb.jpg");
        CHECK_EQ(arr_size(info, "formats"), 2);
        CHECK_EQ(fmt_id(info, 0), "720p");
        CHECK_EQ(fmt_url(info, 0), "https://d123.cloudfront.net/video/720.mp4");
        CHECK_NEAR(fmt_num(info, 0, "width"), 1280, 0.001);
        CHECK_NEAR(fmt_num(info, 0, "vbr"), 2500, 0.001);
        CHECK_EQ(fmt_id(info, 1), "360p");
    }
    {
        auto info = extract_url("http://ocw.mit.edu/courses/electrical-engineering-and-computer-science/6-041-probabilistic-systems-analysis-and-applied-probability-fall-2010/video-lectures/lecture-7-multiple-variables-expectations-independence/", ctx);
        CHECK_EQ(strf(info, "_type"), "url_transparent");
        CHECK_EQ(strf(info, "id"), "EObHWIEKGjA");
        CHECK_EQ(strf(info, "ie_key"), "Youtube");
        CHECK_EQ(strf(info, "title"), "Lecture 7: Multiple Variables");
        CHECK_EQ(strf(info, "description"), "In this lecture, the professor discussed multiple random variables.");
        CHECK_EQ(strf(info, "url"), "https://www.youtube.com/watch?v=EObHWIEKGjA");
    }
    // ---- raywenderlich (Wave 2) ----
    {
        auto info = extract_url("https://www.raywenderlich.com/3530-testing-in-ios/lessons/1", ctx);
        CHECK_EQ(strf(info, "_type"), "url");
        CHECK_EQ(strf(info, "id"), "248377018");
        CHECK_EQ(strf(info, "ie_key"), "Vimeo");
        CHECK_EQ(strf(info, "url"), "https://player.vimeo.com/video/248377018");
        CHECK_EQ(strf(info, "thumbnail"), "https://cdn.example.com/rw/thumb.jpg");
    }
    {
        auto info = extract_url("https://www.raywenderlich.com/3530-testing-in-ios/lessons/2", ctx);
        CHECK_EQ(strf(info, "_type"), "url_transparent");
        CHECK_EQ(strf(info, "id"), "248377019");
        CHECK_EQ(strf(info, "ie_key"), "Vimeo");
        CHECK_EQ(strf(info, "title"), "API Lesson Title");
        CHECK_EQ(strf(info, "description"), "API lesson description");
        CHECK_NEAR(numf(info, "duration"), 133, 0.001);
        CHECK_NEAR(numf(info, "timestamp"), 1513936800, 0.001);
        CHECK_EQ(strf(info, "thumbnail"), "https://cdn.example.com/rw/videos/777/thumb.jpg");
        CHECK_EQ(strf(info, "url"), "https://player.vimeo.com/video/248377019");
    }
    {
        auto info = extract_url("https://www.raywenderlich.com/3530-testing-in-ios", ctx);
        CHECK_EQ(strf(info, "_type"), "playlist");
        CHECK_EQ(strf(info, "id"), "3530-testing-in-ios");
        CHECK_EQ(strf(info, "title"), "Testing in iOS");
        CHECK_EQ(arr_size(info, "entries"), 2);
        CHECK_EQ(entry_str(info, 0, "ie_key"), "RayWenderlich");
        CHECK_EQ(entry_str(info, 0, "url"), "https://www.raywenderlich.com/3530-testing-in-ios/lessons/1");
        CHECK_EQ(entry_str(info, 1, "url"), "https://www.raywenderlich.com/3530-testing-in-ios/lessons/2");
    }
    // ---- rbgtum (Wave 2) ----
    {
        auto info = extract_url("https://live.rbg.tum.de/w/cpp/22128", ctx);
        CHECK_EQ(strf(info, "id"), "cpp/22128");
        CHECK_EQ(strf(info, "title"), "Lecture: October 18. 2022");
        CHECK_EQ(strf(info, "series"), "Concepts of C++ programming (IN2377)");
        CHECK_EQ(arr_size(info, "formats"), 2);
        CHECK_EQ(fmt_id(info, 0), "hls-800");
        CHECK_EQ(fmt_url(info, 0), "https://cdn.example.com/rbg/low.m3u8");
        CHECK_EQ(fmt_id(info, 1), "hls-2500");
        CHECK_EQ(fmt_url(info, 1), "https://cdn.example.com/rbg/high.m3u8");
    }
    {
        auto info = extract_url("https://live.rbg.tum.de/old/course/2022/S/fpv", ctx);
        CHECK_EQ(strf(info, "_type"), "playlist");
        CHECK_EQ(strf(info, "id"), "2022/S/fpv");
        CHECK_EQ(strf(info, "title"), "Funktionale Programmierung und Verifikation (IN0003)");
        CHECK_EQ(arr_size(info, "entries"), 2);
        CHECK_EQ(entry_str(info, 0, "ie_key"), "RbgTum");
        CHECK_EQ(entry_str(info, 0, "url"), "https://live.rbg.tum.de/w/fpv/111");
        CHECK_EQ(entry_str(info, 1, "url"), "https://live.rbg.tum.de/w/fpv/222");
    }
    {
        // API returns no streams: webpage fallback (C++-only case).
        auto info = extract_url("https://live.rbg.tum.de/old/course/2023/W/webtest", ctx);
        CHECK_EQ(strf(info, "_type"), "playlist");
        CHECK_EQ(strf(info, "id"), "2023/W/webtest");
        CHECK_EQ(strf(info, "title"), "Web Course Title");
        CHECK_EQ(arr_size(info, "entries"), 2);
        CHECK_EQ(entry_str(info, 0, "ie_key"), "RbgTum");
        CHECK_EQ(entry_str(info, 0, "url"), "https://live.rbg.tum.de/w/fpv/111");
    }
    {
        auto info = extract_url("https://live.rbg.tum.de/?year=2022&term=S&slug=fpv&view=3", ctx);
        CHECK_EQ(strf(info, "_type"), "url");
        CHECK_EQ(strf(info, "ie_key"), "RbgTumCourse");
        CHECK_EQ(strf(info, "url"), "https://live.rbg.tum.de/old/course/2022/S/fpv");
        CHECK_EQ(strf(info, "id"), "");
    }
    // ---- foxnews (Wave 3) ----
    {
        auto info = extract_url("https://video.foxnews.com/v/6320653836112", ctx);
        CHECK_EQ(strf(info, "id"), "6320653836112");
        CHECK_EQ(strf(info, "title"), "Tucker Carlson joins Gutfeld!");
        CHECK_EQ(strf(info, "description"), "Fox desc here.");
        CHECK_NEAR(numf(info, "duration"), 404, 0.001);
        CHECK_NEAR(numf(info, "timestamp"), 1676628000, 0.001);
        CHECK_EQ(arr_size(info, "formats"), 3);
        CHECK_EQ(fmt_id(info, 0), "hls-800");
        CHECK_EQ(fmt_url(info, 0), "https://cdn.example.com/fox/low.m3u8");
        CHECK_EQ(fmt_id(info, 1), "hls-2500");
        CHECK_EQ(fmt_url(info, 1), "https://cdn.example.com/fox/high.m3u8");
        CHECK_EQ(fmt_id(info, 2), "");
        CHECK_EQ(fmt_url(info, 2), "https://cdn.example.com/fox/720.mp4");
        CHECK_NEAR(fmt_num(info, 2, "tbr"), 2500, 0.001);
        CHECK_NEAR(fmt_num(info, 2, "filesize"), 123456, 0.001);
        CHECK_EQ(subs_url(info, "en"), "https://cdn.example.com/fox/en.vtt");
        CHECK_EQ(subs_str(info, "en", 0, "ext"), "vtt");
        CHECK_EQ(arr_size(info, "thumbnails"), 1);
        CHECK_EQ(thumb_url(info, 0), "https://cdn.example.com/fox/thumb.jpg");
        CHECK_NEAR(thumb_num(info, 0, "width"), 1280, 0.001);
        CHECK_NEAR(thumb_num(info, 0, "height"), 720, 0.001);
    }
    {
        auto info = extract_url("https://www.foxnews.com/video/6328632286112", ctx);
        CHECK_EQ(strf(info, "_type"), "url");
        CHECK_EQ(strf(info, "ie_key"), "FoxNews");
        CHECK_EQ(strf(info, "id"), "6328632286112");
        CHECK_EQ(strf(info, "url"), "https://video.foxnews.com/v/6328632286112");
    }
    {
        auto info = extract_url("https://www.foxnews.com/politics/2016/09/08/buzz-about-bud", ctx);
        CHECK_EQ(strf(info, "_type"), "url");
        CHECK_EQ(strf(info, "ie_key"), "FoxNews");
        CHECK_EQ(strf(info, "url"), "http://video.foxnews.com/v/5116295019001");
    }
    {
        auto info = extract_url("https://www.foxnews.com/us/2018/03/09/parkland-survivor", ctx);
        CHECK_EQ(strf(info, "_type"), "url");
        CHECK_EQ(strf(info, "ie_key"), "FoxNews");
        CHECK_EQ(strf(info, "url"), "https://video.foxnews.com/v/video-embed.html?video_id=5748266721001");
    }
    // ---- prankcast (Wave 3) ----
    {
        auto info = extract_url("https://prankcast.com/Devonanustart/showreel/1561-beverly-is-back-like-a-heart-attack", ctx);
        CHECK_EQ(strf(info, "id"), "1561");
        CHECK_EQ(strf(info, "display_id"), "beverly-is-back-like-a-heart-attack");
        CHECK_EQ(strf(info, "title"), "Beverly is back like a heart attack!");
        CHECK_EQ(strf(info, "uploader"), "Devonanustart");
        CHECK_NEAR(numf(info, "timestamp"), 1661421600, 0.001);
        CHECK_NEAR(numf(info, "duration"), 7918, 0.001);
        CHECK_EQ(strf(info, "channel_id"), "4");
        CHECK_EQ(strf(info, "url"), "https://cdn.example.com/prankcast/audio/abc123.mp3");
        CHECK_EQ(arr_size(info, "cast"), 2);
        CHECK_EQ(arr_str(info, "cast", 0), "Devonanustart");
        CHECK_EQ(arr_str(info, "cast", 1), "Phonelosers");
        CHECK_EQ(arr_size(info, "tags"), 3);
        CHECK_EQ(arr_str(info, "tags", 0), "prank call");
        CHECK_EQ(arr_size(info, "categories"), 1);
        CHECK_EQ(arr_str(info, "categories", 0), "prank");
    }
    {
        auto info = extract_url("https://prankcast.com/devonanustart/posts/6214-happy-national-rachel-day", ctx);
        CHECK_EQ(strf(info, "id"), "6214");
        CHECK_EQ(strf(info, "display_id"), "happy-national-rachel-day");
        CHECK_EQ(strf(info, "title"), "Happy National Rachel Day!");
        CHECK_EQ(strf(info, "uploader"), "Devonanustart");
        CHECK_NEAR(numf(info, "timestamp"), 1704362400, 0.001);
        CHECK_NEAR(numf(info, "duration"), 13175, 0.001);
        CHECK_EQ(strf(info, "channel_id"), "4");
        CHECK_EQ(strf(info, "url"), "https://cdn.example.com/prankcast/post.mp3");
        CHECK_EQ(arr_size(info, "cast"), 1);
        CHECK_EQ(arr_str(info, "cast", 0), "Devonanustart");
        CHECK_EQ(arr_size(info, "tags"), 2);
        CHECK_EQ(arr_str(info, "tags", 0), "prank");
        CHECK_EQ(arr_str(info, "tags", 1), "fun");
        CHECK_EQ(arr_size(info, "categories"), 1);
        CHECK_EQ(arr_str(info, "categories", 0), "prank call");
    }
    // ---- seznamzpravy (Wave 3) ----
    {
        auto info = extract_url(kSznUrl1, ctx);
        CHECK_EQ(strf(info, "id"), "170889");
        CHECK_EQ(strf(info, "title"), "Svět bez obalu: Čeští vojáci na misích (krátká verze)");
        CHECK_EQ(strf(info, "series"), "Svět bez obalu");
        CHECK_NEAR(numf(info, "duration"), 241, 0.001);
        CHECK_EQ(strf(info, "thumbnail"), "//d39-a.sdn.szn.cz/d_39/c_img_F_I/R5puJ.jpeg?fl=cro,0,0,1920,1080%7Cres,1200,,1%7Cjpg,80,,1");
        CHECK_EQ(arr_size(info, "formats"), 6);
        CHECK_EQ(fmt_id(info, 0), "http-720p");
        CHECK_EQ(fmt_url(info, 0), "https://v39-a.sdn.szn.cz/v_39/vmd/video/720.mp4");
        CHECK_NEAR(fmt_num(info, 0, "tbr"), 2500, 0.001);
        CHECK_EQ(fmt_id(info, 1), "http-360p");
        CHECK_NEAR(fmt_num(info, 1, "tbr"), 800, 0.001);
        CHECK_EQ(fmt_id(info, 2), "dash-v720");
        CHECK_EQ(fmt_id(info, 3), "dash-v360");
        CHECK_EQ(fmt_id(info, 4), "hls-800");
        CHECK_EQ(fmt_url(info, 4), "https://v39-a.sdn.szn.cz/v_39/vmd/low.m3u8");
        CHECK_EQ(fmt_id(info, 5), "hls-2500");
        CHECK_EQ(fmt_url(info, 5), "https://v39-a.sdn.szn.cz/v_39/vmd/high.m3u8");
    }
    {
        // Location redirect: the Location URL becomes the urljoin base.
        auto info = extract_url(kSznUrl2, ctx);
        CHECK_EQ(strf(info, "id"), "185688");
        CHECK_EQ(strf(info, "title"), "Live Title");
        CHECK_EQ(strf(info, "series"), "Live Series");
        CHECK_EQ(numf(info, "duration"), -1);
        CHECK_EQ(arr_size(info, "formats"), 6);
        CHECK_EQ(fmt_url(info, 0), "https://live-a.sdn.szn.cz/v_39/video/720.mp4");
        CHECK_EQ(fmt_id(info, 2), "dash-v720");
        CHECK_EQ(fmt_url(info, 4), "https://live-a.sdn.szn.cz/v_39/low.m3u8");
    }
    {
        auto info = extract_url("https://www.seznamzpravy.cz/clanek/jejich-svet-na-nas-utoci-je-lepsi-branit-se-na-jejich-pisecku-rika-reziser-a-major-v-zaloze-marhoul-35990", ctx);
        CHECK_EQ(strf(info, "_type"), "playlist");
        CHECK_EQ(strf(info, "id"), "35990");
        CHECK_EQ(strf(info, "title"), "Article Title");
        CHECK_EQ(strf(info, "description"), "Article description.");
        CHECK_EQ(arr_size(info, "entries"), 2);
        CHECK_EQ(entry_str(info, 0, "ie_key"), "SeznamZpravy");
        CHECK_EQ(entry_str(info, 0, "url"), "https://www.seznamzpravy.cz/iframe/player?duration=241&src=https%3A%2F%2Fexample.com%2Fx");
        CHECK_EQ(entry_str(info, 1, "url"), "https://www.seznamzpravy.cz/iframe/player?duration=100&src=https%3A%2F%2Fexample.com%2Fy");
    }
    // ---- senategov (Wave 3) ----
    {
        auto info = extract_url("http://www.senate.gov/isvp/?comm=judiciary&type=live&stt=&filename=judiciary031715&auto_play=false&wmode=transparent&poster=http%3A%2F%2Fwww.judiciary.senate.gov%2Fthemes%2Fjudiciary%2Fimages%2Fvideo-poster-flash-fit.png", ctx);
        CHECK_EQ(strf(info, "id"), "judiciary031715");
        CHECK_EQ(strf(info, "title"), "ISVP");
        CHECK_EQ(strf(info, "thumbnail"), "http://www.judiciary.senate.gov/themes/judiciary/images/video-poster-flash-fit.png");
        CHECK_EQ(arr_size(info, "formats"), 2);
        CHECK_EQ(fmt_id(info, 0), "800");
        CHECK_EQ(fmt_url(info, 0), "https://www-senate-gov-msl3archive.akamaized.net/judiciary/judiciary031715_1/low.m3u8");
        CHECK_EQ(fmt_id(info, 1), "2500");
        CHECK_EQ(fmt_url(info, 1), "https://www-senate-gov-msl3archive.akamaized.net/judiciary/judiciary031715_1/high.m3u8");
        CHECK_EQ(arr_size(info, "_old_archive_ids"), 1);
        CHECK_EQ(arr_str(info, "_old_archive_ids", 0), "senategov judiciary031715");
    }
    {
        auto info = extract_url("https://www.help.senate.gov/hearings/vaccines-saving-lives-ensuring-confidence-and-protecting-public-health", ctx);
        CHECK_EQ(strf(info, "_type"), "url_transparent");
        CHECK_EQ(strf(info, "ie_key"), "SenateISVP");
        CHECK_EQ(strf(info, "id"), "help090920");
        CHECK_EQ(strf(info, "display_id"), "vaccines-saving-lives-ensuring-confidence-and-protecting-public-health");
        CHECK_EQ(strf(info, "title"), "Vaccines: Saving Lives, Ensuring Confidence, and Protecting Public Health");
        CHECK_EQ(strf(info, "description"), "Full Committee Hearing on September 9, 2020 at 6:00 AM");
        CHECK_EQ(strf(info, "thumbnail"), "https://www.help.senate.gov/assets/images/video-poster.png");
        CHECK_EQ(arr_size(info, "formats"), 2);
        CHECK_EQ(fmt_id(info, 0), "800");
        CHECK_EQ(arr_size(info, "_old_archive_ids"), 1);
        CHECK_EQ(arr_str(info, "_old_archive_ids", 0), "senategov help090920");
    }
    // ---- nfb (Wave 3) ----
    {
        auto info = extract_url("https://www.nfb.ca/film/trafficopter/", ctx);
        CHECK_EQ(strf(info, "id"), "trafficopter");
        CHECK_EQ(strf(info, "title"), "Trafficopter");
        CHECK_EQ(strf(info, "description"), "Film description.");
        CHECK_NEAR(numf(info, "duration"), 600, 0.001);
        CHECK_NEAR(numf(info, "timestamp"), 63072000, 0.001);
        CHECK_NEAR(numf(info, "release_year"), 1972, 0.001);
        CHECK_EQ(strf(info, "uploader"), "Barrie Howells");
        CHECK_EQ(strf(info, "thumbnail"), "https://cdn.example.com/nfb/thumb.jpg");
        CHECK_EQ(arr_size(info, "formats"), 4);
        CHECK_EQ(fmt_id(info, 0), "hls-800");
        CHECK_EQ(fmt_url(info, 0), "https://cdn.example.com/nfb/low.m3u8");
        CHECK_EQ(fmt_id(info, 1), "hls-2500");
        CHECK_EQ(fmt_id(info, 2), "dv-800");
        CHECK_EQ(fmt_url(info, 2), "https://cdn.example.com/nfb/low.m3u8");
        CHECK_EQ(fmt_id(info, 3), "dv-2500");
    }
    {
        auto info = extract_url("https://www.nfb.ca/series/true-north-inside-the-rise-of-toronto-basketball/season1/episode9/", ctx);
        CHECK_EQ(strf(info, "id"), "true-north-episode9-true-north-finale-making-it");
        CHECK_EQ(strf(info, "title"), "True North: Inside the Rise of Toronto Basketball - Finale: Making It");
        CHECK_EQ(strf(info, "description"), "We catch up with each player in the midst of their journey.");
        CHECK_EQ(strf(info, "series"), "True North: Inside the Rise of Toronto Basketball");
        CHECK_EQ(strf(info, "season"), "Season 1");
        CHECK_NEAR(numf(info, "season_number"), 1, 0.001);
        CHECK_EQ(strf(info, "episode"), "Finale: Making It");
        CHECK_NEAR(numf(info, "episode_number"), 9, 0.001);
        CHECK_NEAR(numf(info, "release_year"), 2018, 0.001);
        CHECK_EQ(strf(info, "uploader"), "Ryan Sidhoo");
        CHECK_EQ(strf(info, "thumbnail"), "https://cdn.example.com/nfb/ep9.jpg");
        CHECK_EQ(arr_size(info, "formats"), 2);
        CHECK_EQ(fmt_id(info, 0), "hls-800");
    }
    {
        // Film URL redirects to a series episode URL (final_url re-match).
        auto info = extract_url("https://www.nfb.ca/film/north-star-episode-1-observation/", ctx);
        CHECK_EQ(strf(info, "id"), "north-star-episode-1-observation");
        CHECK_EQ(strf(info, "title"), "North Star - Observation");
        CHECK_EQ(strf(info, "series"), "North Star");
        CHECK_EQ(strf(info, "season"), "Season 1");
        CHECK_NEAR(numf(info, "season_number"), 1, 0.001);
        CHECK_EQ(strf(info, "episode"), "Observation");
        CHECK_NEAR(numf(info, "episode_number"), 1, 0.001);
        CHECK_NEAR(numf(info, "release_year"), 2023, 0.001);
        CHECK_EQ(strf(info, "uploader"), "Patrick Bossé");
    }
    {
        auto info = extract_url("https://www.nfb.ca/series/true-north-inside-the-rise-of-toronto-basketball/", ctx);
        CHECK_EQ(strf(info, "_type"), "playlist");
        CHECK_EQ(strf(info, "id"), "true-north-inside-the-rise-of-toronto-basketball");
        CHECK_EQ(arr_size(info, "entries"), 2);
        CHECK_EQ(entry_str(info, 0, "ie_key"), "NFB");
        CHECK_EQ(entry_str(info, 0, "id"), "true-north-episode9-true-north-finale-making-it");
        CHECK_EQ(entry_str(info, 0, "title"), "True North: Inside the Rise of Toronto Basketball - Finale: Making It");
        CHECK_NEAR(entry_num(info, 0, "episode_number"), 9, 0.001);
        CHECK_EQ(entry_str(info, 1, "id"), "true-north-episode1-true-north-beginnings");
        CHECK_EQ(entry_str(info, 1, "title"), "True North: Inside the Rise of Toronto Basketball - Beginnings");
        CHECK_NEAR(entry_num(info, 1, "episode_number"), 1, 0.001);
    }

    return test_finish("test_extractors_group27");
}
