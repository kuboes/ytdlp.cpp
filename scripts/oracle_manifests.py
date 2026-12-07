"""Oracle for the C++ manifest port: run Python yt-dlp's real parsers on
the same fixtures the C++ tests embed, and dump JSON.

Usage: python3 /tmp/oracle_manifests.py [case ...]
"""
import json
import sys
import xml.etree.ElementTree as ET

sys.path.insert(0, '/home/hatch/workspace/yt-dlp-cpp/yt-dlp-src')
sys.path.insert(0, '/home/hatch/workspace/yt-dlp-cpp/yt-dlp-src/test')
from test.helper import FakeYDL
from yt_dlp.extractor.common import InfoExtractor

F4M_V1 = """<?xml version="1.0" encoding="UTF-8"?>
<manifest xmlns="http://ns.adobe.com/f4m/1.0">
  <baseURL>https://cdn.example.com/vod/</baseURL>
  <mimeType>video/mp4</mimeType>
  <media bitrate="800" width="640" height="360" url="low.mp4"/>
  <media bitrate="2500" width="1280" height="720" url="https://other.example.com/high.mp4"/>
</manifest>"""

F4M_V2_BOOTSTRAP = """<?xml version="1.0" encoding="UTF-8"?>
<manifest xmlns="http://ns.adobe.com/f4m/2.0">
  <bootstrapInfo id="b1">AAAA</bootstrapInfo>
  <media bitrate="1200" width="854" height="480" href="mid.f4m"/>
</manifest>"""

F4M_PV = """<?xml version="1.0" encoding="UTF-8"?>
<manifest xmlns="http://ns.adobe.com/f4m/1.0">
  <pv-2.0>challenge123;extra</pv-2.0>
  <media bitrate="800" url="low.mp4"/>
</manifest>"""

F4M_DRM = """<?xml version="1.0" encoding="UTF-8"?>
<manifest xmlns="http://ns.adobe.com/f4m/1.0">
  <media bitrate="800" url="low.mp4" drmAdditionalHeaderId="x"/>
  <media bitrate="1500" url="mid.mp4"/>
</manifest>"""

MPD_TEMPLATE = """<?xml version="1.0" encoding="UTF-8"?>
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
</MPD>"""

MPD_TIMELINE = """<?xml version="1.0" encoding="UTF-8"?>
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
</MPD>"""

MPD_SINGLE = """<?xml version="1.0" encoding="UTF-8"?>
<MPD xmlns="urn:mpeg:dash:schema:mpd:2011" mediaPresentationDuration="PT100S" type="static">
  <Period>
    <AdaptationSet mimeType="video/mp4">
      <Representation id="v1" bandwidth="2000000" width="1920" height="1080" codecs="avc1.640028">
        <BaseURL>https://cdn.example.com/full.mp4</BaseURL>
      </Representation>
    </AdaptationSet>
  </Period>
</MPD>"""

MPD_LIST = """<?xml version="1.0" encoding="UTF-8"?>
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
</MPD>"""

MPD_DYNAMIC = """<?xml version="1.0" encoding="UTF-8"?>
<MPD xmlns="urn:mpeg:dash:schema:mpd:2011" type="dynamic">
  <Period>
    <AdaptationSet mimeType="video/mp4">
      <Representation id="v1" bandwidth="1000000" width="640" height="360" codecs="avc1.4d401e">
        <BaseURL>https://cdn.example.com/live.mp4</BaseURL>
      </Representation>
    </AdaptationSet>
  </Period>
</MPD>"""

SMIL_BASIC = """<?xml version="1.0" encoding="UTF-8"?>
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
</smil>"""

ISM_BASIC = """<?xml version="1.0" encoding="UTF-8"?>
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
</SmoothStreamingMedia>"""

HTML5_BASIC = """<html><body>
<video poster="https://example.com/poster.jpg" preload="none">
  <source src="https://cdn.example.com/v-720.mp4" label="720p" type="video/mp4"/>
  <source src="https://cdn.example.com/v-360.mp4" label="360p" type="video/mp4"/>
  <track kind="subtitles" srclang="en" src="https://cdn.example.com/subs.vtt"/>
</video>
<audio src="https://cdn.example.com/a.mp3"></audio>
</body></html>"""

HTML5_M3U8 = """<html><body>
<video src="https://cdn.example.com/master.m3u8"></video>
</body></html>"""


def make_ie():
    fydl = FakeYDL()
    ie = InfoExtractor(fydl)
    return ie


def dump(obj):
    return json.dumps(obj, indent=1, sort_keys=True, default=str, ensure_ascii=False)


