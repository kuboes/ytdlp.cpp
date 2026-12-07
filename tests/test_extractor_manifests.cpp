// Tests for src/xml_mini.{hpp,cpp} and src/extractor_manifests.{hpp,cpp}.
// Fixtures are the same strings scripts/oracle_manifests.py runs the
// real Python parsers on; expected values below are the oracle's output.
// The fetcher serves canned pages, so no real site is contacted.
#include "extractor_manifests.hpp"

#include <stdexcept>

#include "test_common.hpp"

using namespace ytdlp;

static const char* kF4mV1 = R"XML(<?xml version="1.0" encoding="UTF-8"?>
<manifest xmlns="http://ns.adobe.com/f4m/1.0">
  <baseURL>https://cdn.example.com/vod/</baseURL>
  <mimeType>video/mp4</mimeType>
  <media bitrate="800" width="640" height="360" url="low.mp4"/>
  <media bitrate="2500" width="1280" height="720" url="https://other.example.com/high.mp4"/>
</manifest>)XML";

static const char* kF4mV2 = R"XML(<?xml version="1.0" encoding="UTF-8"?>
<manifest xmlns="http://ns.adobe.com/f4m/2.0">
  <bootstrapInfo id="b1">AAAA</bootstrapInfo>
  <media bitrate="1200" width="854" height="480" href="mid.f4m"/>
</manifest>)XML";

static const char* kF4mPv = R"XML(<?xml version="1.0" encoding="UTF-8"?>
<manifest xmlns="http://ns.adobe.com/f4m/1.0">
  <pv-2.0>challenge123;extra</pv-2.0>
  <media bitrate="800" url="low.mp4"/>
</manifest>)XML";

static const char* kF4mDrm = R"XML(<?xml version="1.0" encoding="UTF-8"?>
<manifest xmlns="http://ns.adobe.com/f4m/1.0">
  <media bitrate="800" url="low.mp4" drmAdditionalHeaderId="x"/>
  <media bitrate="1500" url="mid.mp4"/>
</manifest>)XML";

static const char* kMpdTemplate = R"XML(<?xml version="1.0" encoding="UTF-8"?>
<MPD xmlns="urn:mpeg:dash:schema:mpd:2011" mediaPresentationDuration="PT60S" type="static">
  <Period id="p0" duration="PT60S">
    <AdaptationSet mimeType="video/mp4" contentType="video">
      <SegmentTemplate timescale="1" duration="6" media="seg-$Number$.m4s" initialization="init-$Bandwidth$.m4s"/>
      <Representation id="v720" bandwidth="2500000" width="1280" height="720" codecs="avc1.64001f" frameRate="30"/>
      <Representation id="v360" bandwidth="800000" width="640" height="360" codecs="avc1.4d401e"/>
    </AdaptationSet>
    <AdaptationSet mimeType="audio/mp4" contentType="audio" lang="en">
      <SegmentTemplate timescale="1" duration="6" media="a-seg-$Number$.m4s" initialization="a-init-$Bandwidth$.m4s"/>
      <Representation id="a128" bandwidth="128000" codecs="mp4a.40.2" audioSamplingRate="48000"/>
    </AdaptationSet>
    <AdaptationSet mimeType="text/vtt" contentType="text" lang="en">
      <Representation id="sub-en" bandwidth="1000">
        <BaseURL>https://cdn.example.com/subs/en.vtt</BaseURL>
      </Representation>
    </AdaptationSet>
  </Period>
</MPD>)XML";

static const char* kMpdTimeline = R"XML(<?xml version="1.0" encoding="UTF-8"?>
<MPD xmlns="urn:mpeg:dash:schema:mpd:2011" mediaPresentationDuration="PT30S" type="static">
  <Period>
    <AdaptationSet mimeType="video/mp4">
      <SegmentTemplate timescale="1000" media="v-$Time$.m4s" initialization="v-init.m4s">
        <SegmentTimeline>
          <S t="0" d="10000" r="1"/>
          <S d="5000"/>
        </SegmentTimeline>
      </SegmentTemplate>
      <Representation id="v1" bandwidth="1000000" width="640" height="360" codecs="avc1.4d401e"/>
    </AdaptationSet>
  </Period>
</MPD>)XML";

static const char* kMpdSingle = R"XML(<?xml version="1.0" encoding="UTF-8"?>
<MPD xmlns="urn:mpeg:dash:schema:mpd:2011" mediaPresentationDuration="PT100S" type="static">
  <Period>
    <AdaptationSet mimeType="video/mp4">
      <Representation id="v1" bandwidth="2000000" width="1920" height="1080" codecs="avc1.640028">
        <BaseURL>https://cdn.example.com/full.mp4</BaseURL>
      </Representation>
    </AdaptationSet>
  </Period>
</MPD>)XML";

static const char* kMpdList = R"XML(<?xml version="1.0" encoding="UTF-8"?>
<MPD xmlns="urn:mpeg:dash:schema:mpd:2011" mediaPresentationDuration="PT12S" type="static">
  <Period>
    <AdaptationSet mimeType="video/mp4">
      <SegmentList timescale="1" duration="4">
        <Initialization sourceURL="init.mp4"/>
        <SegmentURL media="seg1.m4s"/>
        <SegmentURL media="seg2.m4s"/>
        <SegmentURL media="seg3.m4s"/>
      </SegmentList>
      <Representation id="v1" bandwidth="900000" width="640" height="360" codecs="avc1.4d401e">
        <BaseURL>https://cdn.example.com/dash/</BaseURL>
      </Representation>
    </AdaptationSet>
  </Period>
</MPD>)XML";

static const char* kMpdDynamic = R"XML(<?xml version="1.0" encoding="UTF-8"?>
<MPD xmlns="urn:mpeg:dash:schema:mpd:2011" type="dynamic">
  <Period>
    <AdaptationSet mimeType="video/mp4">
      <Representation id="v1" bandwidth="1000000" width="640" height="360" codecs="avc1.4d401e">
        <BaseURL>https://cdn.example.com/live.mp4</BaseURL>
      </Representation>
    </AdaptationSet>
  </Period>
</MPD>)XML";

static const char* kSmilBasic = R"XML(<?xml version="1.0" encoding="UTF-8"?>
<smil>
  <head>
    <meta name="title" content="Test Video"/>
    <meta name="description" content="A test description"/>
    <meta name="date" content="2024-03-05"/>
    <meta base="https://cdn.example.com/smil/"/>
  </head>
  <body>
    <video src="rtmp://example.com/vod/mp4:movie.mp4" system-bitrate="1500000" width="1280" height="720"/>
    <video src="movie.mp4" system-bitrate="800000" width="640" height="360"/>
    <video src="movie.m3u8" system-bitrate="2000000"/>
    <audio src="audio.mp3" system-bitrate="128000"/>
    <textstream src="subs-en.vtt" systemLanguage="en" type="text/vtt"/>
    <imagestream src="thumb.jpg" type="image/jpeg" width="160" height="90"/>
  </body>
</smil>)XML";

static const char* kIsmBasic = R"XML(<?xml version="1.0" encoding="UTF-8"?>
<SmoothStreamingMedia MajorVersion="2" MinorVersion="0" Duration="600000000" TimeScale="10000000">
  <StreamIndex Type="video" Url="QualityLevels({bitrate})/Fragments(video={start time})" Name="video" Language="und">
    <QualityLevel Index="0" Bitrate="1500000" FourCC="H264" MaxWidth="1280" MaxHeight="720" CodecPrivateData="000000016764001f"/>
    <QualityLevel Index="1" Bitrate="800000" FourCC="H264" MaxWidth="640" MaxHeight="360" CodecPrivateData="000000016764001e"/>
    <c t="0" d="20000000"/>
    <c d="20000000" r="1"/>
  </StreamIndex>
  <StreamIndex Type="audio" Url="QualityLevels({bitrate})/Fragments(audio={start time})" Name="audio" Language="en">
    <QualityLevel Index="0" Bitrate="128000" FourCC="AACL" SamplingRate="48000" Channels="2" CodecPrivateData="1190"/>
    <c t="0" d="20000000"/>
    <c d="20000000" r="1"/>
  </StreamIndex>
  <StreamIndex Type="text" Url="QualityLevels({bitrate})/Fragments(text={start time})" Name="text" Language="en">
    <QualityLevel Index="0" Bitrate="1000" FourCC="TTML"/>
    <c t="0" d="600000000"/>
  </StreamIndex>