def main():
    cases = sys.argv[1:] or ['all']
    ie = make_ie()

    def run(name, fn):
        if cases != ['all'] and name not in cases:
            return
        try:
            print(f'===== {name} =====')
            print(dump(fn()))
        except Exception as e:
            print(f'===== {name} =====')
            print(f'ERROR {type(e).__name__}: {e}')

    run('f4m_v1', lambda: ie._parse_f4m_formats(
        ET.fromstring(F4M_V1), 'https://example.com/manifest.f4m', 'vid1'))
    run('f4m_v2_bootstrap', lambda: ie._parse_f4m_formats(
        ET.fromstring(F4M_V2_BOOTSTRAP), 'https://example.com/manifest.f4m', 'vid1'))
    run('f4m_pv', lambda: ie._parse_f4m_formats(
        ET.fromstring(F4M_PV), 'https://example.com/manifest.f4m', 'vid1'))
    run('f4m_drm', lambda: ie._parse_f4m_formats(
        ET.fromstring(F4M_DRM), 'https://example.com/manifest.f4m', 'vid1'))

    def mpd(name, xml, **kw):
        doc = ET.fromstring(xml)
        periods = list(ie._parse_mpd_periods(doc, kw.get('mpd_id'), '', kw.get('mpd_url')))
        return ie._merge_mpd_periods(periods)

    run('mpd_template', lambda: mpd('x', MPD_TEMPLATE, mpd_id='dash',
                                    mpd_url='https://example.com/manifest.mpd'))
    run('mpd_timeline', lambda: mpd('x', MPD_TIMELINE,
                                    mpd_url='https://example.com/manifest.mpd'))
    run('mpd_single', lambda: mpd('x', MPD_SINGLE,
                                  mpd_url='https://example.com/manifest.mpd'))
    run('mpd_list', lambda: mpd('x', MPD_LIST,
                                mpd_url='https://example.com/manifest.mpd'))
    run('mpd_dynamic', lambda: mpd('x', MPD_DYNAMIC,
                                   mpd_url='https://example.com/manifest.mpd'))

    # SMIL with stubbed nested extractors
    ie2 = make_ie()
    ie2._extract_m3u8_formats_and_subtitles = lambda url, vid, *a, **k: (
        [{'format_id': 'hls-stub', 'url': url, 'ext': 'mp4'}], {})
    ie2._is_valid_url = lambda url, vid, *a, **k: True
    run('smil_basic', lambda: ie2._parse_smil(
        ET.fromstring(SMIL_BASIC), 'https://example.com/video.smil', 'vid1'))
    run('smil_subs', lambda: ie2._parse_smil_subtitles(ET.fromstring(SMIL_BASIC)))

    run('ism_basic', lambda: ie._parse_ism_formats_and_subtitles(
        ET.fromstring(ISM_BASIC), 'https://example.com/manifest.ism/Manifest', 'vid1'))

    # akamai / wowza with stubbed sub-extractors (record URLs)
    ie3 = make_ie()
    calls = []
    ie3._extract_f4m_formats = lambda url, vid, *a, **k: (
        calls.append(('f4m', url)) or
        [{'format_id': 'hds-800', 'url': url, 'ext': 'flv'}])
    ie3._extract_m3u8_formats_and_subtitles = lambda url, vid, *a, **k: (
        calls.append(('m3u8', url)) or
        ([{'format_id': 'hls-800', 'url': url, 'ext': 'mp4', 'vcodec': 'avc1'}], {}))
    ie3._extract_mpd_formats = lambda url, vid, *a, **k: (
        calls.append(('mpd', url)) or [])
    ie3._extract_smil_formats = lambda url, vid, *a, **k: (
        calls.append(('smil', url)) or [])
    run('akamai', lambda: (ie3._extract_akamai_formats_and_subtitles(
        'https://example.com/i/vid,500,800,1200,.csmil/master.m3u8', 'vid1'), calls))
    calls.clear()
    run('wowza', lambda: (ie3._extract_wowza_formats(
        'rtmp://example.com/vod/mp4:movie', 'vid1'), calls))
    calls.clear()
    run('wowza_smil', lambda: (ie3._extract_wowza_formats(
        'https://example.com/vod/smil:movie.smil/playlist.m3u8', 'vid1'), calls))

    # html5
    ie4 = make_ie()
    ie4._extract_m3u8_formats = lambda url, vid, *a, **k: (
        [{'format_id': 'hls-stub', 'url': url, 'ext': 'mp4'}])
    ie4._extract_mpd_formats = lambda url, vid, *a, **k: []
    run('html5_basic', lambda: ie4._parse_html5_media_entries(
        'https://example.com/page', HTML5_BASIC, 'vid1'))
    run('html5_m3u8', lambda: ie4._parse_html5_media_entries(
        'https://example.com/page', HTML5_M3U8, 'vid1'))

    run('mpd_vod_duration', lambda: None)


if __name__ == '__main__':
    main()