</SmoothStreamingMedia>)XML";

static const char* kM3u8Media = R"M3U8(#EXTM3U
#EXT-X-VERSION:3
#EXT-X-TARGETDURATION:10
#EXT-X-MEDIA-SEQUENCE:0
#EXTINF:10.0,
seg0.ts
#EXTINF:10.0,
seg1.ts
#EXT-X-ENDLIST
)M3U8";

static const char* kHtml5Basic = R"HTML(<html><body>
<video poster="https://example.com/poster.jpg" preload="none">
  <source src="https://cdn.example.com/v-720.mp4" label="720p" type="video/mp4"/>
  <source src="https://cdn.example.com/v-360.mp4" label="360p" type="video/mp4"/>
  <track kind="subtitles" srclang="en" src="https://cdn.example.com/subs.vtt"/>
</video>
<audio src="https://cdn.example.com/a.mp3"></audio>
</body></html>)HTML";

static WebpageFetcher fake_fetch(const std::map<std::string, std::string>& pages) {
    return [pages](const FetchRequest& req) -> std::optional<FetchResult> {
        auto it = pages.find(req.url);
        if (it == pages.end()) return std::nullopt;
        return FetchResult{it->second, req.url};
    };
}

static ManifestDeps deps_for(const std::map<std::string, std::string>& pages) {
    ManifestDeps d;
    d.fetch = fake_fetch(pages);
    return d;
}

static XmlNode must_parse(const std::string& text) {
    auto doc = parse_xml(text);
    if (!doc) throw std::runtime_error("fixture did not parse");
    return *doc;
}

static const Value* find_format(const std::vector<Value>& fmts, const std::string& id) {
    for (const auto& f : fmts)
        if (f.get_string("format_id") == id) return &f;
    return nullptr;
}

int main() {
    // ---- xml_mini ----
    {
        XmlNode doc = must_parse(kF4mV1);
        CHECK_EQ(doc.tag, "{http://ns.adobe.com/f4m/1.0}manifest");
        CHECK_EQ(doc.local, "manifest");
        auto media = doc.find_children("{http://ns.adobe.com/f4m/1.0}media");
        CHECK_EQ(media.size(), 2u);
        CHECK_EQ(media[0]->attr("bitrate").value_or(""), "800");
        CHECK_EQ(doc.xpath_text({"{http://ns.adobe.com/f4m/1.0}baseURL"}).value_or(""),
                 "https://cdn.example.com/vod/");
        CHECK_EQ(doc.findall_path(".//{http://ns.adobe.com/f4m/1.0}media").size(), 2u);
        CHECK(doc.find_path("{http://ns.adobe.com/f4m/1.0}mimeType") != nullptr);
        // Prefixed namespaces expand the same way.
        XmlNode doc2 = must_parse(
            "<f:manifest xmlns:f=\"http://ns.adobe.com/f4m/1.0\">"
            "<f:media bitrate=\"42\" url=\"x.mp4\"/></f:manifest>");
        CHECK_EQ(doc2.tag, "{http://ns.adobe.com/f4m/1.0}manifest");
        CHECK_EQ(doc2.find_children("{http://ns.adobe.com/f4m/1.0}media").size(), 1u);
        // Entities + CDATA + comments.
        XmlNode doc3 = must_parse(
            "<root><!-- hi --><a><![CDATA[x<y&z]]></a><b>t&amp;u&#65;</b></root>");
        CHECK_EQ(doc3.find_child("a")->text, "x<y&z");
        CHECK_EQ(doc3.find_child("b")->text, "t&uA");
        CHECK(!parse_xml("<root><unclosed>"));
        CHECK(!parse_xml("not xml at all"));
        CHECK_EQ(xml_unescape("a &lt; b &quot;q&quot; &#x41;"), "a < b \"q\" A");
    }
    // ---- F4M (pure parse) ----
    {
        ManifestDeps deps;
        auto fmts = parse_f4m_formats(must_parse(kF4mV1), "https://example.com/manifest.f4m",
                                      "vid1", deps);
        CHECK_EQ(fmts.size(), 2u);
        CHECK_EQ(fmts[0].get_string("format_id"), "800");
        // Python joins baseURL + '/' + url even when baseURL ends with '/'.
        CHECK_EQ(fmts[0].get_string("url"), "https://cdn.example.com/vod//low.mp4");
        CHECK_EQ(fmts[0].get_number("tbr"), 800.0);
        CHECK_EQ(fmts[0].get_number("width"), 640.0);
        CHECK_EQ(fmts[0].get_number("height"), 360.0);
        CHECK(fmts[0].find("ext")->is_null());
        CHECK_EQ(fmts[1].get_string("url"), "https://other.example.com/high.mp4");
        CHECK_EQ(fmts[1].get_string("format_id"), "2500");

        auto v2 = parse_f4m_formats(must_parse(kF4mV2), "https://example.com/manifest.f4m",
                                    "vid1", deps);
        CHECK_EQ(v2.size(), 1u);
        CHECK_EQ(v2[0].get_string("ext"), "flv");
        CHECK_EQ(v2[0].get_string("url"), "https://example.com/manifest.f4m");
        CHECK_EQ(v2[0].get_number("tbr"), 1200.0);

        CHECK(parse_f4m_formats(must_parse(kF4mPv), "https://example.com/manifest.f4m",
                                "vid1", deps)
                  .empty());
        auto drm = parse_f4m_formats(must_parse(kF4mDrm), "https://example.com/manifest.f4m",
                                     "vid1", deps);
        CHECK_EQ(drm.size(), 1u);
        CHECK_EQ(drm[0].get_string("format_id"), "1500");
    }
    // ---- F4M (fetch wrapper) ----
    {
        auto deps = deps_for({{"https://example.com/manifest.f4m", kF4mV1}});
        auto fmts = extract_f4m_formats(deps.fetch, "https://example.com/manifest.f4m",
                                        "vid1", deps);
        CHECK_EQ(fmts.size(), 2u);
        ManifestOpts nf;
        nf.fatal = false;
        CHECK(extract_f4m_formats(deps.fetch, "https://example.com/nope.f4m", "vid1", deps, nf)
                  .empty());
        CHECK_THROWS(extract_f4m_formats(deps.fetch, "https://example.com/nope.f4m", "vid1",
                                         deps, ManifestOpts{}));
        // Malformed XML: non-fatal -> empty, fatal -> throw.
        auto bad = deps_for({{"https://example.com/bad.f4m", "<manifest><oops"}});
        CHECK(extract_f4m_formats(bad.fetch, "https://example.com/bad.f4m", "vid1", bad, nf)
                  .empty());
        CHECK_THROWS(extract_f4m_formats(bad.fetch, "https://example.com/bad.f4m", "vid1",
                                         bad, ManifestOpts{}));
    }
    // ---- MPD: SegmentTemplate ----
    {
        ManifestDeps deps;
        ManifestOpts opts;
        opts.mpd_id = "dash";
        auto [fmts, subs] = parse_mpd_formats_and_subtitles(
            must_parse(kMpdTemplate), "dash", "", "https://example.com/manifest.mpd", deps,
            opts);
        CHECK_EQ(fmts.size(), 3u);
        const Value* v720 = find_format(fmts, "dash-v720");
        CHECK(v720 != nullptr);
        if (v720) {
            CHECK_EQ(v720->get_number("tbr"), 2500.0);
            CHECK_EQ(v720->get_number("width"), 1280.0);
            CHECK_EQ(v720->get_number("aspect_ratio"), 1.78);
            CHECK_EQ(v720->get_number("fps"), 30.0);
            CHECK_EQ(v720->get_string("vcodec"), "avc1.64001f");
            CHECK_EQ(v720->get_string("ext"), "mp4");
            CHECK_EQ(v720->get_string("container"), "mp4_dash");
            CHECK_EQ(v720->get_string("protocol"), "http_dash_segments");
            const Value* frags = v720->find("fragments");
            CHECK(frags != nullptr && frags->as_array().size() == 11u);
            if (frags && frags->as_array().size() == 11u) {
                CHECK_EQ(frags->as_array()[0].get_string("path"), "init-2500000.m4s");
                CHECK_EQ(frags->as_array()[1].get_string("path"), "seg-1.m4s");
                CHECK_EQ(frags->as_array()[1].get_number("duration"), 6.0);
                CHECK_EQ(frags->as_array()[10].get_string("path"), "seg-10.m4s");
            }
            CHECK(v720->find("is_dash_periods") != nullptr);
            CHECK_EQ(v720->get_number("manifest_stream_number"), 0.0);
        }
        const Value* a128 = find_format(fmts, "dash-a128");
        CHECK(a128 != nullptr);
        if (a128) {
            CHECK_EQ(a128->get_string("ext"), "m4a");
            CHECK_EQ(a128->get_string("container"), "m4a_dash");
            CHECK_EQ(a128->get_string("language"), "en");
            CHECK_EQ(a128->get_number("asr"), 48000.0);
            CHECK_EQ(a128->get_string("acodec"), "mp4a.40.2");
            CHECK_EQ(a128->get_string("vcodec"), "none");
        }
        const Value* en = subs.find("en");
        CHECK(en != nullptr && en->as_array().size() == 1u);
        if (en && !en->as_array().empty()) {
            CHECK_EQ(en->as_array()[0].get_string("url"),
                     "https://cdn.example.com/subs/en.vtt");
            CHECK_EQ(en->as_array()[0].get_string("ext"), "vtt");
        }
    }
    // ---- MPD: SegmentTimeline ($Time$) ----
    {
        ManifestDeps deps;
        auto [fmts, subs] = parse_mpd_formats_and_subtitles(
            must_parse(kMpdTimeline), std::nullopt, "",
            "https://example.com/manifest.mpd", deps);
        CHECK_EQ(fmts.size(), 1u);
        CHECK_EQ(fmts[0].get_string("format_id"), "v1");
        const Value* frags = fmts[0].find("fragments");
        CHECK(frags != nullptr && frags->as_array().size() == 4u);
        if (frags && frags->as_array().size() == 4u) {
            CHECK_EQ(frags->as_array()[0].get_string("path"), "v-init.m4s");
            CHECK_EQ(frags->as_array()[1].get_string("path"), "v-0.m4s");
            CHECK_EQ(frags->as_array()[1].get_number("duration"), 10.0);
            CHECK_EQ(frags->as_array()[2].get_string("path"), "v-10000.m4s");
            CHECK_EQ(frags->as_array()[3].get_string("path"), "v-20000.m4s");
            CHECK_EQ(frags->as_array()[3].get_number("duration"), 5.0);
        }
        CHECK(subs.as_object().empty());
    }
    // ---- MPD: single file + SegmentList + dynamic ----
    {
        ManifestDeps deps;
        auto [fmts, subs] = parse_mpd_formats_and_subtitles(
            must_parse(kMpdSingle), std::nullopt, "",
            "https://example.com/manifest.mpd", deps);
        CHECK_EQ(fmts.size(), 1u);
        CHECK_EQ(fmts[0].get_string("url"), "https://cdn.example.com/full.mp4");
        CHECK(fmts[0].find("fragments") == nullptr);
        CHECK_EQ(fmts[0].get_number("manifest_stream_number"), 0.0);

        auto [lfmts, lsubs] = parse_mpd_formats_and_subtitles(
            must_parse(kMpdList), std::nullopt, "", "https://example.com/manifest.mpd",
            deps);
        CHECK_EQ(lfmts.size(), 1u);
        CHECK_EQ(lfmts[0].get_string("fragment_base_url"),
                 "https://cdn.example.com/dash/");
        const Value* frags = lfmts[0].find("fragments");
        CHECK(frags != nullptr && frags->as_array().size() == 4u);
        if (frags && frags->as_array().size() == 4u) {
            CHECK_EQ(frags->as_array()[0].get_string("path"), "init.mp4");
            CHECK_EQ(frags->as_array()[1].get_string("path"), "seg1.m4s");
            CHECK_EQ(frags->as_array()[1].get_number("duration"), 4.0);
            CHECK_EQ(frags->as_array()[3].get_string("path"), "seg3.m4s");
        }

        auto [dfmts, dsubs] = parse_mpd_formats_and_subtitles(
            must_parse(kMpdDynamic), std::nullopt, "",
            "https://example.com/manifest.mpd", deps);
        CHECK_EQ(dfmts.size(), 1u);  // dynamic_mpd defaults to true
        ManifestDeps no_dyn;
        no_dyn.dynamic_mpd = false;
        auto periods = parse_mpd_periods(must_parse(kMpdDynamic), std::nullopt, "",
                                         "https://example.com/manifest.mpd", no_dyn);
        CHECK(periods.empty());
    }
    // ---- MPD: fetch wrapper + VOD duration ----
    {
        auto deps = deps_for({{"https://example.com/manifest.mpd", kMpdTemplate},
                              {"https://example.com/dyn.mpd", kMpdDynamic}});
        ManifestOpts opts;
        opts.mpd_id = "dash";
        auto fmts = extract_mpd_formats(deps.fetch, "https://example.com/manifest.mpd",
                                        "vid1", deps, opts);
        CHECK_EQ(fmts.size(), 3u);
        // fragment_base_url comes from base_url(manifest URL) here.
        CHECK_EQ(fmts[0].get_string("fragment_base_url"), "https://example.com/");
        auto dur = extract_mpd_vod_duration(deps.fetch, "https://example.com/manifest.mpd",
                                            "vid1", deps);
        CHECK(dur && *dur == 60);
        auto nodur = extract_mpd_vod_duration(deps.fetch, "https://example.com/nope.mpd",
                                              "vid1", deps);
        CHECK(!nodur);
    }
    // ---- SMIL ----
    {
        auto deps = deps_for({{"https://example.com/video.smil", kSmilBasic},
                              {"https://cdn.example.com/smil/movie.m3u8", kM3u8Media},
                              {"https://cdn.example.com/smil/movie.mp4", "fake mp4"},
                              {"https://cdn.example.com/smil/audio.mp3", "fake mp3"}});
        Value info = extract_smil_info(deps.fetch, "https://example.com/video.smil", "vid1",
                                       deps);
        CHECK_EQ(info.get_string("id"), "video");
        CHECK_EQ(info.get_string("title"), "Test Video");
        CHECK_EQ(info.get_string("description"), "A test description");
        CHECK_EQ(info.get_string("upload_date"), "20240305");
        const Value* fmts = info.find("formats");
        CHECK(fmts != nullptr && fmts->as_array().size() == 4u);
        if (fmts && fmts->as_array().size() == 4u) {
            // The rtmp entry has no streamer/proto, so Python drops it too.
            CHECK_EQ(fmts->as_array()[0].get_string("format_id"), "http-800");
            CHECK_EQ(fmts->as_array()[0].get_string("url"),
                     "https://cdn.example.com/smil/movie.mp4");
            CHECK_EQ(fmts->as_array()[0].get_number("tbr"), 800.0);
            CHECK_EQ(fmts->as_array()[1].get_string("format_id"), "hls-2000");
            CHECK_EQ(fmts->as_array()[1].get_string("url"),
                     "https://cdn.example.com/smil/movie.m3u8");
            CHECK_EQ(fmts->as_array()[2].get_string("format_id"), "http-128");
            CHECK_EQ(fmts->as_array()[3].get_string("format_id"), "imagestream-1");
            CHECK_EQ(fmts->as_array()[3].get_string("url"), "thumb.jpg");
            CHECK_EQ(fmts->as_array()[3].get_string("ext"), "jpg");
        }
        const Value* subs = info.find("subtitles");
        const Value* en = subs ? subs->find("en") : nullptr;
        CHECK(en != nullptr && en->as_array().size() == 1u);
        if (en && !en->as_array().empty()) {
            CHECK_EQ(en->as_array()[0].get_string("url"), "subs-en.vtt");
            CHECK_EQ(en->as_array()[0].get_string("ext"), "vtt");
        }
        // Direct subtitle parse (same fixture, no fetch).
        Value ssubs = parse_smil_subtitles(must_parse(kSmilBasic));
        const Value* sen = ssubs.find("en");
        CHECK(sen != nullptr && sen->as_array().size() == 1u);
    }
    // ---- ISM ----
    {
        ManifestDeps deps;
        auto [fmts, subs] = parse_ism_formats_and_subtitles(
            must_parse(kIsmBasic), "https://example.com/manifest.ism/Manifest", "mss",
            nullptr);
        CHECK_EQ(fmts.size(), 3u);
        const Value* v1500 = find_format(fmts, "mss-video-1500");
        CHECK(v1500 != nullptr);
        if (v1500) {
            CHECK_EQ(v1500->get_string("ext"), "ismv");
            CHECK_EQ(v1500->get_number("tbr"), 1500.0);
            CHECK_EQ(v1500->get_string("vcodec"), "H264");
            const Value* frags = v1500->find("fragments");
            CHECK(frags != nullptr && frags->as_array().size() == 2u);
            if (frags && frags->as_array().size() == 2u) {
                CHECK_EQ(frags->as_array()[0].get_string("url"),
                         "https://example.com/manifest.ism/QualityLevels(1500000)/Fragments(video=0)");
                CHECK_EQ(frags->as_array()[0].get_number("duration"), 2.0);
                CHECK_EQ(frags->as_array()[1].get_string("url"),
                         "https://example.com/manifest.ism/QualityLevels(1500000)/Fragments(video=20000000)");
            }
            const Value* dp = v1500->find("_download_params");
            CHECK(dp != nullptr && dp->get_number("duration") == 600000000.0);
        }
        const Value* a128 = find_format(fmts, "mss-audio-128");
        CHECK(a128 != nullptr);
        if (a128) {
            CHECK_EQ(a128->get_string("language"), "eng");
            CHECK_EQ(a128->get_number("asr"), 48000.0);
            CHECK_EQ(a128->get_string("acodec"), "AACL");
            CHECK_EQ(a128->get_number("audio_channels"), 2.0);
        }
        const Value* eng = subs.find("eng");
        CHECK(eng != nullptr && eng->as_array().size() == 1u);
        if (eng && !eng->as_array().empty()) {
            CHECK_EQ(eng->as_array()[0].get_string("ext"), "ismt");
            const Value* frags = eng->as_array()[0].find("fragments");
            CHECK(frags != nullptr && frags->as_array().size() == 1u);
            if (frags && frags->as_array().size() == 1u)
                CHECK_EQ(frags->as_array()[0].get_number("duration"), 60.0);
        }
        // Live ISM -> empty.
        XmlNode live = must_parse(
            "<SmoothStreamingMedia Duration=\"100\" IsLive=\"TRUE\"></SmoothStreamingMedia>");
        auto [lf, ls] = parse_ism_formats_and_subtitles(
            live, "https://example.com/live.ism/Manifest", "mss", nullptr);
        CHECK(lf.empty());
        CHECK(ls.as_object().empty());
    }
    // ---- Akamai ----
    {
        auto deps = deps_for(
            {{"https://example.com/z/vid,500,800,1200,.csmil/manifest.f4m?hdcore=3.7.0",
              kF4mV1},
             {"https://example.com/i/vid,500,800,1200,.csmil/master.m3u8", kM3u8Media}});
        auto [fmts, subs] = extract_akamai_formats_and_subtitles(
            deps.fetch, "https://example.com/i/vid,500,800,1200,.csmil/master.m3u8",
            "vid1", deps);
        // 2 f4m formats (rewritten /z/ URL proves the rewrite) + 1 m3u8.
        CHECK_EQ(fmts.size(), 3u);
        if (fmts.size() == 3u) {
            CHECK_EQ(fmts[0].get_string("extra_param_to_segment_url"), "hdcore=3.7.0");
            CHECK_EQ(fmts[0].get_string("format_id"), "hds-800");
            CHECK_EQ(fmts[2].get_string("url"),
                     "https://example.com/i/vid,500,800,1200,.csmil/master.m3u8");
        }
        CHECK(subs.as_object().empty());
    }
    // ---- Wowza ----
    {
        auto deps = deps_for(
            {{"http://example.com/vod/mp4:movie/playlist.m3u8", kM3u8Media},
             {"http://example.com/vod/mp4:movie/manifest.f4m", kF4mV1},
             {"http://example.com/vod/mp4:movie/manifest.mpd", kMpdSingle},
             {"https://example.com/vod/smil:movie.smil/playlist.m3u8", kM3u8Media},
             {"https://example.com/vod/smil:movie.smil/manifest.f4m", kF4mV1},
             {"https://example.com/vod/smil:movie.smil/manifest.mpd", kMpdSingle},
             {"https://example.com/vod/smil:movie.smil/jwplayer.smil", kSmilBasic},
             {"https://cdn.example.com/smil/movie.m3u8", kM3u8Media},
             {"https://cdn.example.com/smil/movie.mp4", "fake mp4"},
             {"https://cdn.example.com/smil/audio.mp3", "fake mp3"}});
        auto fmts = extract_wowza_formats(deps.fetch, "rtmp://example.com/vod/mp4:movie",
                                          "vid1", deps);
        CHECK_EQ(fmts.size(), 5u);  // m3u8 1 + f4m 2 + mpd 1 + rtmp 1
        if (fmts.size() == 5u) {
            CHECK_EQ(fmts[0].get_string("url"),
                     "http://example.com/vod/mp4:movie/playlist.m3u8");
            CHECK_EQ(fmts[4].get_string("format_id"), "rtmp");
            CHECK_EQ(fmts[4].get_string("url"), "rtmp://example.com/vod/mp4:movie");
        }
        auto smil_fmts = extract_wowza_formats(
            deps.fetch, "https://example.com/vod/smil:movie.smil/playlist.m3u8", "vid1",
            deps);
        CHECK_EQ(smil_fmts.size(), 8u);  // m3u8 1 + f4m 2 + mpd 1 + smil 4
        bool has_rtmp = false;
        for (const auto& f : smil_fmts)
            if (f.get_string("protocol") == "rtmp") has_rtmp = true;
        CHECK(!has_rtmp);
        auto skipped = extract_wowza_formats(deps.fetch, "rtmp://example.com/vod/mp4:movie",
                                             "vid1", deps, "m3u8_native",
                                             {"dash", "f4m"});
        CHECK_EQ(skipped.size(), 2u);  // m3u8 1 + rtmp 1
    }
    // ---- HTML5 media entries ----
    {
        auto deps = deps_for({{"https://cdn.example.com/master.m3u8", kM3u8Media}});
        auto entries = parse_html5_media_entries("https://example.com/page", kHtml5Basic,
                                                 "vid1", deps);
        CHECK_EQ(entries.size(), 2u);
        if (entries.size() == 2u) {
            const Value* fmts = entries[0].find("formats");
            CHECK(fmts != nullptr && fmts->as_array().size() == 2u);
            if (fmts && fmts->as_array().size() == 2u) {
                CHECK_EQ(fmts->as_array()[0].get_string("format_id"), "720p");
                CHECK_EQ(fmts->as_array()[0].get_number("height"), 720.0);
                CHECK_EQ(fmts->as_array()[0].get_string("url"),
                         "https://cdn.example.com/v-720.mp4");
                CHECK_EQ(fmts->as_array()[1].get_string("format_id"), "360p");
                CHECK_EQ(fmts->as_array()[1].get_number("height"), 360.0);
                const Value* hh = fmts->as_array()[0].find("http_headers");
                CHECK(hh != nullptr &&
                      hh->get_string("Referer") == "https://example.com/page");
            }
            const Value* subs = entries[0].find("subtitles");
            const Value* en = subs ? subs->find("en") : nullptr;
            CHECK(en != nullptr && en->as_array().size() == 1u);
            CHECK_EQ(entries[0].get_string("thumbnail"),
                     "https://example.com/poster.jpg");
            const Value* afmts = entries[1].find("formats");
            CHECK(afmts != nullptr && afmts->as_array().size() == 1u);
            if (afmts && afmts->as_array().size() == 1u) {
                CHECK_EQ(afmts->as_array()[0].get_string("ext"), "mp3");
                CHECK_EQ(afmts->as_array()[0].get_string("vcodec"), "none");
            }
            CHECK(entries[1].find("thumbnail")->is_null());
        }
        auto m3u8_entries = parse_html5_media_entries(
            "https://example.com/page",
            "<html><body><video src=\"https://cdn.example.com/master.m3u8\"></video></body></html>",
            "vid1", deps);
        CHECK_EQ(m3u8_entries.size(), 1u);
        if (m3u8_entries.size() == 1u) {
            const Value* fmts = m3u8_entries[0].find("formats");
            CHECK(fmts != nullptr && fmts->as_array().size() == 1u);
            if (fmts && fmts->as_array().size() == 1u)
                CHECK_EQ(fmts->as_array()[0].get_string("url"),
                         "https://cdn.example.com/master.m3u8");
        }
    }
    return test_finish("test_extractor_manifests");
}
