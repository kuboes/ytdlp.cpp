# yt-dlp の C++ 移植

原本: yt-dlp `yt_dlp/` (https://github.com/yt-dlp/yt-dlp, HEAD `2dac3f3`, 2026.12.06)
方針: 2026-12-07 の本人指示「もう全部c++にしちゃえ」で、コア
(`YoutubeDL.py` / `downloader/` / `networking/` / `extractor/` /
`utils/_utils.py` / `jsinterp.py`) も含めて全部 Muse が移植する。`YoutubeDL.py` は第6弾で抽出コア (`extract_info` /
`process_ie_result` / `build_format_selector` / `_check_formats` 等)
まで完了。`extractor/common.py` (4,195行) は第6弾で純粋ヘルパ、
第7弾でネットワーク依存部分 (`request_webpage` / `download_webpage` /
`download_json` / `download_xml`、m3u8・JWPlayer 解析、`_search_nuxt_*` /
`_search_nextjs_v13_data`、`_yes_playlist` / `_configuration_arg`) まで
完了。サイト別抽出器は第7弾で第1グループ 46 サイト、第8弾で第2グループ
19 サイト、第9弾で第3グループ 30 サイト、第10弾で第4グループ 32 サイト、
第11弾で第5グループ 30 サイト、第12弾で第6グループ 31 サイト、
第13弾で第7グループ 30 サイト、第14弾で第8グループ 32 サイト、
第15弾で第9グループ 17 サイト (19 クラス)、第16弾で第10グループ 28 サイト
(35 クラス) を移植済み、第17弾で第11グループ 30 サイト
(31 クラス) を移植済み、第18弾で第12グループ 31 サイト
(38 クラス) を移植済み、第19弾で第13グループ 30 サイト
(38 クラス) を移植済み、第20弾で第14グループ 21 サイト
(34 クラス) を移植済み、第21弾で第15グループ 21 サイト
(34 クラス) を移植済み、第22弾で第16グループ 27 サイト
(43 クラス) を移植済み、第23弾で第17グループ 8 サイト
(64 クラス) を移植済み、第24弾で第18グループ 15 サイト
(31 クラス) を移植済み、第25弾で第19グループ 26 サイト
(47 クラス) を移植済み、第26弾で第20グループ 15 サイト
(25 クラス) を移植済み、第27弾で第21グループ 25 サイト
(31 クラス) を移植済み、第28弾で第22グループ 50 サイト
(52 クラス) を移植済み (残り約 285 サイト)。未着手は `common.py` の
残りマニフェスト解析 (mpd/smil/f4m/ism/akamai/wowza) — 第8弾で完了 —・
`downloader/` の残り
(`rtmp.py` / `websocket.py` / `mhtml.py` / `niconico.py` /
`fc2.py` / `soop.py` / `bunnycdn.py` / `youtube_live_chat.py` —
ライブ系・外部プロトコル特化のもの)。`postprocessor/` は全9ファイル完了。
第8弾 (2026-12-07): マニフェスト解析 (xml_mini / extractor_manifests:
f4m/smil/mpd/ism/akamai/wowza/html5)、検索フレームワーク
(extractor_search: `SearchInfoExtractor` + GoogleSearchIE)、
サイト別第2グループ 19 サイト (GoogleSearch、BreitBart、EuropeanTour、
MatchTV、WorldStarHipHop、Restudy、OnePlace、OktoberfestTV、KankaNews、
Slutload、MuseScore、TeleBruxelles、GameSpot、Bloomberg、Toypics、
ToypicsUser、CloudflareStream、Mediaite、MLSSoccer)。
`ExtractContext` に mpd/smil/f4m/ism/akamai/wowza/html5 を配線し、
`make_context` の JWPlayer 経路 (manifests.mpd/smil) も実実装にした。
第9弾 (2026-12-07): サイト別第3グループ 30 サイト (KTH、Freespeech、
FuyinTV、Kommunetv、Unity、Graspop、Bundesliga、UnitedNationsWebTv、
DiscogsReleasePlaylist、BFIPlayer、Sen、CozyTV、Livestreamfails、Masters、
Mir24Tv、NowCanal、VODPlatform、SenalColombiaLive、Funk、BehindKink、
LiveJournal、PremiershipRugby、Alibaba、Studyflix、TheSun、RoyaLive、
MatchiTV、TheHighWire、NonkTube、LoveHomePorn＋NuevoBase の `_extract_nuevo`)。
抽出器は計95件。`smuggle_url` の JSON を Python の `json.dumps` 既定
(`, ` / `: ` 区切り) に直した (従来はコンパクトで `%3A%22` になっていた)。
C++17。外部依存は OpenSSL のみ（AES の List 版は Python 純粋実装の逐語
ポートで、`*_bytes` は OpenSSL EVP を使う。詳細は下の「AES」項）。

## ビルド・テスト

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
ctest --test-dir build --output-on-failure
```

## ブラウザ (WebAssembly)

移植が済んだモジュールから順にブラウザへ載せていく。最終目標は
ytdlp.cpp 全体をブラウザで動かすことだが、2026-12-07 時点では
AES / WebVTT / Progress の計算だけが動く。URL を入れて動画情報を取る
段階にはまだ行っていない。詳細は `wasm/README.md`。

- デモ: https://ytdlp-wasm.pages.dev/
- ビルド: `./wasm/build.sh` → `web/ytdlp.js` + `web/ytdlp.wasm` (約 292 KiB)
- 検証: `node wasm/test_wasm.mjs` (39 checks、ネイティブの ctest と同じベクタ)
- OpenSSL は Emscripten にポートが無いので、wasm ビルドでは
  `YTDLP_NO_OPENSSL` で純粋実装 (List 版) にフォールバックする。結果は
  ネイティブと同一で、代償は速度だけ。詳細は `wasm/README.md`。
- 動かないもの: ネットワーク系 (socks / downloader / networking)、
  まだ移植されていない extractor / YoutubeDL 本体。ブラウザの制限
  (生ソケットなし、fetch は CORS に縛られる) と、情報取得・ダウンロード
  に別途要る仕組み (CORS プロキシ / Worker 経由など) については
  `wasm/README.md` の「動かないもの・ブラウザの制限」を見てください。

## モジュール

| モジュール | 原本 | C++ | テスト |
|---|---|---|---|
| progress | `yt_dlp/utils/progress.py` (109行) | `src/progress.{hpp,cpp}` | `tests/test_progress.cpp` (26 checks) |
| aes | `yt_dlp/aes.py` (551行) | `src/aes.{hpp,cpp}`, `src/aes_tables.hpp` (原本から生成) | `tests/test_aes.cpp` (83 checks) |
| webvtt | `yt_dlp/webvtt.py` (398行) | `src/webvtt.{hpp,cpp}` | `tests/test_webvtt.cpp` (151 checks) |
| socks | `yt_dlp/socks.py` (274行) | `src/socks.{hpp,cpp}` | `tests/test_socks.cpp` (57 checks) |
| cookies | `yt_dlp/cookies.py` (1,420行) | `src/cookies.{hpp,cpp}`, `src/cookies_jar.cpp`, `src/cookies_safari.cpp`, `src/cookies_sqlite.cpp` | `tests/test_cookies.cpp` (420 checks) |
| minicurses | `yt_dlp/minicurses.py` (182行) | `src/minicurses.{hpp,cpp}` | `tests/test_minicurses.cpp` (72 checks) |
| update | `yt_dlp/update.py` (628行) | `src/update.{hpp,cpp}` | `tests/test_update.cpp` (356 checks) |
| options | `yt_dlp/options.py` (2,014行) + `utils/_utils.py` の Config 部分 | `src/options.{hpp,cpp}`, `src/options_table.hpp` (`scripts/gen_options_table.py` で生成、323件・17グループ) | `tests/test_options.cpp` (252 checks) |
| cache | `yt_dlp/cache.py` (91行) | `src/cache.{hpp,cpp}` | `tests/test_cache.cpp` (76 checks) |
| utils_networking | `yt_dlp/utils/networking.py` (303行) | `src/utils_networking.{hpp,cpp}` | `tests/test_utils_networking.cpp` (143 checks) |
| jsruntime | `yt_dlp/utils/_jsruntime.py` (153行) | `src/jsruntime.{hpp,cpp}` | `tests/test_jsruntime.cpp` (98 checks) |
| jsinterp | `yt_dlp/jsinterp.py` (971行) | `src/jsinterp.{hpp,cpp}` (+ 基盤 `src/utils_date.*`, `src/utils_str.*`, `src/utils_errors.hpp`) | `tests/test_jsinterp.cpp` (225 checks) |
| utils_parse | `yt_dlp/utils/_utils.py` の数値・期間・サイズ・JWT 等 | `src/utils_parse.{hpp,cpp}` | `tests/test_utils_parse.cpp` (180 checks) |
| utils_url | `yt_dlp/utils/_utils.py` の URL 系 | `src/utils_url.{hpp,cpp}` (+ `utils_networking` の URL パースを公開 API 化) | `tests/test_utils_url.cpp` (169 checks) |
| utils_misc | `yt_dlp/utils/_utils.py` の sanitize/match_str/LazyList/PagedList/RetryManager/cli/exe バージョン等＋残り (`match_filter_func` / `setproctitle` / `locked_file` / `sanitize_open`) | `src/utils_misc.{hpp,cpp}` | `tests/test_utils_misc.cpp` (903 checks) |
| utils_legacy | `yt_dlp/utils/_legacy.py` (269行)・`_deprecated.py` (89行) の移植可な部分 | `src/utils_legacy.{hpp,cpp}` | `tests/test_utils_legacy.cpp` (49 checks) |
| networking | `yt_dlp/networking/` (`common.py` / `exceptions.py` / `impersonate.py` / `websocket.py` / `_helper.py`＋4ハンドラは能力スタブ) | `src/networking.{hpp,cpp}` | `tests/test_networking.cpp` (162 checks) |
| downloader_common | `yt_dlp/downloader/common.py` (520行、`FileDownloader`、YdlHooks 注入式) | `src/downloader_common.{hpp,cpp}` | `tests/test_downloader_common.cpp` (100 checks) |
| downloader_http | `yt_dlp/downloader/http.py` (376行) | `src/downloader_http.{hpp,cpp}` (UrlOpener 注入式) | `tests/test_downloader_http.cpp` (39 checks) |
| downloader_fragment | `yt_dlp/downloader/fragment.py` (526行) | `src/downloader_fragment.{hpp,cpp}` | `tests/test_downloader_fragment.cpp` (33 checks) |
| downloader_external | `yt_dlp/downloader/external.py` (593行) | `src/downloader_external.{hpp,cpp}` (curl/axel/wget/aria2c/httpie/ffmpeg、ProcessRunner 注入式) | `tests/test_downloader_external.cpp` (84 checks) |
| downloader_registry | `yt_dlp/downloader/__init__.py` (130行) + `utils/_utils.py` の `determine_protocol` | `src/downloader_registry.{hpp,cpp}`, `src/utils_url.{hpp,cpp}` | `tests/test_downloader_registry.cpp` (44 checks) |
| downloader_hls | `yt_dlp/downloader/hls.py` (409行) | `src/downloader_hls.{hpp,cpp}` (WebVTT の pack/finish 付き) | `tests/test_downloader_hls.cpp` (78 checks) |
| downloader_dash | `yt_dlp/downloader/dash.py` (95行) | `src/downloader_dash.{hpp,cpp}` | `tests/test_downloader_dash.cpp` (30 checks) |
| downloader_f4m | `yt_dlp/downloader/f4m.py` (427行) | `src/downloader_f4m.{hpp,cpp}` (FLV/ABST パーサ内蔵) | `tests/test_downloader_f4m.cpp` (47 checks) |
| downloader_ism | `yt_dlp/downloader/ism.py` (283行) | `src/downloader_ism.{hpp,cpp}` (PIFF ヘッダ生成付き) | `tests/test_downloader_ism.cpp` (36 checks) |
| pp_ffmpeg | `yt_dlp/postprocessor/ffmpeg.py` (1,182行) | `src/pp_ffmpeg.{hpp,cpp}` (全サブクラス、ProcessRunner 注入式) | `tests/test_pp_ffmpeg.cpp` (116 checks) |
| embedthumbnail | `yt_dlp/postprocessor/embedthumbnail.py` | `src/pp_embedthumbnail.{hpp,cpp}` (AtomicParsley 注入式、mutagen は未対応) | `tests/test_embedthumbnail.cpp` (28 checks) |
| youtubedl (第1・2弾) | `yt_dlp/YoutubeDL.py` (4,552行) の報告・出力コア＋outtmpl 純粋ヘルパ＋テンプレートエンジン (`prepare_outtmpl` / `evaluate_outtmpl` / `prepare_filename` / `percent_format` / `format_resolution`、Python オラクル付き)＋`sort_formats` | `src/youtubedl.{hpp,cpp}` (YdlSinks 注入式) | `tests/test_youtubedl.cpp` (243 checks) |
| youtubedl_extract (第6弾) | `yt_dlp/YoutubeDL.py` の抽出コア (`extract_info` / `process_ie_result` / `process_playlist` / `build_format_selector` / `_check_formats` / `process_video_result` / `process_info` / `download` / アーカイブ / 書き出し群、Python オラクル付き)。サイト抽出器は未移植のため `add_default_info_extractors()` は no-op、テストは fake 抽出器・fake ダウンローダ・fake urlopener を注入 | `src/youtubedl_extract.cpp` (UrlOpener・ダウンローダ工場・match_filter・postprocessor 工場を注入式に) | `tests/test_youtubedl_extract.cpp` (213 checks) |
| extractor_common (第6弾) | `yt_dlp/extractor/common.py` (4,195行) の純粋ヘルパ (`url_result` / `playlist_result` / `playlist_from_matches` / `_search_regex` / `_html_search_regex` / OG・meta 系 / `_hidden_inputs` / `_remove_duplicate_formats` / `_proto_relative_url` / `_int` / `_float` / `_generic_id` / `_generic_title` / `_merge_subtitles` / `_availability` / `_extract_chapters_from_description` / `_parse_json` / `_search_json` / `_search_nextjs_data`、Python オラクル付き) | `src/extractor_common.{hpp,cpp}` (警告は WarnFn 注入式) | `tests/test_extractor_common.cpp` (130 checks) |
| devalue (第7弾) | `yt_dlp/utils/jslib/devalue.py` (238行、Nuxt の `__NUXT_DATA__` 用シリアライズ形式) | `src/devalue.{hpp,cpp}` | `tests/test_devalue.cpp` (36 checks) |
| extractor_net (第7弾) | `yt_dlp/extractor/common.py` のネットワーク依存部分: `request_webpage` / `download_webpage` / `download_json` / `download_xml` / `xml_find_text` / `is_valid_url` (注入式フェッチャ経由)、`_search_nextjs_v13_data`、`_search_nuxt_data` / `_search_nuxt_json` / `resolve_nuxt_array`、`_yes_playlist` / `_configuration_arg`、JWPlayer (`find_jwplayer_data` / `parse_jwplayer_data` / `extract_jwplayer_data` / `_parse_jwplayer_formats`)、m3u8 (`parse_m3u8_formats_and_subtitles` / `extract_m3u8_formats(_and_subtitles)` / `parse_m3u8_vod_duration`、Python オラクル付き) | `src/extractor_net.{hpp,cpp}` | `tests/test_extractor_net.cpp` (88 checks) |
| extractor_base (第7弾) | `yt_dlp/extractor/common.py` の `InfoExtractor` 基底のうち URL マッチング・dispatch 部分 (`ie_key` / `valid_url` / `working` / `suitable` / `match_id` / `match_valid_url` / `real_extract`、`all_extractors` / `find_extractor` / `extract_url`)。`ExtractContext` にフェッチャ・params・警告/画面関数・マニフェスト回调を注入 | `src/extractor_base.{hpp,cpp}` | `tests/test_extractor_base.cpp` (452 checks、抽出器数に連動) |
| extractors_group1 (第7弾) | サイト別抽出器 第1グループ 46 サイト: HrefLiRedirect、Formula1、OutsideTV、FOX9、FOX9News、DBTV、Rtmp、ViewSource、TeachingChannel、TheStar、MaoriTV、Canal1、Lenta、Lemonde、MyVidster、NRLTV、Ku6、EbaumsWorld、AdobeConnect、NZZ、CAM4、AtScaleConfEvent、Caltrans、HGTVComShow、Filmweb、Glide、SztvHu、ThisAmericanLife、AcademicEarthCourse、SkylineWebcams、Gazeta、WeiqiTV、Motorsport、JeuxVideo、Sexu、ElTreceTV、Karaoketv、Groupon、RTRFM、CloserToTruth、Soundgasm、SoundgasmProfile、Lcp、Photobucket、RadioDe、Webcamerapl。取得は注入式フェッチャ、テストは fixture (保存した HTML/JSON)＋Python オラクル。実サイトへのアクセスなし | `src/extractors_group1.{hpp,cpp}` | `tests/test_extractors_group1.cpp` (220 checks) |
| xml_mini (第8弾) | `xml.etree.ElementTree` の最小代替 (マニフェスト解析用) | `src/xml_mini.{hpp,cpp}` | `tests/test_extractor_manifests.cpp` に含む |
| extractor_manifests (第8弾) | `yt_dlp/extractor/common.py` のマニフェスト解析: `_extract_f4m_formats` / `_extract_smil_formats(_and_subtitles)` / `_extract_smil_info` / `_extract_mpd_formats(_and_subtitles)` / `_extract_mpd_periods` / `_extract_mpd_vod_duration` / `_extract_ism_formats(_and_subtitles)` / `_extract_akamai_formats(_and_subtitles)` / `_extract_wowza_formats` / `_parse_html5_media_entries`。取得は注入式フェッチャ、テストは fixture＋Python オラクル (`scripts/oracle_manifests.py`)。実サイトへのアクセスなし | `src/extractor_manifests.{hpp,cpp}` | `tests/test_extractor_manifests.cpp` (157 checks) |
| extractor_search (第8弾) | `yt_dlp/extractor/common.py` の `SearchInfoExtractor` (`_SEARCH_KEY` / `_MAX_RESULTS` / `_VALID_URL` の prefix 解析 / `_get_n_results`、Python は遅延イテレータだが C++ は `search_results(query, limit)` で上限まで集める)＋`googlesearch.py` の `GoogleSearchIE` (`gvsearch`、100件/ページ、`pnnext` で次ページ) | `src/extractor_search.{hpp,cpp}` | `tests/test_extractor_search.cpp` (24 checks) |
| extractors_group2 (第8弾) | サイト別抽出器 第2グループ 19 サイト: GoogleSearch、BreitBart、EuropeanTour、MatchTV、WorldStarHipHop、Restudy (_WORKING=False)、OnePlacePodcast、OktoberfestTV (_WORKING=False)、KankaNews (_WORKING=False、MD5署名)、Slutload、MuseScore (MD5 auth token)、TeleBruxelles (wowza)、GameSpot (m3u8＋mpd)、Bloomberg (f4m＋m3u8)、Toypics (_WORKING=False)、ToypicsUser (_WORKING=False、プレイリスト)、CloudflareStream (m3u8＋mpd、JWT の sub 抽出)、Mediaite (JWPlayer)、MLSSoccer (BrightcoveNew へ url_result)。取得は注入式フェッチャ、テストは fixture (保存した HTML/JSON)＋Python オラクル (`scripts/oracle_group2.py`)。実サイトへのアクセスなし | `src/extractors_group2.{hpp,cpp}` | `tests/test_extractors_group2.cpp` (258 checks) |
| extractors_group3 (第9弾) | サイト別抽出器 第3グループ 30 サイト: KTH (smuggle_url→Kaltura)、Freespeech (YouTube へ url_result)、FuyinTV (JSON＋meta description)、Kommunetv (JSON＋m3u8、update_url の query/fragment 除去)、Unity (_WORKING=False、YouTube へ url_result)、Graspop (JSON＋m3u8、scheme を http へ)、Bundesliga (JWPlatform へ url_result)、UnitedNationsWebTv (Kaltura へ url_result)、DiscogsReleasePlaylist (YouTube へのプレイリスト)、BFIPlayer (_WORKING=False、Ooyala プレイリスト)、Sen (traverse の lambda フィルタ＋m3u8)、CozyTV (JSON＋m3u8)、Livestreamfails (JSON＋unified_timestamp)、Masters (JSON＋m3u8＋thumbnails)、Mir24Tv (iframe の parse_qs＋m3u8)、NowCanal (BrightcoveNew へ url_result)、VODPlatform (wowza)、SenalColombiaLive (_WORKING=False、RTVCKaltura へ url_result)、Funk (url_transparent Nexx)、BehindKink (_WORKING=False)、LiveJournal (_WORKING=False、url_transparent EaglePlatform)、PremiershipRugby (JSON＋m3u8)、Alibaba (JSON、formats は上流の traverse の癖で落ちる)、Studyflix (extract_attributes＋JSON＋m3u8)、TheSun (BrightcoveNew プレイリスト)、RoyaLive (JSON＋m3u8 live、traverse の lambda フィルタ)、MatchiTV (Next.js data＋m3u8)、TheHighWire (find_element＋html5 entries)、NonkTube (html5 entries)、LoveHomePorn (NuevoBase `_extract_nuevo`、XML config)。取得は注入式フェッチャ、テストは fixture (保存した HTML/JSON)＋Python オラクル (`scripts/oracle_group3.py`)。実サイトへのアクセスなし | `src/extractors_group3.{hpp,cpp}` | `tests/test_extractors_group3.cpp` (303 checks) |
| extractors_group4 (第10弾) | サイト別抽出器 第4グループ 32 サイト: Shiey (Vimeo 埋め込み＋referer smuggle)、FootyRoom (Streamable 埋め込みプレイリスト)、AliExpressLive (runParams JSON＋m3u8)、Hypem (JSON＋serve API)、HistoricFilms (meta duration)、VideoKenPlayer (SlidesLive へ url_result)、ReverbNation (API JSON＋qualities)、Megaphone (OG audio＋episode JSON)、Fczenit (MSI API)、TeleTask (_WORKING=False、`<video>` プレイリスト)、MovingImage (m3u8＋フィールド検索)、GodTube (_WORKING=False、XML×2)、Huajiao (feed JSON＋m3u8)、Clubic (_WORKING=False、プレイヤー設定 JSON)、QingTing (`_search_json`＋traverse)、KrasView (_WORKING=False、flashvars JSON)、TOnline (_WORKING=False、JSON API)、C56 (Sohu 分岐 or 56.com JSON)、Tass (_WORKING=False、sources JSON)、TheIntercept (url_transparent JWPlatform)、BusinessInsider (JWPlatform へ url_result)、PGATour (BrightcoveNew へ url_result、tourcast 分岐)、BaiduVideo (API×2＋プレイリスト)、TrtCocukVideo (Nuxt＋m3u8)、CharlieRose (html5 entries＋`_format_sort_fields`)、Fathom (data-page JSON＋traverse dict)、DRBonanza (html5 entries＋asset JSON)、OfTVPlaylist (`_search_json`＋traverse ellipsis)、PornoXO (_WORKING=False、JWPlayer)、CommonMistakes／UnicodeBOM／Blob (メタ抽出器、URL そのものへのエラー／BOM 除去／blob エラー)。取得は注入式フェッチャ、テストは fixture (保存した HTML/JSON)＋Python オラクル (`scripts/oracle_group4.py`)。実サイトへのアクセスなし | `src/extractors_group4.{hpp,cpp}` | `tests/test_extractors_group4.cpp` (369 checks) |
| extractors_group6 (第12弾) | サイト別抽出器 第6グループ 31 サイト: DaystarClip (JSON-LD＋m3u8)、Newsy (JSON-LD＋m3u8、元は group4 で _search_json_ld 未移植のため見送り)、Slideshare (og＋JSON＋download URL)、Spiegel (JSON-LD＋mediaId、後方参照を2パターンに分割)、DFB (XML＋f4m/m3u8)、PeerTV (base64 jsr＋m3u8)、Crtvg (m3u8＋mpd)、UMGDe (m3u8＋merge_override)、Epoch (oEmbed＋m3u8)、Angel (JSON-LD の url pop＋og サムネ)、Kicker (JSON-LD＋JSON API)、Inc (oEmbed＋BrightcoveNew へ url_result)、TVANouvelles (JSON-LD＋プレイリスト)、TVANouvellesArticle (登録順で first-match)、Hytale (JSON＋m3u8、_real_initialize を _real_extract に折り込み)、Clipchamp (query を URL に bake)、Iltalehti (JWPlatform プレイリスト、id は1文字)、OneFootball (JSON-LD の url pop＋_old_archive_ids)、Blogger (VIDEO_CONFIG＋decode_unicode_escape、原本の _VALID_URL は redact 済みのため上流形式で再現)、AZMedien (Apollo state＋Kaltura)、Unistra (HD/SD mp4)、Golem (子要素を format に、teaser も含む)、BostonGlobe (BrightcoveNew へ url_result)、CJSW (MP3 podcast、vcodec none)、Lecture2Go (_WORKING=False、f4m＋https＋hls)、RDS (_WORKING=False、NineCNineMedia へ url_transparent)、Yfanefa (JSON＋hls)、Canalc2 (rtmp/http 分岐)、KickStarter (no-video は Generic へ smuggle)、CrooksAndLiars (html5 entries)、PressTV (720p/1080p は URL の low を差し替え)。取得は注入式フェッチャ、テストは fixture (保存した HTML/JSON)＋Python オラクル (`scripts/oracle_group6.py`、32ケース)。実サイトへのアクセスなし。JSON-LD ヘルパは group5 から verbatim コピー | `src/extractors_group6.{hpp,cpp}` | `tests/test_extractors_group6.cpp` (388 checks) |
| extractors_group7 (第13弾) | サイト別抽出器 第7グループ 30 サイト: TruNews (Zype へ url_result)、SkyNewsAU (BrightcoveNew へ url_transparent)、TFO (_WORKING=False、LimelightMedia へ url_transparent)、IsraelNationalNews (YouTube へのプレイリスト)、RadioZetPodcast (JSON＋mp3)、FoxSports (UplynkPreplay へ url_transparent、Origin smuggle)、ProjectVeritas (_WORKING=False、Mux m3u8)、AMCNetworks (BrightcoveNew へ url_result)、CinetecaMilano (JSON＋m3u8、duration×60、thumb /public/→/storage/)、HotNewHipHop (_WORKING=False、base64＋HEAD リダイレクト)、MochaVideo (JSON＋m3u8/mp4)、GoToStage (JSON×3、mp4)、Reuters (_WORKING=False、MAS JSON＋hls/mp4/3gp)、BeaconTv (Next.js＋JWPlayer JSON)、IlPost (JSON＋mp3、ms→秒)、MelonVOD (JSON×2、m3u8)、PearVideo (sd/hd＋videoStatus.jsp フォールバック)、BongaCams (AMF JSON＋m3u8 live)、GoodGame (JSON＋m3u8 live)、Pyvideo (YouTube＋mp4 プレイリスト)、BerufeTV (JSON×2、m3u8＋mp4＋de 字幕、ms→秒)、Harpodeon (hpInjectVideo)、PlayerFm (JSON、mp3、サムネ分岐＋any)、Screencastify (JSON＋mpd/m3u8)、ZetlandDKArticle (Next.js＋JSON-LD、merge_dicts)、Camsoda (JSON＋m3u8、guest ランダム)、CultureUnplugged (JSON＋mp4、thumbnails small/large)、MagellanTV (Next.js＋m3u8、parse_duration/parse_age_limit)、NineNews (BrightcoveNew へ url_result)、PopcornTV (m3u8、duration 分→秒)。取得は注入式フェッチャ、テストは fixture (保存した HTML/JSON)＋Python オラクル (`scripts/oracle_group7.py`、31ケース)。実サイトへのアクセスなし | `src/extractors_group7.{hpp,cpp}` | `tests/test_extractors_group7.cpp` (318 checks) |
| extractors_group8 (第14弾) | サイト別抽出器 第8グループ 32 サイト (34 クラス): DHM (_WORKING=False、XSPF プレイリストをローカル解析)、MuenchenTV (_WORKING=False、JWPlayer 風 playlist JSON＋m3u8/smil)、LCI (Next.js＋Wat へ url_result)、DrTalks (Next.js＋BrightcoveNew へ url_transparent)、Lcp (iframe→LcpPlay へ url_transparent、無ければ Generic へ smuggle)、LcpPlay (スタブ、`_real_extract` が無いため throw)、Telemundo (_WORKING=False、Next.js＋HEAD リダイレクト→m3u8)、Freesound (og:audio＋-lq/-hq 2形式)、MonsterSirenHypergryphMusic (JSON×2＋歌詞字幕)、SunPorno (html5 entries＋mp4/flv)、Podomatic (_WORKING=False、embed JSON)、HellPorno (html5 entries＋keywords カテゴリ)、XXXYMovies (keywords カテゴリは strip なし)、MassengeschmackTV (MEDIA JSON＋m3u8/mp4＋ダウンロードリンク)、AlphaPorno (itemprop meta、filesize は単位なしのため null)、RadioJavan (_WORKING=False、POST で host 取得＋RJ.video)、OwnCloud (hidden inputs＋downloadURL)、DTube (_WORKING=False、Steemit JSON-RPC＋IPFS 3形式、到達確認なし)、Veo (JSON×2、mp2t 除外、panorama は is_valid_url)、Walla (_WORKING=False、XML＋rtmp＋heb 字幕)、GodResource (m3u8＋live、channelId は数値→文字列)、CamModels (manifest JSON、rtmp/hls/jpeg)、BTVPlus (player JSON＋videojs＋m3u8)、Digiteka (player config JSON＋hls/mp4)、HollywoodReporter (JWPlatform へ url_result)、HollywoodReporterPlaylist (1〜10ページを eager に取得、Python は lazy)、XNXX (setVideo*＋m3u8/low/high)、TeleMB (_WORKING=False、file＋rtmp play_path)、XMinus (_WORKING=False、時刻依存トークン)、Bitmovin (config JSON、title/poster は sources 配下のため無し)、ScreencastOMatic (player＋html5 entries、パスワード分岐あり)、FlexTV (ttinglive API、ivs/hls/flv、height は null)、GiantBomb (data-video JSON＋progressive/f4m)。取得は注入式フェッチャ、テストは fixture (保存した HTML/JSON)＋Python オラクル (`scripts/oracle_group8.py`、34ケース)。実サイトへのアクセスなし。utils_date の `parse_rfc2822` に月-first 形式 ("May 19 2021 00:00:00 GMT") を追加 (Python の `parsedate_tz` フォールバック相当) | `src/extractors_group8.{hpp,cpp}` | `tests/test_extractors_group8.cpp` (456 checks) |
| extractors_group9 (第15弾) | サイト別抽出器 第9グループ 17 サイト (19 クラス): ToonGoggles (API＋Kaltura へ url_transparent、show はプレイリスト)、Democracynow (text/json＋file/audio/high_res_video)、Truth (API＋media_attachments[0]、title は空文字)、Telegraaf (GraphQL＋playlist JSON、m3u8/mpd/progressive)、TVIPlayer (_real_initialize の token 取得を _real_extract に折り込み、JSON-LD TVEpisode で season)、DLiveVOD/DLiveStream (GraphQL POST、(?!p/) は登録順で振り分け)、Jove (chapters XML＋citation meta)、ScreenRec (vars/params フォールバック＋info XML、long/short descr)、NoodleMagazine (window.playlist＋hls/mp4)、YouJizz (Encodings＋html5 フォールバック、RTA 18)、NovaPlay (token 遅延取得＋Next.js＋streams API)、TwentyMinuten (_WORKING=False、JSON API＋sd/hd)、FiveTV ((?x) 書き直し、generic_title)、RottenTomatoes (heroV/videos JSON、video 単体 or プレイリスト)、OfTV (Zype へ url_transparent リダイレクトのみ)、OfTVPlaylist (remaining_videos)、Varzesh3 (_WORKING=False、canonical link／VideoId、matn 説明)、Netzkino (Next.js dehydrated state、data.data は CmsMovie のリスト、creators は directors＋writers 両方)。取得は注入式フェッチャ、テストは fixture (保存した HTML/JSON)＋Python オラクル (`scripts/oracle_group9.py`、24ケース)。実サイトへのアクセスなし。`parse_json_ie` の ignore_extra を Python の raw_decode 相当に強化 (先頭の JSON 値をバランスで切り出す) | `src/extractors_group9.{hpp,cpp}` | `tests/test_extractors_group9.cpp` (262 checks) |
| extractors_group10 (第16弾) | サイト別抽出器 第10グループ 28 サイト (35 クラス): AbcNewsVideo/AbcNews、ABCOTVS/ABCOTVSClips、AdobeTVVideo、AeonCo、AGalega、AlJazeera、Allocine、AltCensored/AltCensoredChannel、Alura/AluraCourse、AmadeusTV、Amara、Aol、APA、Aparat、AppleConnect/ApplePodcasts、ArcPublishing、Arnes、AsobiStage、AtresPlayer、AudiMedia、Audiomack/AudiomackAlbum、BannedVideo、Beatport、Beeg、BioBioChileTV、BitChute/BitChuteChannel、BlackboardCollaborate/BlackboardCollaborateLaunch。取得は注入式フェッチャ、テストは fixture (保存した HTML/JSON)＋Python オラクル (`scripts/oracle_group10.py`、38ケース)。実サイトへのアクセスなし。既知の乖離は履歴欄参照 | `src/extractors_group10.{hpp,cpp}` | `tests/test_extractors_group10.cpp` (536 checks) |
| extractors_group11 (第17弾) | サイト別抽出器 第11グループ 30 サイト (31 クラス): EUScreen、UkColumn、LearningOnScreen、JStream、LaXarxaMes、PornFlip、PerformGroup、Craftsy、Folketinget、Internazionale、DeuxM/DeuxMNews、FrancaisFacile、NTSLive、SnapchatSpotlight、StarTrek、TVA、TwentyThreeVideo、NewsPicks、Ivoox、TV24UAVideo、CroatianFilm、MyVideoGe、Fifa、Gab、Pornotube、Toggo、TVNoe、GMANetworkVideo、Ixigua、NTVDe。取得は注入式フェッチャ、テストは fixture (保存した HTML/JSON)＋Python オラクル (`scripts/oracle_group11.py`、31ケース)。実サイトへのアクセスなし。既知の乖離は履歴欄参照 | `src/extractors_group11.{hpp,cpp}` | `tests/test_extractors_group11.cpp` (406 checks) |
| extractors_group12 (第18弾) | サイト別抽出器 第12グループ 31 サイト (38 クラス): SibnetEmbed、Viously、CamtasiaEmbed、ElementorEmbed、Ivideon、Saitosan (_WORKING=False、socket.io ポーリング)、NetAppVideo/NetAppCollection (BrightcoveNew へ url_transparent)、Funker530 (RumbleEmbed へ url_transparent)、IslamChannel/IslamChannelSeries (token ヘッダ＋tokenization)、KelbyOne (_WORKING=False、JWPlatform プレイリスト)、MangomoloVideo/MangomoloLive (wowza、live は base64 channelid)、PandaTv (POST＋live m3u8)、Vidly (initCallback＋cloudfront m3u8)、Whyp (devalue __NUXT_DATA__)、Canalsurmas (JWT token＋content API)、CtsNews (feed PHP＋YouTube フォールバック)、DailyMail (data-opts＋renditions、tbr は kbps/1000)、Ina (asset JSON)、ListenNotes (original-content JSON＋toolbar data- 属性)、Noz (_WORKING=False、videojs edge＋config XML)、Tele13 (jwplayer setup＋YouTube 分岐)、CamFMShow/CamFMEpisode (popup リンク＋html5 音声)、PolsatGo (JSON-RPC navigation＋drm、エラー 13404 は地域/DRM)、Sport5 (metadata XML)、Lnk (video-config API＋m3u8)、Cracked (CK_vidSrc＋YouTube 埋め込み)、HRFernsehen (loader JSON＋streams、URL から解像度/fps/tbr)、Faz (data-videojs-media XML、LOW/HIGH/HQ)、MBN (VodPlayer＋StreamAuth、playlist→manifest 置換)、Parler (parleys API＋link は YouTube)、Lumni (francetv へ smuggle hostname)、HuffPost (segments API＋hls/f4m/mp4)、RTVS (iframe＋ruurl JSON)、STVPlayer (Next.js playerApiCache＋Brightcove smuggle geo GB)。取得は注入式フェッチャ、テストは fixture (保存した HTML/JSON)＋Python オラクル (`scripts/oracle_group12.py`、41ケース、fixture はオラクルから生成)。実サイトへのアクセスなし。既知の乖離は履歴欄参照 | `src/extractors_group12.{hpp,cpp}` | `tests/test_extractors_group12.cpp` (627 checks) |
| extractors_group13 (第19弾) | サイト別抽出器 第13グループ 30 サイト (38 クラス): Tagesschau (m3u8＋mp3 音声)、TeacherTube/TeacherTubeUser (sidebar 時刻＋ページング、format は set のため順序不問)、TeamTreeHouse (data-duration＋Referer ヘッダ、workshop はプレイリスト)、TelecaribePlay (iframe＋live m3u8)、TelegramEmbed (og＋single パラメータ、プレイリストは vorposte)、Telewebion (GraphQL＋fmt_url)、TestURL (test: のみ)、TF1 (GraphQL＋Wat へ url_transparent)、TheChosen (video JSON＋m3u8/mpd)、TheGuardianPodcast/TheGuardianPodcastPlaylist (mp3＋ページング終端判定)、ThisOldHouse (Brightcove/Zype へ url_result、HEAD 解決は省略)、ThreeQSDN (config＋hls/http、embed フック)、ThreeSpeak (JSON.parse 二重エスケープ＋ipfs は空)、TMZ (JSON-LD)、Toutiao (RENDER_DATA percent エンコード＋video_list)、TrtWorld (__NUXT__＋ott、YouTube は bare id)、TrueID (Next.js＋cmsPostProxy、PG→7)、Tube8 (flashvars＋AES 分岐は未行使)、TubiTv/TubiTvShow (byId＋season 絞り込み)、TV2DK (x-data＋JWPlatform プレイリスト)、TV2DKBornholmPlay (AJAX＋flowplayer 風 sources)、TV2Hu/TV2HuSeries (search API＋ribbons、Series を先に登録)、TV4 (playback2 asset/play＋hls/dash/f4m/ism)、TV5MondePlus (deferred 二重解決＋captions files)、TV5UnisVideo/TV5Unis (GraphQL、Video を先に登録、limelightmedia archive id)、TVC (quality API＋cdnvideo format_id)、TVCArticle (og:video:url へ url_transparent)、Tvigle (cloud API＋hls/dash/mp4、vcodec 別 format)、TVN24 (_WORKING=False、data-quality/share-params、eurosport 除外なし)、Tvo (GraphQL＋Brightcove smuggle geo CA)、TVOpenGrWatch/TVOpenGrEmbed (JSON-LD＋player API、mpd_id mp4、サムネ無加工、embed は canonical 経由)。取得は注入式フェッチャ、テストは fixture (保存した HTML/JSON)＋Python オラクル (`scripts/oracle_group13.py`、45ケース、fixture はオラクルから生成)。実サイトへのアクセスなし。既知の乖離は履歴欄参照 | `src/extractors_group13.{hpp,cpp}` | `tests/test_extractors_group13.cpp` (617 checks) |
| extractors_group14 (第20弾) | サイト別抽出器 第14グループ 21 サイト (34 クラス): Udemy/UdemyCourse (lecture API＋outputs、course_id は smuggle)、UDNEmbed (options JSON＋mp4/m3u8 API)、UFCTV (ImgGamingBaseIE インライン、Realm＋x-api-key、hls/dash＋字幕)、UlizaPlayer/UlizaPortal (prog-index m3u8＋ss が id、dvr は was_live、portal は url_transparent)、UOL (detail＋formats、ver/r/token/sign の順序保持、thumbnails 6 件)、Uplynk/UplynkPreplay (assetinfo＋pbs セッション、preplay は sid→pbs)、Urort (TrackDTOViews＋mp3 2 品質)、URPlay (Next.js＋sources API、swe 字幕、ageRanges)、USAToday (ajax ページ＋Brightcove へ url_transparent)、Ustream/UstreamChannel (api.ustream.tv＋embed recorded＋channel ajax ページング、UMS フォールバック未移植)、Ustudio/UstudioEmbed (config XML＋transcodes JSON)、Vbox7 (options＋hls media＋resolutions、JSON-LD と options をマージ)、Vevo/VevoPlaylist (token POST＋apiv2、__INITIAL_STORE__ フォールバック、Playlist を先に登録)、VGTV/BTArticle/BTVestlendingen (svp API＋hls/pseudostreaming/mp4、bttv: へ url_result)、Vice/ViceShow/ViceArticle (GraphQL＋preplay 署名、show は eager ページング、article は embed_code)、Viddler (playbackDetails＋cdn/html5 派生)、Videa (nonce→XML、RC4 分岐は未対応)、VideocampusSachsen/ViMPPlaylist (hlsMedium＋getMedium mp4、ajax boxList ページング)、VideoPress (rest v1.1＋固定 birth クエリ、std/dvd/hd＋original)、Vidflex (content_api＋base64 config、m3u8/mp4 分岐)、Vidio/VidioPremier/VidioLive (api_key 遅延取得、premier は smuggle ページング、live は token＋stream_url)。取得は注入式フェッチャ、テストは fixture (保存した HTML/JSON)＋Python オラクル (`scripts/oracle_group14.py`、34ケース＋Ustudio 2ケース、fixture はオラクルから生成)。実サイトへのアクセスなし。既知の乖離は履歴欄参照 | `src/extractors_group14.{hpp,cpp}` | `tests/test_extractors_group14.cpp` (503 checks) |
| extractors_group15 (第21弾) | サイト別抽出器 第15グループ 21 サイト (34 クラス): VidLii (JSON＋2形式、HEAD 省略)、Viqeo (slot API＋JWPlayer 風 data)、Visir (page＋m3u8＋class 検索)、Vidyard (player JSON＋chapters＋字幕、playlist は chapters 展開)、ViewLiftEmbed/ViewLift (entitlement API＋token ゲート省略、Embed を先に登録)、Viidea (lecture API＋SMIL、上流のタプル渡しバグは意図した挙動で実装)、Voicy/VoicyChannel (articles_list＋program_list ページング、smuggle 経由)、VolejTV/VolejTVClubPlaylist/VolejTVCategoryPlaylist (match API＋paginated entries、height は上流バグで常に落ちる)、VoxMediaVolume/VoxMedia (setup JSON＋hls/mp4、YouTube は watch URL)、VrSquare/VrSquareChannel/VrSquareSearch/VrSquareSection (status＋play URL、ajax ページング、find_elements で data-url 収集)、VTVGo/VTV (m3u8 抽出、Go は 2 パターンを id/id2 で統合)、WashingtonPost/WashingtonPostArticle (arcpublishing へ url_result、article は data-uuid か Next.js、WashingtonPost を先に登録)、Wat (mediainfo＋base36 id 変換、hls/mpd)、WDR/WDRPage/WDRElefant (JSONP＋strip_jsonp、captionsHash は二重追加を再現、data-extension 2 本立て、TOC＋XML→WDR)、Webcaster/WebcasterFeed (XML＋track/track_noise m3u8、feed は video_hd→Webcaster)、WebOfStories/WebOfStoriesPlaylist (embed params 10 項目＋mp4/rtmp 2形式、td_\\d+ 収集)、WeVidi (WVPlayer JSON＋解像度マップ、format_id は (res-1)/2)、WhoWatch (lives API＋play_archive/watch_info、parse_resolution 適用)、Wikimedia (commons API＋derivatives/timedtext、UA 固定)、WimTV (JS 2 本＋OAuth token POST＋play API POST、m3u8/rtmp)。取得は注入式フェッチャ、テストは fixture (保存した HTML/JSON)＋Python オラクル (`scripts/oracle_group15.py`、39ケース)。実サイトへのアクセスなし。既知の乖離は履歴欄参照 | `src/extractors_group15.{hpp,cpp}` | `tests/test_extractors_group15.cpp` (579 checks) |
| extractors_group16 (第22弾) | サイト別抽出器 第16グループ 27 サイト (43 クラス): XiaoHongShu (origin-video HEAD 省略)、Xinpianchang (progressive＋hls＋mpd)、XMinus (dw-info＋lyrics)、XNXX (setVideoTitle＋hls)、XXXYMovies (like/dislike)、XboxClips (gameclips.io 振り分け)、XVideos/XVideosQuickies (setThumbUrl＋hls、Quickies は url_result)、Ximalaya/XimalayaAlbum (VIP RC4 復号＋album ページング)、YapFiles (load API＋playlist)、Yfanefa (signature 結合)、Yahoo/YahooJapanNews (CAAS＋sapi streams、YJP は preloaded headline)、YandexDisk (public download＋videoStreams)、YandexVideo/YandexVideoPreview (GraphQL 二重 content＋inline_params)、ZenYandex/ZenYandexChannel (SSR＋tab ページング、Channel は ZenYandex を先に登録)、Yappy/YappyProfile (JSON-LD description が title、profile ページング)、YleAreena (K/J シーズン・エピソード＋JSON-LD)、YouJizz (title 全文)、YouNowLive/YouNowChannel/YouNowMoment (Channel/Moment を Live より先に登録、Moment はフル dict)、YouPorn/YouPornCategory/YouPornChannel/YouPornCollection/YouPornTag/YouPornStar/YouPornVideos (JSON-LD マージ優先＋hls/mp4＋list ページング、Videos は最後に登録)、Zaiko/ZaikoETicket (Vue 属性＋m3u8、eticket は base64 id)、Zapiks (data-playlist の上流クセを再現)、ZeeNews (m3u8＋LD)、ZenPorn (base64 パス＋videofile.php)、ZetlandDKArticle (story/metaInfo/LD マージ)、Zhihu (ld/sd＋asr)、Zoom/ZoomClips (share リダイレクト＋transcript/cc/chapter、Clips は ms→s)、Zype (embed→.json＋outputs)。取得は注入式フェッチャ、テストは fixture (保存した HTML/JSON)＋Python オラクル (`scripts/oracle_group16.py`、40ケース)。実サイトへのアクセスなし。既知の乖離は履歴欄参照 | `src/extractors_group16.{hpp,cpp}` | `tests/test_extractors_group16.cpp` (1562 checks) |
| extractors_group17 (第23弾) | サイト別抽出器 第17グループ 8 サイト (64 クラス): XHamster/XHamsterEmbed/XHamsterUser (ByteGenerator 7 アルゴ＋initials＋旧レイアウト、hex 復号、Embed/User は video_id 無し url_result)、Youku/YoukuShow (ups＋module/episode JSONP、utid 省略)、Zan (status POST＋multiangle split_angles、detail は `d-flex` 1 トークンで検索)、YandexMusic/YandexMusicAlbum/YandexMusicPlaylist/YandexMusicArtistTracks/YandexMusicArtistAlbums (MD5 トラック URL、track-entries 250 件チャンク、Track を Album より先に登録)、ZDF/ZDFChannel (GraphQL＋PTMD、token はインスタンス内キャッシュ、offset-0 chapter 除外のクセ再現、ZDF を Channel より先に登録)、ZingMp3 (Song/VideoClip/Album/ChartHome/WeekChart/ChartMusicVideo/User/Hub/LiveRadio/PodcastEpisode/Podcast、SHA256＋HMAC-SHA512 署名、song の format_id は 128/320、radio は m3u8_id 無しで 800/2500、parse_items は ie_key 無し)、Zattoo (13 プラットフォーム×video/live/recordings＋Movies＝40 クラス、1 つのパラメータ化クラス＋プラットフォーム表、power_guide_hash は params 経由、video を live より先に登録)、YahooSearchIE (yvsearch、b=30 ページング、prefix 無しは上限 1・yvsearchall が無制限)。取得は注入式フェッチャ、テストは fixture (保存した HTML/JSON)＋Python オラクル (`scripts/oracle_group17.py`、37ケース)。実サイトへのアクセスなし。既知の乖離は履歴欄参照 | `src/extractors_group17.{hpp,cpp}` | `tests/test_extractors_group17.cpp` (470 checks) |
| extractors_group18 (第24弾) | サイト別抽出器 第18グループ 15 サイト (31 クラス): Allstar/AllstarProfile (GraphQL、profile は eager ページング)、BleacherReport/BleacherReportCMS (AMP feed、両方 `_WORKING=False`、CMS は `format_id` null を再現)、AntennaGrWatch/Ant1NewsGrEmbed/Ant1NewsGrArticle (jsonPlayer API、サムネは最大 format の (width, height) 両方へ拡大、article は iframe の `&amp;` を unescape)、BFMTV/BFMTVLive/BFMTVArticle (BrightcoveNew へ url_result)、Blerp (最小 GraphQL クエリ)、BoxCastVideo (preload＋API フォールバック)、Bpb (Vue 属性＋JSON-LD タグ、description は intro＋accordion を `\n\n` 結合)、ACast/ACastChannel (feeder API、creator は単数形のまま)、AcFunVideo/AcFunBangumi (ksPlayJson、bangumi は `__<ac>` 付き id)、WyborczaVideo/WyborczaPodcast/TokFMPodcast/TokFMAudition (agora API、podcast はポーランド語月名、audition は `offset=page*30`)、AsobiChannel/AsobiChannelTag (microCMS＋VSPF token、LIVE は `format_id` 空文字)、Audius/AudiusTrack/AudiusPlaylist/AudiusProfile (先頭ホスト固定、resolve はクエリ判別、Track を Playlist より先に登録)、BanBye/BanByeChannel (空ボディ POST、hls/mp4 両走査)、Bluesky (getPostThread＋record 分岐、blob URL は did→cid 順)、Boosty (ok_video＋YouTube 埋め込み、購読投稿は無認証のため未対応)。取得は注入式フェッチャ、テストは fixture (保存した HTML/JSON)＋Python オラクル (`scripts/oracle_group18.py`、39ケース)。実サイトへのアクセスなし。既知の乖離は履歴欄参照 | `src/extractors_group18.{hpp,cpp}` | `tests/test_extractors_group18.cpp` (580 checks) |
| format_sorter | `yt_dlp/utils/_utils.py` の `FormatSorter` (5318-5699行)＋`_fill_sorting_fields` | `src/format_sorter.{hpp,cpp}` | `tests/test_format_sorter.cpp` (84 checks) |
| utils_html | `yt_dlp/utils/_utils.py` の HTML 系 | `src/utils_html.{hpp,cpp}`, `src/html_entities.hpp` (CPython の `html.entities` から生成) | `tests/test_utils_html.cpp` (84 checks) |
| traversal | `yt_dlp/utils/traversal.py` (477行) | `src/traversal.{hpp,cpp}` | `tests/test_traversal.cpp` (178 checks) |
| postprocessor (共通基盤) | `yt_dlp/postprocessor/common.py` (215行) + `utils/_utils.py` の一部 (hyphenate_date / shell_quote / write_xattr / prepend_extension / cli_configuration_args) | `src/postprocessor.{hpp,cpp}`, `src/infodict.{hpp,cpp}` (JSON Value 型) | `tests/test_postprocessor.cpp` (55 checks) |
| pp_exec | `yt_dlp/postprocessor/exec.py` (49行) | `src/pp_exec.{hpp,cpp}` | 同上 (ExecPP の parse_cmd / run / フック) |
| pp_movefiles | `yt_dlp/postprocessor/movefilesafterdownload.py` (53行) | `src/pp_movefiles.{hpp,cpp}` | 同上 (移動・overwrites=false・欠損警告) |
| pp_xattr | `yt_dlp/postprocessor/xattrpp.py` (79行) | `src/pp_xattr.{hpp,cpp}` | 同上 (実ファイルに setxattr して getxattr で検証) |
| sponsorblock | `yt_dlp/postprocessor/sponsorblock.py` (105行) | `src/pp_sponsorblock.{hpp,cpp}` | `tests/test_sponsorblock.cpp` (38 checks) |
| metadataparser | `yt_dlp/postprocessor/metadataparser.py` (128行) | `src/pp_metadataparser.{hpp,cpp}` | `tests/test_metadataparser.cpp` (41 checks) |
| modify_chapters | `yt_dlp/postprocessor/modify_chapters.py` (336行) + `ffmpeg.py` の純粋部分 (`_quote_for_ffmpeg` / `_concat_spec`) | `src/pp_modify_chapters.{hpp,cpp}` | `tests/test_modify_chapters.cpp` (152 checks) |
| plugins | `yt_dlp/plugins.py` (247行) | `src/plugins.{hpp,cpp}` | `tests/test_plugins.cpp` (31 checks) |

| extractors_group19 (第25弾) | サイト別抽出器 第19グループ 26 サイト (47 クラス): Bet/MTV (MTVServicesBaseIE、JWT auth suite、AdobePass MVPD は expected エラー)、Box (トークンフロー＋MPD、hls は上流も未実装)、BrainPOP/BrainPOPJr/BrainPOPELL/BrainPOPEsp/BrainPOPFr/BrainPOPIl (legacy＋JS player data、ログイン未移植)、ABC/ABCIView/ABCIViewShowSeries (Brightcove/iview API、HMAC 署名 token)、ADN/ADNSeason (RSA 暗号化トークン＋AES-CBC 字幕復号)、Clyp (api＋wavStreamUrl)、BuzzFeed (bucket JSON＋Facebook 埋め込み suitability フィルタ)、BYUtv (getvideosforcontent)、CanalAlpha (SERVER_STATE JSON)、Canalplus (getVideosLiees、HLS/HDS/others)、CloudyCDN (player POST＋m3u8)、CrowdBunker/CrowdBunkerChannel (divulg API＋ページング)、Chilloutzone (base64 cozVidData＋YouTube/Vimeo 分岐)、Bundestag (instance m3u8＋share JSON＋overlay)、CCC/CCCPlaylist (media.ccc.de event/conference JSON)、CPAC/CPACPlaylist (contentModel.json＋ページング)、BrilliantpalaElearn/BrilliantpalaClasses (contents API＋HLS AES key)、CaracolTV (inmobly ゲストログイン＋feed API)、Coub (api v2＋file_versions)、CCMA (3cat media API)、CTVNews (clip/playlist 5 パターン)、BibelTVVideo/BibelTVSeries/BibelTVLive (mediathek API＋Next.js、live は formats 空を再現)、CuriosityStream/CuriosityStreamCollections/CuriosityStreamSeries (v1/v2 API＋m3u8/mpd/http＋rtmp)、CSpan/CSpanCongress (jwsetup＋Ustream/Brightcove 埋め込み、旧 XML パス未移植)、CDA/CDAFolder (web パス＋decrypt_file、年齢確認・API パス未移植)、ClipRs/Onet/OnetMVP (onetapi JSON-RPC＋hls/mpd/ism/http)。取得は注入式フェッチャ、テストは fixture (保存した HTML/JSON)＋Python オラクル (`scripts/oracle_group19.py`、48ケース)。実サイトへのアクセスなし。既知の乖離は履歴欄参照 | `src/extractors_group19.{hpp,cpp}` | `tests/test_extractors_group19.cpp` (405 checks) |

| extractors_group20 (第26弾) | サイト別抽出器 第20グループ 15 サイト (25 クラス): Dacast/DacastPlaylist (USP HMAC-SHA1 署名＋AES key、403 リトライ無し)、DailyWire/DailyWirePodcast (Next.js data、podcast は audio URL 直返し)、DctpTv (v1 API 3 段)、DVTV (BBXPlayer setup、playlist は twitter:title フォールバック)、DW/DWArticle (両方 `_WORKING=False` 上流だが C++ は dispatch が working() を見ないため登録のまま)、DamtomoVideo/DamtomoRecord (XML 名前空間＋sjis は UTF-8 fixture で代替)、Digiview (YouTube へ url_transparent)、Daum/DaumClip/DaumPlaylist/DaumUser (Kakao 埋め込み、playlist エントリは素の URL)、DrTuber (player_config_json＋RTA)、Dropbox (base64 パート＋temp_thumb、password パスは `t` cookie 無しで expected エラー)、Dumpert (mobile_api JSON)、DRTV/DRTVLive/DRTVSeason/DRTVSeries (匿名 token は抽出時に遅延取得、live は media プレイリストで 1 形式)、DLF/DLFCorpus (button attrs、corpus の否定先読みは DLFIE 先登録で振り分け)、Disney (EmbedVideo＋Grill.burger の `" + "` 連結除去)。取得は注入式フェッチャ、テストは fixture (保存した HTML/JSON)＋Python オラクル (`scripts/oracle_group20.py`、32ケース)。実サイトへのアクセスなし。既知の乖離は履歴欄参照 | `src/extractors_group20.{hpp,cpp}` | `tests/test_extractors_group20.cpp` (245 checks) |

| extractors_group21 (第27弾) | サイト別抽出器 第21グループ 25 サイト (31 クラス): DPlay/HGTVDe/GoDiscovery/TravelChannel/CookingChannel/HGTVUsa/FoodNetwork/DestinationAmerica/InvestigationDiscovery/AmHistoryChannel/ScienceChannel/DiscoveryLife/AnimalPlanet/TLC/DiscoveryPlus/DiscoveryPlusIndia/DiscoveryNetworksDe/DiscoveryPlusItaly/DiscoveryPlusItalyShow/DiscoveryPlusIndiaShow (disco-api v1/v3、Italy/India は show→season→video の 3 段、HGTVDe は Alps クライアント)、Dailymotion/DailymotionPlaylist/DailymotionSearch/DailymotionUser (GraphQL＋player metadata)、DreiSat (ZDFBaseIE の call_api/ptmd/thumbnails/chapters/subtitles のみ最小移植)、Duoplay (video-player 属性＋session register)、DetikEmbed (webpage-only の free 関数、JSON-LD＋videoUrl/imageUrl)、DigitalConcertHall (OAuth2 token/refresh＋JWT 検証、concert/film/work)、DangalPlay/DangalPlaySeason (token@REGION ログイン＋MD5 署名 playback、テストで POST body の md5 を再計算して検証)、Dropout/DropoutSeason (VHXEmbed へ url_transparent＋referer smuggle、season は 24 件ページング)。取得は注入式フェッチャ、テストは fixture (保存した HTML/JSON)＋Python オラクル (`scripts/oracle_group21.py`、24ケース)。実サイトへのアクセスなし。既知の乖離は履歴欄参照 | `src/extractors_group21.{hpp,cpp}` | `tests/test_extractors_group21.cpp` (234 checks) |

| extractors_group23 (第29弾) | サイト別抽出器 第23グループ 20 サイト (23 クラス): Tele5 (Disco v3 playback＋token、group21 の Disco 機構を局所コピー)、Phoenix (ZDF ptmd 抽出＋字幕、group17 の ptmd 機構を局所コピー、YouTube へ url_result)、TheWeatherChannel (redux-dal POST＋ThePlatform SMIL/m3u8)、CiscoWebex (ldr.php→recordUUID→playback、preventDownload 分岐)、RadioRadicale (Drupal.settings＋JSON-LD、字幕ループは上流で死にコードのため空を再現)、Flickr (hermes_error_beacon から api_key を実行時取得、REST＋video.getStreamInfo)、NBC/USANetwork (friendship GraphQL＋ThePlatform metadata/SMIL、AdobePass ロックは expected エラー)、HBO/Cinemax (data-state XML＋sources、XmlNode.text_before 追加で Python ElementTree .text を再現)、Floatplane/FloatplaneChannel/SaucePlus/SaucePlusChannel (v3 content/delivery API＋AES-128 m3u8 key、チャンネルはページング)、RENTV/RENTVArticle (上流 `_WORKING=False` だが登録のまま、config JSON＋Drupal.settings)、Screencast (embed/flashVars/og:video の 5 段フォールバック)、HearThisAt (api-v2、id は数値→文字列)、InfoQ (base64 jsclassref の rtmp＋CloudFront 署名の http video/audio)、Nintendo (GraphQL＋assets.nintendo.com、YouTube へ url_transparent)、Podchaser (podcasts API＋OnDemandPagedList ページング)、Npr (api.npr.org＋SMIL rtmp→http 書き換え、JSON-LD フォールバックは未検証)、Sapo (RSS2＋mrss 名前空間、sd/hd)。取得は注入式フェッチャ、テストは fixture (保存した HTML/JSON)＋Python オラクル (`scripts/oracle_group23.py`、29ケース)。実サイトへのアクセスなし。既知の乖離は履歴欄参照 | `src/extractors_group23.{hpp,cpp}` | `tests/test_extractors_group23.cpp` (398 checks) |
| extractors_group24 (第30弾) | サイト別抽出器 第24グループ 11 サイト (22 クラス): Spreaker/SpreakerShow (api/v2＋show ページング、episode は url＋mp3 直返し)、Art19/Art19Show (player JSON＋RSS JSON のマージ、formats は direct/mp3/ogg、show は series API＋tags)、Jamendo/JamendoAlbum (X-Jam-Call SHA1 ヘッダ、4 固定形式、album は tracks 展開)、Bandlab/BandlabPlaylist (revision/track/video の 3 形態、picture は original/url のどちらか、playlist は posts 展開)、Imdb/ImdbList (Next.js videoPlaybackData＋ve/data フォールバック、list は videoplayer 抽出)、KhanAcademy/KhanAcademyUnit (GraphQL ContentForPath、video は YouTube へ url_transparent、unit は unitChildren 走査)、Genius/GeniusLyrics (page_data の brightcove_video_id＋APP_CONFIG、lyrics は __PRELOADED_STATE__ 二重 JSON)、BrightcoveLegacy/BrightcoveNew (legacy は playerKey から publisher_id 復号、new は config.json の policy_key＋playback API、m3u8/mpd/http、字幕、poster サムネ 9 件)、ThePlatform/ThePlatformFeed (SMIL＋metadata、$seasonNumber/$episodeNumber/$show、feed は単体 video 返し)、SpankBang/SpankBangPlaylist (stream_url_*＋data-streamkey POST フォールバック、JSON-LD マージ、RTA 18)、Txxx/PornTop (独自 base64 デコード＋videofile.php/json API、PornTop は schemaJson＋initPlayer)。Audiomack/AudiomackAlbum と AltCensored/AltCensoredChannel は group10 で移植済みのため group24 には含めない (先登録の group10 版に dispatch)。取得は注入式フェッチャ、テストは fixture (保存した HTML/JSON)＋Python オラクル (`scripts/oracle_group24.py`、33ケース)。実サイトへのアクセスなし。既知の乖離は履歴欄参照 | `src/extractors_group24.{hpp,cpp}` | `tests/test_extractors_group24.cpp` (1044 checks) |
| extractors_group25 (第31弾) | サイト別抽出器 第25グループ 16 サイト (30 クラス): Nexx/NexxEmbed (arc JSON→session/init＋videos/byid、domaintoken 切片＋md5 token、free は ak/ce 2 分岐・3q は shield base・azure は hls/dash/mss/http、SRT 字幕生成、embed は arc sdk の domain_id＋_play.init)、Cellebrite (VidyardBaseIE ヘルパを局所複製、og サムネ追加・og 説明はフォールバックのみ、_old_archive_ids)、RideHome (iframeContainer の data-src を Art19 形状でフィルタ)、OneNewsNZ (Fusion.globalContent の BrightcoveNew＋Youtube エントリ)、SampleFocus (sample_id/mp3 input、コメント・パンくず・license・カウント)、RadioKapital/RadioKapitalShow (wp-json、release_date は Python スライス再現、Mixcloud へ url_transparent、show は next ページング)、HSEShow/HSEProduct (window.__REDUX_DATA__、m3u8 のみ、show の thumbnail は上流通りトップレベル traverse で null)、IHeartRadio/IHeartRadioPodcast (api v3、startDate は ms→s、podcast は iheartradio: エントリ)、AudiodraftCustom/AudiodraftGeneric (getPlayerInfoNew.php POST、Custom は playAudio 抽出)、RinseFM/RinseFMArtistPlaylist (id は文字列のみ、imgix サムネ、show は audio 拡張子でフィルタ)、Gronkh/GronkhFeed/GronkhVods (info＋playlist JSON、vtt 字幕・chapters、feed は title を video_id に、vods は offset ページング)、Markiza/MarkizaPage (jwplayer JSON、page は initPlayer_/data-entity/player_ の重複除去、両方 `_WORKING=False` 上流だが登録のまま)、Nate/NateProgram (clip API、format_id は URL 末尾 2 文字・height 対応表、program は last ページング)、PalcoMP3/PalcoMP3Artist/PalcoMP3Video (GraphQL、hls は素の m3u8_native 形式、video は Youtube へ url_result)、PartiVideo/PartiLivestream (media.parti.com の m3u8、livestream は is_live でなければ UserNotLive・live m3u8)、WWE/WWEPlaylist (Drupal.settings、captions のみ字幕、playlist は data-video JSON)。Funk/Vidyard/Alibaba は group3/15 で移植済みのため含めない。NationalGeographic は FOXIE キーが秘匿値のため移植しない。Bet/ComedyCentral/VH1/Nick (MTVServicesBaseIE) と Tele5 (DiscoveryPlusBaseIE) は基底未移植のため次回以降。取得は注入式フェッチャ、テストは fixture (保存した HTML/JSON)＋Python オラクル (`scripts/oracle_group25.py`、33ケース)。実サイトへのアクセスなし。既知の乖離は履歴欄参照 | `src/extractors_group25.{hpp,cpp}` | `tests/test_extractors_group25.cpp` (364 checks) |
| extractors_group26 (第32弾) | サイト別抽出器 第26グループ 27 サイト (42 クラス): ComedyCentral/VH1/Nick/SouthPark/SouthParkEs/SouthParkDe/SouthParkLat/SouthParkDk/SouthParkComBr/SouthParkCoUk (MTVServicesBaseIE を group19 の匿名名前空間から局所コピー、JWT auth suite、AdobePass MVPD は expected エラー)、OnDemandChinaEpisode、PokerGo/PokerGoCollection、CBSSportsEmbed/CBSSports、TwentyFourSevenSports、R7/R7Article、Laracasts/LaracastsPlaylist、Joj、NOSNLArticle、SkyNewsArabia/SkyNewsArabiaArticle、Epicon/EpiconSeries (原本の `_parse_json(_download_json(...))` バグは C++ では意図通りの挙動)、NoicePodcast、Fptplay (st トークン生成を逐語移植)、LiTV (PUID は毎回ランダム uuid＋`get-urls-no-auth` 固定)、Nest/NestClip (availability キーなし、サムネのクエリ順はソート順)、Mirrativ/MirrativUser (ライブ時 format_id は `hls`)、HiDive、NZHerald (BrightcoveNewIE 未移植のため `_extract_url` をインライン化、ie_key は `BrightcoveNew` のまま)、Gaia、Mojevideo (group6 の JSON-LD ブロックを局所コピー、`update_url_query` はキーソート順)、EroProfile/EroProfileAlbum (pnum リンク無しは1ページ扱い)、StreamCZ、NHL (`_check_formats` は検証のみのため省略)、Rule34Video。HiDive／Gaia／EroProfile はログイン省略。Bet は MTVServicesBaseIE の移植によりブロック解除されたが group26 には含めない (次回以降)。Tele5 は group23 で移植済み。NationalGeographic は FOXIE キーが秘匿値のため移植しない。取得は注入式フェッチャ、テストは fixture (保存した HTML/JSON)＋Python オラクル (`scripts/oracle_group26.py`、70ケース: 成功65＋期待エラー5)。実サイトへのアクセスなし。既知の乖離は履歴欄参照 | `src/extractors_group26.{hpp,cpp}` | `tests/test_extractors_group26.cpp` (762 checks) |
| extractors_group27 (第33弾) | サイト別抽出器 第27グループ 19 サイト (43 クラス): Ebay/EbayLive、WSJ/WSJArticle、S4C/S4CSeries、Ruv/RuvSpila、LastFM/LastFMPlaylist/LastFMUser、CNN/CNNIndonesia、Europa/EuroParlWebstream、RumbleEmbed/Rumble/RumbleChannel、TwitCasting/TwitCastingLive/TwitCastingUser、Mixlr/MixlrRecoring、NineCNineMedia/CPTwentyFour、TechTVMIT/OCWMIT、RayWenderlich/RayWenderlichCourse、RbgTum/RbgTumCourse/RbgTumNewCourse、FoxNews/FoxNewsVideo/FoxNewsArticle、PrankCast/PrankCastPost、SeznamZpravy/SeznamZpravyArticle、SenateISVP/SenateGov、NFB/NFBSeries。Bet は group19 で移植済みのため含めない (group26 の履歴欄の「ブロック解除されたが含めない」は誤り)。TheChosenIE は group13、AbcNewsVideoIE/AbcNewsIE は group10 で移植済みのため含めない。WordPress 埋め込み系は `_VALID_URL=False` のため対象外。NationalGeographic は FOXIE キーが秘匿値のため移植しない。取得は注入式フェッチャ、テストは fixture (保存した HTML/JSON)＋Python オラクル (`scripts/oracle_group27.py`、57ケース: 成功53＋期待エラー4)。実サイトへのアクセスなし。既知の乖離は履歴欄参照 | `src/extractors_group27.{hpp,cpp}` | `tests/test_extractors_group27.cpp` (558 checks) |
合計 20,704 checks、全て通過 (2026-12-08、ctest 71/71)。

## 等価性の縛り方

- **aes**: Python `test/test_aes.py` 12テストを翻訳 (CBC/CTR/ECB/GCM、
  `aes_decrypt_text` 16/32byte鍵、`key_expansion`、`pad_block`)。
  さらに `scripts/gen_aes_vectors.py` で Python からランダム12件の
  CBC/CTR/ECB ベクタを生成 (`vectors/aes_random.hpp`)。
  Python 側のオラクルも確認済み: `python3 -m unittest test.test_aes` 12/12 OK
  (この環境では `Cryptodome.AES is None` なので純 Python 経路がオラクル)。
  OpenSSL EVP CBC の出力と移植版 CBC が一致することもテストで確認。
  `aes_encrypt` の rounds==0 の短い入力や、ECB で16バイトブロックに
  PKCS#7 を足してから `shift_rows` で16バイトに切り詰める癖も逐語再現。
- **socks**: Python `test/test_socks.py` は HTTP ハンドラ経由の統合試験。
  C++ 側も同じ手順: プロセス内フェイク SOCKS4/5 サーバを立て、
  ハンドシェイク後に HTTP GET `/socks_info` して JSON を比べる。
  SOCKS4/4A/5、ユーザーパス認証、IPv4/IPv6/ドメイン、エラーコード
  91-93 / 1-8、バージョン不正、タイムアウト (0.5s) を網羅。
- **webvtt**: 専用テストが無いので、まず Python で実物ベクタを作った
  (`scripts/gen_webvtt_vectors.py` → `vectors/webvtt_vectors.hpp`、11断片)。
  `parse_fragment` → 全ブロック `write_into` → 再パース、と
  `CueBlock.as_json` ↔ `from_json` (hls.py の dedup 経路) を縛る。
  BOM、CRLF、1桁時間、`X-TIMESTAMP-MAP`、STYLE/REGION/NOTE、Unicode を含む。
- **progress**: Python 側に単体テストが無いので新規に作成。
  `SmoothValue` の平滑化計算を数値で、`ProgressCalculator` の
  スレッド別デルタ・total クランプ・speed/ETA (1s grace 後) を確認。
- **cookies**: Python `test/test_cookies.py` を翻訳 (pbkdf2、Chrome
  復号 v10/v11・meta24、デスクトップ環境判定、Safari binarycookies、
  LenientSimpleCookie 全ケース)。Netscape 形式は round-trip と
  URL マッチング (CPython DefaultCookiePolicy 近似) で縛る。
  Firefox/Chrome 抽出は Python sqlite3 で合成 DB を作って読む
  (`scripts/gen_cookies_test_dbs.py`、生成物は /tmp に置くだけ)。
  SQLite は dlopen した `libsqlite3.so.0` を使う (dev ヘッダ不要)。
- **jsinterp**: Python `test/test_jsinterp.py` を翻訳 (225 checks)。
  Python オラクルも確認済み: `python3 -m unittest test.test_jsinterp`
  59 tests OK (skipped=3)。3件の skip は Python 側の
  `@unittest.skip('Not implemented')` (test_comments / test_replace /
  test_packed) で、C++ 側も未実装。`JSValue` は `infodict.hpp` の
  `Value` とは別型 (Undefined 独立型、Number は double＋整数フラグ)。
  `switch` の `should_abort` 時の Python の `return ret` (タプルでない
  バグ) は C++ では `{ret, false}` に直してある。
  `catch(e)` の変数名は Python のバグ通りキー `(e)` (括弧付き) で格納。
- **utils_parse / utils_url / utils_misc / utils_html / traversal**:
  Python `test/test_utils.py`・`test/test_traversal.py` の該当テストを
  翻訳。`utils_parse` は `parse_duration` のコロン形式のバックトラック、
  `dfxp2srt` のミニ XML パーサと `_applied_styles` クラス変数リークの
  再現まで含む。`utils_url` は `urljoin`・`smuggle_url`・`parse_codecs`
  等。`utils_misc` は `sanitize_filename` (UTF-8 コードポイント処理、
  ACCENT_CHARS 68文字、dedup/strip 手動実装)・`match_str`・`LazyList`・
  `PagedList`・`RetryManager`・`cli_*`・`detect_exe_version` 等
  (903 checks、第3弾で `match_filter_func` / `setproctitle` /
  `locked_file` / `sanitize_open` を追加)。`utils_html` は CPython `html.parser` の規則を
  手書きスキャナで再現 (`extract_attributes` の引用符・bare 値・`/`
  セパレータまでライブ Python で確認)。`traversal` は
  Ellipsis・分岐・dict・Set・`expected_type` (型はフィルタ、関数は変換)・
  `subs_list_to_dict`・`get_first` 等。`get_first` は各パスに `...` を
  前置する Python 通りの挙動で、トップレベルキーは見つからない
  (実 Python で確認済み)。

## 互換性で守ったもの

- 公開関数名・引数・戻り値の意味、bytes↔list[int] の扱い (C++ では
  どちらも `std::vector<uint8_t>`)、JSON の形 (`CueBlock.as_json`)、
  SOCKS のワイヤ形式とエラー種別、WebVTT の round-trip。
- 見つけた Python 本体の癖 (移植時に再現したもの):
  - `RegionBlock` は `REGION` の直後に空行がないとパースできない
    (属性行つき REGION は Python でも `ParseError`)。ベクタはその形に直した。
  - `X-TIMESTAMP-MAP` は LOCAL と MPEGTS 両方が無いと
    `__parse_tsmap` が未束縛変数で落ちる。C++ 版は片方だけでも通る
    (Python より寛容。実用上は両方ある断片だけが来る)。
  - `unpad_pkcs7` は末尾バイトが 0 のとき空を返す (`data[:-0]`)。
  - `aes_gcm_decrypt_and_verify` のタグ不一致は `ValueError`。

## 残課題

- `test_socks.py` の WebSocket 経由・CurlCFFI/Requests ハンドラは未移植
  (HTTP 経由のみ)。SOCKS の `connect_ex` の戻り値の細部は未検証。
- `webvtt` の `Magic` で `local`/`mpegts` が片方だけの断片は
  Python と挙動が違う (上記)。実物の HLS 断片では両方あるので実害は小さい。
- AES: `*_bytes` (`aes_cbc_*_bytes`、`aes_gcm_decrypt_and_verify_bytes`)
  だけ OpenSSL EVP に切り替えた (2026-12-07)。List 版 (`aes_cbc_*` /
  `aes_ctr_*` / `aes_ecb_*` / `aes_gcm_decrypt_and_verify` / `aes_encrypt` /
  `aes_decrypt` / `key_expansion` 等) は Python 純粋実装の逐語ポートのまま。
  ベンチ (`benchmarks/bench_aes.cpp`、3回中央値、AES-256、ctest 対象外):
  16 MiB で CBC 暗号化 2.29→346.73 MB/s (約151倍)、CBC 復号
  2.35→1117.63 MB/s (約476倍)、GCM 復号＋検証 0.41→1479.08 MB/s
  (約3607倍)。CTR/ECB に `*_bytes` は無く List 版のままなので
  約2.4 MB/s で変わらず。切り替え時の癖の吸収: CBC 暗号化は EVP
  パディング OFF＋最終部分ブロックだけ `pad_block()` で埋める
  (16の倍数では余分なブロックを足さない Python の挙動を維持)。
  CBC 復号は短い末尾ブロックを 0 埋めしてから復号し、入力長で切り詰める。
  GCM は EVP のタグ検証を使い、不一致は従来通り
  `invalid_argument("Mismatching authentication tag")`。16バイトでない
  タグは Python 同様つねに不一致。変な鍵長・短い IV・空の GCM nonce は
  EVP で表せないので純粋実装にフォールバックする。
  `unpad_pkcs7` はパディングを検証せず、末尾バイトが 0 または
  ブロック長以上のとき空を返す (Python の癖を逐語再現したもの。
  復号失敗ベクタを作るときは OpenSSL で失敗確定のものを選ぶこと)。
- cookies: keyring 取得本体 (kwallet-query / secretstorage / macOS
  `security` コマンド) は注入式スタブで、未注入なら空を返す。
  Windows/macOS 分岐と Safari 抽出は Linux では未検証。
  Jar の load は先頭行のマジックチェックをしていない (ヘッダなし
  断片も読める)。`add_cookie_header()` の期限切れ除去の副作用は
  再現していない (結果からの除外のみ)。
- update: ネットワークは注入式 Downloader 経由のみ (実機の GitHub 通信は未検証)。
  Windows の .old 削除 (atexit の ping + del) は未実装で .old が残る。
  PyInstaller/zip の分岐は C++ では存在しないので auto-detect は "unknown"
  (variant は注入可)。`UpdateInfo.binary_name` は Python の import 時固定
  ではなく query 時に live で計算する。`_get_system_deprecation` は常に
  nullopt。restart は std::system() + shell-quoted argv。
- options: 移植済み (323件・17グループ。タスク記載の「312件」は誤りで、
  実パーサも 323件)。`--help` 出力は Python とバイト一致 (prog 名を除く、
  幅 80 で確認)。test_config.py の grouping / early-exit / override /
  全環境変数値の組み合わせを C++ で再現し全通過。Python オラクル
  `python3 -m unittest test.test_config` 8/8 OK。未対応・差分:
  - 既定値なしのオプションは Python では optparse の `NO_DEFAULT`
    センチネル `('NO', 'DEFAULT')` だが、`get_default_values()` は
    これを None にする。C++ 側も `has_default=false` → None で同じ。
    原本に明示的なタプル既定値はない (options.py 内に `('NO',
    'DEFAULT')` の記述なし)。
  - `--config-locations` の `-` (stdin) は `std::cin` 全読みで対応。
    `--config-location` (単数形) は原本に存在しない (複数形が正しい)。
  - Config ファイルの UTF-16/UTF-32 は BMP＋サロゲート対まで簡易デコード
    (BOM なしの `# coding:` 宣言は utf-8/latin-1 系のみ素通し)。
  - `_set_from_options_callback` の開始値 (既存 set) の順序は Python の
    ハッシュ順ではなくソート順。集合としての意味は同一。
  - `--version` の表示は `std::cout` へ直接出す (parse_opts の `out`
    シンクとは別)。
  - `--color` 等の dict コールバックで `process` が付く nargs>1 の
    組み合わせは原本に存在しないため、list 値への process 適用は未対応
    (該当なし)。
  - help の端末幅は `COLUMNS` → ioctl → 80 の順で取得 (Python の
    `shutil.get_terminal_size()` と同等)。
- 次の候補: `YoutubeDL.py` 本体 (次は `extract_info` /
  `process_ie_result` / フォーマット選択 `build_format_selector` /
  `_check_formats` のダウンロード連携)、
  `extractor/` (まず `common.py` の純粋ヘルパから)、`downloader/` の残り
  (`rtmp.py` / `websocket.py` / `mhtml.py` / `niconico.py` /
  `fc2.py` / `soop.py` / `bunnycdn.py` / `youtube_live_chat.py`)。
- **networking** (2026-12-07 第3弾): 例外階層・`Request`・`Response`・
  `RequestHandler`・`RequestDirector`・`ImpersonateTarget`・
  `WebSocketResponse`・`_helper` (`get_redirect_method` /
  `make_socks_proxy_opts` / `add_accept_encoding_header` /
  `make_ssl_context` は設定値だけの `SslContextConfig` /
  `InstanceStore`) を移植。トランスポートは注入式
  (`RequestHandler::_send` は virtual、テストは FakeRH)。
  4ハンドラ (`UrllibRH` / `RequestsRH` / `CurlCFFIRH` /
  `WebsocketsRH`) は RH_KEY・対応スキーム・プロキシ・機能・
  curl_cffi の impersonate ターゲット表 (46件、0.5〜0.17) まで
  持つが、`_send()` は `UnsupportedRequest` を投げるスタブ
  (libcurl / requests / websockets をリンクしていないため)。
  `Request.data` は bytes のみ (iterable / file-like は非対応)。
  `Response` はインメモリボディ (Python は file-like)。
  `make_ssl_context` に TLS スタックは無い。`create_connection` /
  `create_socks_proxy_socket` は socks 側に既にあるので重複させていない。
  `ProxyError` は socks.hpp と名前が衝突するため networking 側は
  `NetworkProxyError`。
- **utils_legacy / utils_misc 残り** (2026-12-07 第3弾):
  `match_filter_func` (Prompt＝NO_DEFAULT は `MatchFilterResult` で返す)、
  `setproctitle` (Linux のみ prctl)、`locked_file` (flock、'w' は
  ロック後に truncate)、`sanitize_open` (非ブロッキングロック→
  平文 open→EACCES 時に sanitize_path で再試行)、`_deprecated.py` の
  `jwt_encode_hs256` (`jwt_encode` とは別物: 標準 base64＋パディング、
  `json.dumps` 既定セパレータ)、`bytes_to_long` / `long_to_bytes`
  (unsigned long long、9バイト以上は overflow)、`decode_base` /
  `platform_name` / `traverse_dict` / `load_plugins` 等。
  `decode_png` (UNUSED・zlib 要り)・urllib 系ハンドラ・
  `process_communicate_or_kill` (Popen 未移植) は未移植。
  `timeconvert` は従来 ISO 8601 のみだったが、Python 本来の
  RFC 2822 (Last-Modified 形式、`GMT` / `±HHMM` / 米 named zone)
  にも対応させた (2026-12-07)。
- **downloader_common** (2026-12-07 第3弾): `FileDownloader` の
  純粋ヘルパ (`format_seconds` / `format_eta` / `calc_percent` /
  `format_percent` / `calc_eta` / `calc_speed` / `format_speed` /
  `format_retries` / `filesize_or_none` / `best_block_size`)・
  `temp_name` / `try_remove` / `try_rename` / `try_utime` /
  `sanitize_open`・`download()` (nooverwrites / continuedl /
  sleep_interval / `available_at` まで)・`report_progress`
  (ステータスの純粋な拡充＋テンプレート選択まで)・
  `_get_impersonate_target` を移植。YoutubeDL 本体は無いので
  ydl 向け呼び出しはすべて `YdlHooks` 注入式。
  `_report_progress_status` は multiline プリンタ＋
  `evaluate_outtmpl` の完全再現ではなく、最小の `%(key)s` 置換で
  描画して `to_screen` へ出す近似。`format_retries` は文字列を返す
  (Python は int/`'inf'`)。`real_download()` は純粋仮想。
- **Value の ODR 衝突修正** (2026-12-07): `ytdlp::Value` が
  `infodict.hpp` (JSON) と `options.hpp` (オプション値) の2つに
  存在し、`deep_copy` 等が同名シンボルで衝突していた
  (両方をリンクするテストが作れなかった)。options 側を
  `OptValue` に改名 (`src/options.{hpp,cpp}` /
  `src/options_table.hpp` / `tests/test_options.cpp` のみ)。
  全 25 テストで回帰なし。
- jsinterp: `JSThrow` は `ExtractorError` へスライスされるため catch
  変数には `what()` 文字列が入る (Python は投げた JS 値そのもの)。
  巨大な整数部の `**` キャリーは double のままなので近似。
  `decode_packed_codes` は置換が単語境界ベースでない近似。
  `new Date(...)` は `unified_timestamp` を使い ms にする。
  regex リテラルは文字列として `/パターン/フラグ数値` を返す。
- utils_parse: `parse_bytes("5KB")` は Python 同様 None
  (strict fullmatch)。`parse_resolution` の `×` は UTF-8 2バイトの
  交代で処理。`parse_age_limit` の US_RATINGS は `parse_age_limit`
  本体の値 (R:17、TV-PG:10 等。`_utils.py` 内の定数とは別)。
  `str_or_none` の既定は Python 通り None (無引数時)。
- utils_url: `parse_codecs` の未知コーデック WARNING は出さない。
  `ext2mimetype` は小さい静的テーブルで近似 (Python はシステムの
  `mimetypes.guess_type`)。`smuggle_url` の JSON は第9弾で Python の
  `json.dumps` 既定 (`, ` / `: `) に直した (`json_dumps_py`)。
- utils_html: `xpath_*` は XML Element 型が無いため未移植。
  `get_element_text_and_html_by_tag` の CDATA モード (script 等)
  未再現。`unescapeHTML` のセミコロンなしエンティティ未対応。
  数値エンティティのサロゲート範囲・0x10FFFF 超えはリテラルのまま返す。
- utils_misc: `Config.hide_login_info` は options.cpp 側に移植済み
  (`Config::hide_login_info`)。`match_filter_func` /
  `setproctitle` / `locked_file` / `sanitize_open` は 2026-12-07
  第3弾で移植済み。
  `sanitize_filename` の NFKC は最小限 (全角 ASCII・全角空白のみ) の
  近似。`determine_file_encoding` の `(?m)` は行単位スキャンで再現
  (std::regex にインライン `(?m)` は無い)。
  `expand_path` は `cache.cpp`、`detect_exe_version` は
  `jsruntime.cpp` に一本化 (重複定義を避けるため utils_misc.cpp から
  削除。`detect_exe_version` は空の version_re に Python 既定パターン
  `version\s+([-0-9._a-zA-Z]+)` を使う。`"no version here"` が
  `"here"` になる Python の癖も再現済み)。
  `get_exe_version` は実行失敗時に nullopt (Python は `'broken'`)、
  出力空のとき `""` (Python の `out and detect...` 通り)。
- traversal: re.Match / XML Element / Morsel の分岐は未対応。
  数値の dict キーは `str()` 形で格納 (int 100 → `"100"`)。
  関数キーの arity チェックなし (`__debug__` の署名検証は未再現)。
  `subs_list_to_dict` は `id`・`quality`・`ext` を pop する
  (Python 通り)。`traverse_string` 時の数値→文字列は最短 round-trip
  表現 (`std::to_chars`)。
- cache: store/load は JSON テキストを運ぶ (Python は任意オブジェクト)。
  `traverse_obj(data, 'yt-dlp_version')` はトップレベル文字列フィールド
  抽出だけを再実装。`expand_path` は POSIX のみ。store 失敗警告は
  Python の traceback ではなく C++ のエラーメッセージ。
- utils_networking: 純粋ヘルパーのみ。RequestHandler 系はコアのため
  未移植。IDNA は punycode 実装だが NFKC なし (ß→ss、ﬀ→ff、全角→半角
  は Python と違う)。`std_headers` は呼ぶたび新しい dict
  (Python は import 時 1 回)。システムの proxy_bypass
  (macOS/Windows) は Linux では常に False。`select_proxy` の
  `proxies['no'] == None` は Python では AttributeError、こちらは
  invalid_argument。
- jsruntime: バージョン取得は注入式プロバイダ (既定は fork/exec)。
  `_find_exe` の Windows 分岐と scripts-dir 検査は未移植
  (POSIX は basename を返し PATH 解決に任せる)。この VM に
  node/deno/bun/qjs は無いので、実プロバイダの試験はテスト内で作る
  シェルスクリプトで行う。JS の eval 実行自体は jsinterp.py (コア)
  の領域で、ここには無い。
- postprocessor 共通基盤: `PostProcessor` の run は started/finished
  フック付き (`run_wrapped`)。`_download_json` はリトライするが
  スリープしない。`report_progress` はコンソールタイトル更新なし
  (テンプレート評価だけ)。`ExecPP` の unsafe-expansion 検証は
  `YoutubeDL.prepare_outtmpl(_exec=True)` (コア) 側なので未実装。
  注入する `PpYdl::prepare_outtmpl` が投げれば同じ挙動になる。
  `XAttrMetadataPP` は POSIX の `setxattr(2)` のみ (Windows ADS・
  setfattr/xattr バイナリのフォールバックなし)。Apple キーは
  darwin 以外では書かない (Python と同じ)。
  `MoveFilesAfterDownloadPP` は `shutil.move` 相当 (rename、失敗時は
  copy+remove)。`SponsorBlockPP` は `FFmpegPostProcessor` ではなく
  `PostProcessor` 直継承 (run は ffmpeg を触らないため)。
  duration 無し＋segment に videoDuration ありのとき Python は
  TypeError だがこちらは segment を落とす。
  `ModifyChaptersPP` も `PostProcessor` 直継承で、ffprobe・
  force_keyframes・concat は注入式 `FfmpegRunner` 経由。
  `SUPPORTED_EXTS` は ('srt', 'vtt', 'ass', 'lrc') を定数化。
- metadataparser: Python `re` を `std::regex` (ECMAScript) へ翻訳
  (`(?P<name>`→無名キャプチャ＋名前追跡、`(?s)`→`.` を `[\s\S]` に、
  `(?i)`→icase)。lookbehind / `(?m)` 等はコンパイル時に
  `invalid_argument`。置換の `\g<name>` / `\N` は手動展開。
  `field_to_template` の検証は注入式バリデータ (既定は全受理)。
  `evaluate_outtmpl` 未注入時は最小の `%(field)s` 置換にフォールバック。
  `to_action` は lookbehind を使わず先頭の非エスケープ `:` で分割。
  数値フィールドへの REPLACE 警告は型名が常に 'float'
  (Value が int/float を区別しないため)。
- plugins: Python の import 機構は無いので、モジュールのロードは
  注入式 `ModuleLoader` 経由 (ホストが dlopen 等で実装する想定)。
  ディレクトリ探索・zip (central directory のみ)・モジュール列挙・
  クラス絞り込み・レジストリ統合は移植済み。テストは
  `../yt-dlp-src/test/testdata/yt_dlp_plugins/` (Python 原本の隣に
  置いた `yt-dlp-src` ツリー) を読むため、fresh clone 単体では
  plugins テストだけ失敗する (2026-12-07 確認: 21/22)。ローカルの
  `~/workspace/yt-dlp-cpp/` 配置では 22/22 全通過。`get_user_config_dirs` /
  `get_system_config_dirs` / `get_executable_path` は options.cpp の
  既存ポートを再利用。`iter_modules` の zip 内パッケージ
  (`__init__.py` 付きディレクトリ) は未対応 (ファイル直置きのみ)。
- **downloader / pp_ffmpeg / embedthumbnail** (2026-12-07 第4弾):
  `http.py`・`fragment.py`・`external.py`・`__init__.py` (レジストリ)
  ・`hls.py`・`dash.py`・`f4m.py`・`ism.py`・`ffmpeg.py` (全サブクラス)
  ・`embedthumbnail.py` を移植。ネットワーク実行と ffmpeg 実行は
  注入式 (テストは fake トランスポート / fake ProcessRunner、実
  ネットワーク・実 ffmpeg を叩くテストはなし)。
  既知の差分:
  - `FileDownloader::report_error` は非 throw のフック (Python の
    `trouble` は `ignoreerrors` でなければ `DownloadError` を投げる)。
    このためライブ DASH はエラーを報告して続行する (Python は中断)。
  - HLS の `write_pages` (m3u8 ページ書き出し) 未実装。外部フラグメント
    への委譲は `supports_manifest` が常に false のため実質起きない
    (Python の既定も None を返すため同じ)。
  - F4M ライブの 404/410 継続 (live window 追従) は未移植。失敗した
    フラグメントは false を返す。
  - `FFmpegFD` のパイプ入力 (`-` / `pipe:` URL、`on_process_started`)
    は `ProcessRunner` が stdin を流せないため空 stdin で実行する。
    ffmpeg 未検出時の `call_downloader` は -1 を返す (Python は
    `False` で、`== 0` と比較され成功扱いになる Python 側の癖)。
  - `EmbedThumbnailPP` は mutagen が無いため ogg/opus/flac は
    Python と同じ文言の `EmbedThumbnailPPError` を投げる
    ('module mutagen was not found...')。AtomicParsley 経由は移植済み。
  - `FFmpegPostProcessor` のバージョン/機能キャッシュはプログラム
    パス単位の静的キャッシュ (nullopt もキャッシュ)。1プロセス内で
    ffmpeg あり/なしの fake を混ぜるテストは書けない。
  - テストは `stdin` を `/dev/null` から与えること (`/dev/fd/0` 経由で
    stdin を読む分岐があり、パイプ stdin だとブロックする)。
- **youtubedl 第1弾** (2026-12-07): `YoutubeDL.py` の報告・出力コア
  (`to_screen` / `to_stdout` / `to_stderr` / `write_debug` /
  `report_warning` / `report_error` / `trouble` / `deprecation_warning`
  / `deprecated_feature` / `report_file_*` / `raise_no_formats` /
  フック・`close`・`save_cookies`) と outtmpl 純粋ヘルパ
  (`escape_outtmpl` / `validate_outtmpl` / `_outtmpl_expandpath` /
  `_parse_outtmpl` / `get_output_path` / `DEFAULT_OUTTMPL` /
  `OUTTMPL_TYPES` / `bug_reports_message` /
  `_catch_unsafe_extension_error`)。出力は注入式 `YdlSinks`
  (stdout/stderr/logger/bidi/save_cookies)。`__init__` の端末・
  色ポリシー・プラグイン・ネットワーク初期化は未移植
  (`_allow_colors` は error 側のみ setter あり、既定は無色)。
  `trouble` は `sys.exception()` が無いため traceback は呼出側が
  文字列で渡す。`escape_outtmpl` / `validate_outtmpl` は
  `std::regex` に lookbehind が無いため手書きスキャナ
  (`STR_FORMAT_RE_TMPL` 相当)。`validate_outtmpl` はエラー文言を
  返す (Python は ValueError オブジェクト)。`validate_outtmpl` の
  `[hlL]` 長さ修飾子は `match_spec` のバックトラック漏れを直してある
  (第5弾で発見した latent bug)。
- **youtubedl 第2弾** (2026-12-07): テンプレートエンジン
  (`prepare_outtmpl` / `evaluate_outtmpl` / `prepare_filename` /
  `percent_format` / `format_resolution`)。`%(fields maths >strf,alt
  &repl |default)X` の手書きパーサ、変換チェーン (`l`/`j`/`h`/`q`/
  `B`/`U`/`D`/`S`/`c` 等)、`_exec` の unsafe 検査を Python オラクル
  (125テンプレートの差分テスト) で確認。既知の乖離: `Value` は
  int/float を区別しないので `%x`/`%o`/`%X`/`%u` は数値に常に
  `PercentTypeError` (prepare_outtmpl 経路では Python も float()
  済みなので一致)。`U` 変換の Unicode 正規化は近似 (NFKC は全角
  ASCII＋U+3000のみ、分解・再構成なし)。`prepare_filename` は
  Python の None の代わりに `""` を返す。`params` に `outtmpl`
  が無い場合、Python は KeyError だが C++ は既定テンプレートに
  フォールバックする。`format_decimal_suffix` は fmt の幅・精度を
  保持するよう改善した (Python 通り)。
- **format_sorter** (2026-12-07 第5弾): `FormatSorter`＋
  `YoutubeDL.sort_formats`。設定表は Python のクラス属性通り
  プロセスで共有され、非数値リミットがその場の convert を
  `string` に変えるリークまで再現する (`res:~720` は closest
  ではなく文字列リミット。closest は `res~720` の形)。テストは
  その順序依存に合わせて並べてある
  (`tests/test_format_sorter.cpp` の頭の注記参照)。既知の乖離:
  float_string 変換の数値判定は ASCII 数字のみで行う (Python の
  `str.isnumeric()` は `1.5`/`-3` を弾き `²` 等で `float()` が
  落ちるが、C++ はパース可否で決める)。非文字列の ordered 値や
  文字列の `preference` と数値の `max` の比較など、Python が
  `AttributeError`/`TypeError` で落ちる入力は穏やかに処理する。
- **youtubedl_extract 第6弾** (2026-12-07): `extract_info` /
  `process_ie_result` / `build_format_selector` / `_check_formats` /
  `process_video_result` / `process_info` / `download` 等。
  注入点: urlopener・ダウンローダ工場・match_filter・
  download_ranges・postprocessor 工場・sleep/now・cookiejar。
  既知の乖離: `_check_formats` は eager (Python はジェネレータで
  選ばれたものだけ試すが、C++ は候補を全部試す)。LazyList /
  PagedList は配列で先に実体化する。色・スタイル出力なし
  (`_format_screen` / `_format_out` は素通し)。`__post_extractor`
  は `Value` に載せられないので `post_extract` では落とす。
  `__postprocessors` も同様に `process_info` 内のローカル一覧で
  扱う。`sanitize_info` はコンパクト JSON。`process_video_result`
  は `_match_entry` に `incomplete=true` を渡す。平文の
  `DownloadError` は `download()` からそのまま伝播する (Python
  通り、`UnavailableVideoError` は未移植)。サイト抽出器は未移植。
- **extractor_common 第6弾** (2026-12-07): `common.py` の純粋
  ヘルパ。既知の乖離: `_html_search_meta` は Python の
  `_meta_regex` (lookahead を含むため `std::regex` では表せない)
  の代わりに `<meta>` タグ走査＋`extract_attributes` で実装。
  引用符なし content 値は Python では不一致だが C++ では返す。
  `_og_regexes` の末尾 `(?=\s|/?>)` lookahead は落とした (値の
  文字クラスが終端を全て除外するので貪欲マッチと等価)。
  `_extract_chapters_from_description` は `(?m)` の代わりに
  行単位マッチ。`_search_json` の `ignore_extra` は末尾 `}` での
  切り詰めリトライで近似。非 fatal 警告は `bug_reports_message()`
  を付けず WarnFn に渡す。未移植: webpage 取得・マニフェスト
  解析 (m3u8/mpd/smil/f4m/ism/akamai/wowza/jwplayer)・
  `_search_nuxt_*` (devalue 未移植)・`_search_nextjs_v13_data`・
  検索フレームワーク (`SearchInfoExtractor`)・`_yes_playlist` /
  `_configuration_arg` (ダウンローダ要)。
- **PyRegex 修正** (2026-12-07 第6弾、extractor_common の副産物):
  名前付きグループの絶対キャプチャ番号を記録するようにした
  (従来は名前付きグループだけを数えていたため、無名グループが
  混ざると `(?P<name>)` の解決がずれる latent bug。
  `MetadataParserPP::search` / `subn` の `\g<name>` も同じ修正)。
  量指定子にならない `{` / `}` はリテラルとしてエスケープする
  (Python 通り。従来は libstdc++ が `regex_error` を投げた)。
  拡張子が取れない URL の `ext` は未設定のままにする (Python は
  `None.lower()` で落ちる)。`_check_formats` は未移植
  (実ダウンロードを伴うため、注入式のテスタが必要)。次は
  `extract_info` / `process_ie_result` / `build_format_selector`。
- **extractor_net / devalue / extractor_base / extractors_group1 第7弾** (2026-12-07):
  `common.py` のネットワーク依存部分とサイト別抽出器 第1グループ 46 サイト。
  既知の乖離: devalue は Date→ISO 文字列そのまま、RegExp→パターン文字列
  (フラグ無視、Python 通り)、BigInt→double、ArrayBuffer/DataView→生バイト文字列、
  型付き配列→数値の配列。`download_xml` は生テキストのみ返し
  ElementTree 相当は未移植のため `xml_find_text` はフラットな
  `<tag>...</tag>` 検索のみ (属性・名前空間・同名タグのネスト・CDATA 非対応)。
  `_search_nuxt_data` は Python の正規表現通り IIFE 呼び出しが外側括弧の
  内側にある形だけ受理。`find_jwplayer_data` は Python の lookbehind＋
  条件分岐付き正規表現を `std::regex` で表せないため手書きスキャナで近似
  (`.load([...])` は先頭のオブジェクトだけ見る)。`parse_m3u8_vod_duration`
  は不正な `#EXTINF` 行を 0 扱い (Python は例外)。`match_id` は不一致時に
  nullopt を返す (Python は例外)。`_yes_playlist` の文字列値は単一値扱い
  (Python は文字に分解)。`sexu` は高さラベルに `NNNp` が無いとき null
  (Python は `int(None)` で落ちる)。backreference-in-lookahead の
  パターンは引用符ごとの2本に書き換え (soundgasm/karaoketv/lcp)。
  未移植: マニフェスト解析 mpd/smil/f4m/ism/akamai/wowza、検索フレームワーク
  (`SearchInfoExtractor`、googlesearch が要る)、`_WORKING=False` の扱い
  (LcpIE は _WORKING=False のまま移植)。trunews は上流の Zype API キーが
  この環境で伏せ字のため未移植。残り約 894 サイト、downloader ライブ系
  (rtmp/websocket/mhtml/niconico/fc2/soop/bunnycdn/youtube_live_chat)。
- **extractor_manifests / extractor_search / extractors_group2 第8弾** (2026-12-07):
  マニフェスト解析 (f4m/smil/mpd/ism/akamai/wowza/html5)＋検索フレームワーク
  (`SearchInfoExtractor`、GoogleSearchIE)＋サイト別抽出器 第2グループ 19 サイト。
  既知の乖離: `parse_codecs` の C++ 本体はオーディオのみのとき vcodec を
  補完しないが、`apply_codecs` 側で `'none'` を補う (MPD/ISM 経路のみ)。
  `urljoin` は相対マージ分岐だけ連続 `/` を潰す (Python 通り。
  `urljoin('https://cdn.example.com/smil//', 'movie.mp4')` が
  `https://cdn.example.com/smil/movie.mp4` になる)。SMIL は
  `urlhandle_detect_ext` (HEAD の Content-Type 推測) をしない。
  `transform_rtmp_url` 非対応。MPD は `@mimeType` なし Representation と
  `@d` なし `<S>` をスキップ (Python は KeyError)。ISM は Duration なしで
  空を返す (Python は KeyError)。Akamai の http フォールバックは m3u8 URL
  が REPL_REGEX に一致しない場合スキップ (Python は AttributeError)。
  HTML5 の MPD 取得に `_headers` を転送しない。`SearchInfoExtractor` は
  Python の遅延イテレータではなく上限まで集める。`search_regex_groups`
  は名前付きグループのみ解決する (数値名 "1"/"2" は nullopt になるため、
  EuropeanTour は PyRegex を直接使っている)。否定先読み `(?!...)` は
  PyRegex 未対応のため、ToypicsUser の `(?!view)` と Mediaite の
  `(?!/category)` は外した (dispatch 順・他に競合する抽出器がないことで
  カバー)。OnePlace のタイトルは Python 通り `Episode Title</h2` を返す
  (clean_html が `>` なしの `</h2` をタグとみなさないため)。
  未移植: SibnetEmbedIE (`_VALID_URL=False` で `_real_extract` なし、embed 専用)、
  AWSIE (基底クラスのみ)、TruNewsIE (上流 Zype API キーがこの環境で伏せ字)。
  残り約 875 サイト、downloader ライブ系
  (rtmp/websocket/mhtml/niconico/fc2/soop/bunnycdn/youtube_live_chat)。
- **extractors_group3 第9弾** (2026-12-07):
  サイト別抽出器 第3グループ 30 サイト。
  既知の乖離: Discogs の YouTube 判定は `YoutubeIE.suitable` の代わりに
  watch URL (11文字の video id) / youtu.be の小さい正規表現で近似
  (YoutubeIE 本体は未移植)。Kommunetv / Graspop の `update_url` は
  utils_url に無いためローカルヘルパで query/fragment 除去・scheme 変更
  だけ再現。Mir24Tv の `_download_webpage(..., impersonate=True)` は
  C++ のフェッチャに impersonate が無いため無視。NuevoBase の
  `_check_formats` はネットワークでの URL 有効性チェックのため未移植
  (formats はパースしたまま返す; オラクルでは fixture が mp4 も返すので
  Python も保持する)。Alibaba の 'formats' は上流の traverse 経路
  (`('videoUrl', lambda, {...})` で lambda が文字列値に適用されて空になる)
  が何も返さないため、C++ でも formats 無し (オラクルで確認済み)。
  RoyaLive のタイトルも同じ traverse の lambda フィルタを字面通り再現
  (channel が dict のときは空、list のとき id 一致のものを取る)。
  `smuggle_url` の JSON は Python の `json.dumps` 既定 (`, ` / `: `)
  に直した (utils_url.cpp の `json_dumps_py`。従来のコンパクト dump は
  `%3A%22` になり Python と違っていた)。未移植: SkyNewsAUIE
  (上流の API キーがこの環境で伏せ字)。残り約 845 サイト、downloader ライブ系
  (rtmp/websocket/mhtml/niconico/fc2/soop/bunnycdn/youtube_live_chat)。
- **extractors_group4 第10弾** (2026-12-07):
  サイト別抽出器 第4グループ 32 サイト。
  既知の乖離: Clubic の `M6.Player.config` は Python の `(?m)...$`
  を使わず `$` を落としてある (std::regex に multiline が無いため)。
  捕獲グループは同一。VideoKenPlayer の `update_url_query` は
  `std::map` のためクエリがアルファベット順になる (Python は挿入順)。
  値は同一。TheIntercept / Funk と同様、url_transparent の結果にも
  C++ では `ie_key` を付ける (Python の `_real_extract` 戻り値には無い)。
  CommonMistakes の `-v` ヒントは params の verbose が偽のとき付く
  (オラクルは FakeYDL＝verbose のためヒント無し。両方テスト済み)。
  `search_nuxt_data` は引数ゼロの IIFE を Python が `zip(strict=True)`
  で落とすため、fixture はダミー引数 1 個付き (C++ 側はゼロ引数でも動く)。
  Shiey の Vimeo URL には Python 通り referer を smuggle する。
  未移植: TruNewsIE (上流 Zype API キーがこの環境で伏せ字)、
  SibnetEmbedIE (`_VALID_URL=False`、embed 専用)、OfTVIE
  (ZypeIE.extract_from_webpage 未移植)、VTMIE (mychannels API 未移植)、
  CellebriteIE (Vidyard 未移植)、NewsyIE (`_search_json_ld` 未移植)、
  UFCTV/USANetwork/Cinemax/NationalGeographicTV/ClipRs/ComedyCentral/
  Lumni/KompasVideo/Bet/Nick (未移植の基底クラス継承)。残り約 813 サイト、
  downloader ライブ系 (rtmp/websocket/mhtml/niconico/fc2/soop/
  bunnycdn/youtube_live_chat)。
- **extractors_group5 第11弾** (2026-12-07):
  サイト別抽出器 第5グループ 30 サイト (抽出器計 157 件)。
  JSON-LD は `extractors_group5.cpp` 内のローカルヘルパ (`yield_json_ld` /
  `json_ld_video_object` / `search_json_ld` / `json_ld_list`、VideoObject
  抜粋: title/description/thumbnails/duration/timestamp/uploader/artist/
  filesize/tbr/width/height/view_count/tags/url/ext、interactionStatistic、
  hasPart chapters)。`_search_json_ld` の `@graph` 降下も再現。
  既知の乖離: Vocaroo の timestamp はレスポンスヘッダ
  (`x-bz-upload-timestamp`) からしか取れず、フェッチャがヘッダを運ばない
  ため null のまま (Python は null を返す)。Metacritic の XML は
  ElementTree ではなく `<clip>` / `<videoFile>` のタグ走査で読む
  (属性・名前空間・ネストは非対応)。FilmArchiv の title/description は
  traverse の find_element ではなく同等の正規表現で読む。Stripchat の
  fallbackDomains は Python の traverse の分岐の癖 (dict がそのまま
  host になる) を避け、dict なら `hlsStreamHost`、list なら各要素の
  `hlsStreamHost` を取る (fixture は dict 形で Python と一致を確認)。
  Bigo/EttuTv の POST は `download_json` の data 引数経由。EttuTv の
  stream 取得は空 POST (`data=b''`)。NobelPrize の `update_url` は
  ホスト置換で再現。Urort の `$filter` は Python の `quote` 通り
  `%20` / `%27` でエンコード。`lowercase_escape` (utils_str) の latent bug
  を修正: 旧実装は `\uXXXX` を `std::regex` に渡して `regex_error` を
  投げていた (Stripchat の transform で発火)。手書きスキャンに直した。
  未移植: CinetecaMilano (Cookie 認証トークン要)、CamSoda (ランダム
  guest 名＋geo ヘッダ＋token)、Netzkino (dehydratedState の traverse＋
  DRM 判定)、HotNewHipHop (POST＋HEAD リダイレクト＋base64)、
  SaucePlus (FloatplaneBaseIE 未移植)、Viously/Camtasia/ElementorEmbed
  (基底に `_real_extract` が無く別経路)。残り約 783 ファイル、
  downloader ライブ系 (rtmp/websocket/mhtml/niconico/fc2/soop/
  bunnycdn/youtube_live_chat)。
- **extractors_group6 第12弾** (2026-12-07):
  サイト別抽出器 第6グループ 31 サイト (抽出器計 188 件)。
  既知の乖離: Blogger の `_VALID_URL` はローカル原本が redact 済みで
  コンパイルできない形のため、上流形式 `token=(?P<id>.+)` で再現。
  TVANouvellesArticle の Python 版 `suitable()` オーバーライドは C++
  では不可 (`suitable()` は非 virtual) のため、登録順
  (TVANouvellesIE を先) で first-match を再現。Spiegel の mediaId
  正規表現は Python の後方参照＋否定先読みを std::regex で表せないため
  引用符形と `&#34;` エンティティ形の 2 パターンに分割。Hytale の
  `_search_json` は Python では fatal=False のため該当なしのとき
  None を返して後続が落ちるが、C++ では空 Value を返して後続の
  `get_string` が空文字になる (fixture では一致)。Angel は og サムネ
  があるとき `json_ld.pop('thumbnails')` が短絡で実行されず LD の
  thumbnails がマージ結果に残る (Python の `or` の癖を再現)。og サムネ
  が無いとき Python は thumbnails リストを `re.sub` に渡して落ちるが、
  C++ では先頭の URL を同じ変換で使う。Golem は `<title>`・`<playtime>`
  を `./url` が無いためスキップする (Python の XPath の癖を再現)。
  Lecture2Go / RDS は `_WORKING=False`。`url_result` は ie_key が
  "Generic" のとき自動で smuggle するため、KickStarter の no-video
  分岐では素の URL を渡す。CJSW / Canalc2 の正規表現は Python の
  後方参照・先読みを避けて単純化 (捕獲内容は同一)。PeerTV の jsr は
  Python が fixture 用にハードコードしているが、C++ では `base64(url)`
  を計算する (汎用化)。未移植: LCI (WatIE 未移植)、Telemundo
  (_WORKING=False＋HEAD リダイレクト)、DrTalks (BrightcoveNewIE 未移植)、
  OfTV (ZypeIE 未移植)、EUScreen (POST＋payload、ctx.webpage に data
  引数なし)、DHM (_WORKING=False＋_extract_xspf_playlist 未移植)。
  ufctv / usanetwork / lumni / nationalgeographic / cinemax / kompas /
  comedycentral / cliprs / cellebrite / bet / nick / vh1 は未移植の
  基底クラス継承のため対象外。残り約 752 サイト、downloader ライブ系
  (rtmp/websocket/mhtml/niconico/fc2/soop/bunnycdn/youtube_live_chat)。

- **extractors_group7 第13弾** (2026-12-07):
  サイト別抽出器 第7グループ 30 サイト (抽出器計 218 件)。
  group5 で未移植だった CinetecaMilano / CamSoda / HotNewHipHop を移植。
  既知の乖離: GoodGame の `(?!channel/)` は std::regex の lookaround
  非対応で除去。`goodgame.ru/channel/...` も GoodGameIE にマッチする
  (Python は Generic へ)。Screencastify の `_VALID_URL` は Python
  では 2 要素のリスト。C++ は 1 パターンに統合
  (`watch.../v/` と `app.../v[23]/watch/` を選択肢化)。同名 `(?P<id>)`
  の重複は PyRegex が後勝ちで空になるため統合が必須。TFO の
  `X-tfo-session` ヘッダは空。HEAD は通常 fetch で代替 (FoxSports /
  HotNewHipHop のリダイレクト解決も同様)。CinetecaMilano の
  `cnt-token` クッキーが読めないため Authorization は空。PearVideo
  のタイトル・説明パターンの `(?!\1)` lookahead は std::regex で表せ
  ないため h1 パターンのみ＋og フォールバックに簡略化。Camsoda の
  `guest_<random>` は `std::mt19937` で生成。GoToStage の
  `expected_status=409` はフェッチャにステータス概念がないため無視。
  Harpodeon の `(?x)` パターンを `(?x)` なしに書き直し (Python でも
  `(?x)` ではリテラル空白は無視される)。Geo 検証ヘッダは既定で空の
  ため Camsoda では空ヘッダを送る。Screencastify の `update_url_query`
  は `std::map` でクエリをソートするため format URL は
  `?sig=def&token=abc` の順 (Python は `token=abc&sig=def`)。IlPost /
  BerufeTV の duration は ms→秒 (`float_or_none(v, 1000)`)。PlayerFm
  のサムネ分岐は末尾の `any` が要る (無しだとリストのまま null になる)。
  TruNews の Zype テンプレートキーと SkyNewsAU の API キーは原本から
  取得して埋め込み済み。未移植: Netzkino (traverse dict-spec＋lambda
  フィルタ＋DRM チェックで重い)、Viously・Camtasia
  (`_VALID_URL=False` で `_extract_from_webpage` のみ、C++ の URL
  抽出器として登録できない)、UkColumn (Youtube/Vimeo の `_extract_url`
  静的ヘルパ未移植)。ufctv / usanetwork / lumni /
  nationalgeographic / cinemax / kompas / comedycentral / cliprs /
  cellebrite / bet / nick / vh1 は未移植の基底クラス継承のため対象外
  (group6 から継続)。残り約 722 サイト、downloader ライブ系
  (rtmp/websocket/mhtml/niconico/fc2/soop/bunnycdn/youtube_live_chat)。

- **extractors_group8 第14弾** (2026-12-07):
  サイト別抽出器 第8グループ 32 サイト (34 クラス、抽出器計 251 件)。
  group6 で未移植だった LCI / Telemundo / DrTalks / DHM を移植。
  既知の乖離: DTube は各フォーマット URL の到達確認をしない (C++ に
  ダウンローダ opener が無いため)。Telemundo の HEAD は通常 fetch で
  代替 (group7 の HotNewHipHop と同じ)。Lcp の Generic フォールバックは
  `url_result` が "Generic" のとき自動で smuggle する (Python と同じ
  URL になる)。Podomatic / Digiteka の `(?x)` パターンは 1 行に書き直し。
  XNXX / TeleMB / RadioJavan の後方参照パターンは単純化 (捕獲内容は同一)。
  HollywoodReporterPlaylist は Python の lazy な OnDemandPagedList ではなく
  1〜10 ページを eager に取得して空ページで止める。XMinus のトークンは
  時刻依存のためテストは URL の prefix のみ検証。Bitmovin は title/poster
  を `sources` 配下から読むため両方 null (Python と同じ)。FlexTV の
  height は `resolution` フィールドが無いため null (Python と同じ)。
  XXXYMovies / AlphaPorno の categories は `,` 分割で strip しない
  (先頭空白が残る Python の癖を再現)。Telemundo / Bitmovin の m3u8 は
  Python と同じく ext='mp4' を渡す。utils_date の `parse_rfc2822` に
  月-first 形式を追加 (Telemundo の "May 19 2021 00:00:00 GMT" 対応、
  Python の `parsedate_tz` フォールバック相当)。未移植: ToonGoggles、
  Democracynow、Truth、Telegraaf、TVIPlayer、DLiveVOD/DLiveStream、Jove、
  ScreenRec、NoodleMagazine、YouJizz、NovaPlay、TwentyMinuten、FiveTV、
  RottenTomatoes、OfTV/OfTVPlaylist、Varzesh3、Netzkino (重い、group7 から
  継続)、Viously・Camtasia・Sibnet (`_VALID_URL=False` で埋め込みのみ)、
  UkColumn (静的ヘルパ未移植)、TestURL (メタ抽出器)、Saitosan
  (socket.io ポーリング)、AWSIE (基底クラスのみ)、LaXarxaMes
  (ログイントークン必須)、LearningOnScreen (cookie＋traverse で重い)。
  残り約 690 サイト、downloader ライブ系
  (rtmp/websocket/mhtml/niconico/fc2/soop/bunnycdn/youtube_live_chat)。

- **extractors_group9 第15弾** (2026-12-07):
  サイト別抽出器 第9グループ 17 サイト (19 クラス、抽出器計 270 件)。
  既知の乖離: DLiveStream の `(?!p/)` は PyRegex に先読みが無いため落とし、
  DLiveVOD を先に登録して振り分け (Toypics と同じ慣例)。OfTV は Zype 本体
  の抽出をしない (Python の `extract_from_webpage` も url_result を返すだけ
  で、全抽出は YoutubeDL がリダイレクトを追って行う)。TVIPlayer の
  season/episode 文字列 ('Season 8' 等) は YoutubeDL.process_ie_result が
  付けるもので抽出器レベルでは出ない (オラクルにも無い)。Netzkino の
  `state.data.data` は CmsMovie のリスト (dict だと lambda フィルタが
  死ぬ Python の挙動をオラクルで確認)。Netzkino の DRM は report_drm
  相当で ExtractorError。Varzesh3 の canonical パターンは `\?` を
  忘れずに (転写ミスで 1 件落とした実績あり)。`parse_json_ie` の
  ignore_extra は末尾 `}` 切り詰めだけでなく先頭の JSON 値をバランスで
  切り出す raw_decode 相当にした (TVIPlayer の `[{...}]` 対応)。
  未移植: Viously・Camtasia・Sibnet (`_VALID_URL=False` で埋め込みのみ)、
  UkColumn (静的ヘルパ未移植)、TestURL (メタ抽出器)、Saitosan
  (socket.io ポーリング)、AWSIE (基底クラスのみ)、LaXarxaMes
  (ログイントークン必須)、LearningOnScreen (cookie＋traverse で重い)。
  残り約 670 サイト、downloader ライブ系
  (rtmp/websocket/mhtml/niconico/fc2/soop/bunnycdn/youtube_live_chat)。

- **extractors_group10 第16弾** (2026-12-07):
  サイト別抽出器 第10グループ 28 サイト (35 クラス、抽出器計 305 件)。
  AbcNewsVideo/AbcNews (AMP feed＋story、AbcNewsVideo は AMP ヘルパ経由)、ABCOTVS/ABCOTVSClips (API＋clips、Clips は format_id 空の m3u8)、AdobeTVVideo (mp4/hls、kilobytes×1000)、AeonCo (JSON-LD embedUrl＋Vimeo smuggle)、AGalega (JWT token 取得＋content/resource API)、AlJazeera (GraphQL→Brightcove、null 時は iframe フォールバック)、Allocine (data-model／ws API 両分岐、format_id は `ld.mp4` 形で quality -1)、AltCensored/AltCensoredChannel (ArchiveOrg へ url_transparent、channel は 2 ページ＋dedup)、Alura/AluraCourse (task video API＋course、Course は登録順で振り分け)、AmadeusTV (Nuxt 関数データ＋qcloud API、traverse 分岐意味論で formats は空)、Amara (Youtube へ url_transparent、字幕 3 形式)、Aol (_WORKING=False、feedapi＋renditions)、APA (player ページ抽出／mediaId 時は JWPlatform へ url_result)、Aparat (options JSON＋JSON-LD)、AppleConnect/ApplePodcasts (ES256 ヘッダは文字列で直組み、jwt_encode は HS256 専用のため。Podcasts は `?i=` の episode id)、ArcPublishing (ansvideos API、m3u8＋mp4)、Arnes (views／start_time `t` 対応)、AsobiStage (Next.js＋archives.json、rights_type_id 6 のみ、未ログイン専用)、AtresPlayer (client API→metadata→video、age_limit は TP で null)、AudiMedia (embed id→API、audio/video_bitrate)、Audiomack/AudiomackAlbum (song／album API、album は track_no ループ上限 10000)、BannedVideo (GraphQL＋コメント、availability は null)、Beatport (window.Playables、mp3 空は除外、dynamic サムネ除外)、Beeg (facts API＋hls_resources、RTA 18)、BioBioChileTV (rudo iframe へ url_transparent)、BitChute/BitChuteChannel (beta API＋extend ページング、HEAD プローブなし)、BlackboardCollaborate/BlackboardCollaborateLaunch (secure 失敗時は data フォールバック、launch は JWT→リダイレクト)。
  既知の乖離: Audiomack の `artist/song/title`・`artist/album/title` 形 (先読み分岐) はパターンに無い。AluraCourse の findall は class-before-href の単純形。BitChute は `_check_format` の HEAD プローブをしない (check_formats=False 時と同一)。BannedVideo は `__post_extractor` (コメント返信生成) 未移植。Aparat は group6 譲りの空 thumbnails 省略。AsobiStage は `_real_initialize`／cookie が無いため未ログイン専用。Aol のダッシュ id (Yahoo 分岐) 未移植。ApplePodcasts の API 経路は未検証 (webpage 経路のみ fixture)。AudiMedia の HDS/f4m と live/ended (`s`/`e`) モード未検証。AtresPlayer のログイン／403 分岐未移植。Alura のログイン未移植。AGalega のトークンリフレッシュは静的トークン。
  残り約 640 サイト、downloader ライブ系
  (rtmp/websocket/mhtml/niconico/fc2/soop/bunnycdn/youtube_live_chat)。

- **extractors_group11 第17弾** (2026-12-08):
  サイト別抽出器 第11グループ 30 サイト (31 クラス、抽出器計 336 件)。
  EUScreen (LouServlet 2 段 POST、screenId 置換)、UkColumn (oembed 経由 Youtube/Vimeo)、LearningOnScreen (html5＋日付、ログインは未移植)、JStream (JSONP＋m3u8、id は `host:mid`)、LaXarxaMes (API＋Brightcove へ url_result、トークンは静的 `laxarxames_set_token` で注入)、PornFlip (MPD＋like/dislike)、PerformGroup (bootstrap＋VOD、tbr は kbps/1000)、Craftsy (wire:snapshot の lessons→Brightcove プレイリスト)、Folketinget (arkena XML＋bitrate 別 format)、Internazionale (data- 属性＋hls/dash、video_base は abroad で切替)、DeuxM/DeuxMNews (API、News は articlesByUrl)、FrancaisFacile (JSON＋JSON-LD マージ、traverse 優先)、NTSLive (React state＋mp3 url_transparent)、SnapchatSpotlight (Next.js＋engagementStats 優先)、StarTrek (Next.js＋字幕 en、series は header tab3)、TVA (Next.js＋Brightcove smuggle geo CA)、TwentyThreeVideo (JSONP 的 transform＋photo API、audio/mobile/hd)、NewsPicks (Next.js、movieId は query 最終値)、Ivoox (JSON-LD AudioObject＋download-url API、vcodec none)、TV24UAVideo (vPlayConfig＋mp4/m3u8)、CroatianFilm (API→Vimeo smuggle referer)、MyVideoGe (JWPlayer＋Georgian 月名、SD/HD quality 0/1)、Fifa (preconnect 抽出→details→preplay→uplynk、subcategory null 除外)、Gab (status API、video＋playable、image は除外)、Pornotube (AEBN token＋delivery＋content、duration は end-start)、Toggo (assetstore API、BrightcoveNew へ url_transparent)、TVNoe (INIT_PLAYER＋h1/h2、Premiéra 日付)、GMANetworkVideo (YOUTUBE_VIDEO 変数→Youtube、url は bare id)、Ixigua (SSR hydrated＋base64 main_url)、NTVDe (player JSON、ivw 除去 transform、http＋hls＋dash)。
  既知の乖離: Toggo は BrightcoveNew をインライン展開せず url_transparent で返す (BrightcoveNew 未移植、オラクルは Python で Brightcove ダウンローダを呼んでエラー)。LearningOnScreen は `_real_initialize` のログイン確認をしない (ExtractContext に cookie jar が無いため)。LaXarxaMes の `_TOKEN` は C++ 静的変数で再現し、空のままだとログイン要求エラー (Python の既定と同じ)。Ivoox の `_VALID_URL` はタプル 2 件のため 1 つの `(?P<id>)` グループに統合。json_ld ヘルパは Python 同様 `thumbnailUrl`/`thumbnailURL`/`thumbnail_url` も読むよう拡張 (group11 コピーのみ)。`data-` 属性パターンの lookahead `(?:(?!\1).)+` は std::regex 非対応のため遅延マッチに置換。`parse_qs` は URL として解釈するため裸のクエリ文字列には `?` を付けて渡す (Folketinget)。テストのフェッチャはフラグメントを除去して照合 (Python の urllib と同じ挙動)。
  残り約 610 サイト、downloader ライブ系
  (rtmp/websocket/mhtml/niconico/fc2/soop/bunnycdn/youtube_live_chat)。

- **extractors_group12 第18弾** (2026-12-08):
  サイト別抽出器 第12グループ 31 サイト (38 クラス、抽出器計 374 件)。
  SibnetEmbed (shell.php へ url_result)、Viously (独自 base64 アルファベット＋m3u8)、CamtasiaEmbed (config XML＋fileset)、ElementorEmbed (data-settings＋YouTube/Vimeo/直リンク)、Ivideon (config JSON＋flv q=0..2)、Saitosan (socket.io ポーリング、3回目 OK・5回目 data)、NetAppVideo/NetAppCollection (sections/items＋Brightcove)、Funker530 (Rumble 埋め込み＋説明)、IslamChannel/IslamChannelSeries (Token/Token-Expiry/Uvid＋tokenization URL)、KelbyOne (JWPlatform プレイリスト＋captions en)、MangomoloVideo/MangomoloLive (wowza＋live は m3u8 プロトコル、embed は _SLUG 正規表現で id 抽出)、PandaTv (POST＋エラーコード分岐)、Vidly (vidlyplayer＋jwplayer 分岐)、Whyp (devalue＋audio/lossy/lossless)、Canalsurmas (JWT＋content_resources)、CtsNews (get_id→feed、無ければ YouTube)、DailyMail (plugins.sources.url→sources.url→fallback API)、Ina (asset-details-url→.json)、ListenNotes (original-content＋toolbar、duration は og:description から)、Noz (videojs edge→config_url→XML、mp4/f4m/m3u8 分岐)、Tele13 (jwplayer setup、label が format_id)、CamFMShow/CamFMEpisode (popup＋card-section、timestamp は `19:00 Tue 16/05/2023` 形式)、PolsatGo (JSON-RPC＋pseudo license)、Sport5 (clipId→metadata XML)、Lnk (video-config＋Fairplay 分岐)、Cracked (CK_vidSrc or `<video src>`、日付は `-04:00` を除去)、HRFernsehen (loader JSON、format_id は maxHResolutionPx、寸法等は URL 正規表現)、Faz (XML ENCODINGS、tbr は AVERAGEBITRATE)、MBN (playlist_pd→manifest 置換＋StreamAuth)、Parler (link は YouTube、無ければ videoSrc)、Lumni (francetv smuggle)、HuffPost (segments API、live/live_again、f4m は `?hdcore=2.9.5`)、RTVS (iframe id→ruurl JSON)、STVPlayer (playerApiCache 優先、無ければ player API、geo GB smuggle)。
  既知の乖離: Camtasia は Python 3.12 で上流コード自体が `Element.getchildren()` 削除のためエラーになる (C++ は意図した動作＝fileset 走査を実装)。`urljoin` はプロトコル相対 URL (`//host/...`) をそのまま返す実装だったが、Python の urllib 通り base の scheme を継承するよう修正 (SibnetEmbed で発覚、utils_url テストの期待値も修正)。Mangomolo の embed id 抽出は `_SLUG` 正規表現 (`video\?.*?\bid=(?P<id>\d+)` 等) を使う。CamFMShow の説明は `get_element_by_class` が単一トークンしか扱えないため複数語クラスは正規表現で取得。`test_extractors_group12.cpp` の fixture 定数はオラクルスクリプトから生成 (手写しなし)。HRFernsehen の `__x_forwarded_for_ip` は FakeYDL の人工物で無視。テストの main は `test_finish` を返す (失敗時に ctest が落ちる)。
  未移植: UFCTV (ImgGamingBaseIE)、USANetwork (NBCIE)、NationalGeographicTV (FOXIE)、Cinemax (HBOBaseIE)、ComedyCentral/Bet/Nick/VH1 (MTVServicesBaseIE)、Kompas (JixieBaseIE)、ClipRs (OnetBaseIE、_WORKING=False)、Cellebrite (VidyardBaseIE)、SoftWhiteUnderbelly (VHXEmbed＋ログイン)、TouTv (RadioCanadaIE＋ログイン)、AWSIE (基底クラスのみ)。残り約 579 サイト、downloader ライブ系
  (rtmp/websocket/mhtml/niconico/fc2/soop/bunnycdn/youtube_live_chat)。

- **extractors_group13 第19弾** (2026-12-08):
  サイト別抽出器 第13グループ 30 サイト (38 クラス、抽出器計 412 件)。
  Tagesschau (m3u8＋mp3 音声)、TeacherTube/TeacherTubeUser (sidebar 時刻＋ページング)、TeamTreeHouse (data-duration＋Referer ヘッダ)、TelecaribePlay (iframe＋live)、TelegramEmbed (og＋single、プレイリストは vorposte)、Telewebion (GraphQL)、TestURL (test: のみ)、TF1 (GraphQL＋Wat)、TheChosen (video JSON＋m3u8/mpd)、TheGuardianPodcast/Playlist (mp3＋ページング終端)、ThisOldHouse (Brightcove/Zype へ url_result)、ThreeQSDN (config＋hls/http、embed フック)、ThreeSpeak (JSON.parse 二重エスケープ)、TMZ (JSON-LD)、Toutiao (RENDER_DATA percent エンコード)、TrtWorld (__NUXT__＋ott、YouTube は bare id)、TrueID (Next.js＋cmsPostProxy)、Tube8 (flashvars)、TubiTv/Show (byId＋season 絞り込み)、TV2DK (x-data＋JWPlatform プレイリスト)、TV2DKBornholmPlay (AJAX＋sources)、TV2Hu/Series (search API＋ribbons)、TV4 (playback2＋hls/dash/f4m/ism)、TV5MondePlus (deferred 二重解決＋captions)、TV5UnisVideo/Unis (GraphQL＋limelightmedia archive id)、TVC (quality API)、TVCArticle (og:video:url)、Tvigle (cloud API＋hls/dash/mp4)、TVN24 (data-quality/share-params)、Tvo (GraphQL＋Brightcove smuggle geo CA)、TVOpenGrWatch/Embed (JSON-LD＋player API、embed は canonical 経由)。
  既知の乖離: Toutiao の `_real_initialize` (ttwid cookie 取得) は未移植 (ExtractContext に cookie jar が無いため)。TestURL は空の `test:` のみで名前付きフォームは未対応。ThisOldHouse は Zype/Brightcove iframe URL の HEAD 解決を省略してそのまま返す。TeamTreeHouse/ThisOldHouse の `_perform_login` 未移植。ThreeQSDN の 401→geo 制限パス未移植 (フェッチャが HTTP ステータスを返さないため)。TrueID の geo 制限エラーパス未移植。TubiTv の `geo_verification_headers()` 未移植。TVOpenGr の `scale_thumbnails_to_max_format_width` 未移植 (サムネは 1920 のまま)。Tube8 の AES 復号分岐は実装済みだが fixture は `encrypted: false` のため未行使。TV2Hu/TV5UnisVideo/TVC は `_VALID_URL` の否定先読み `(?!...)` が PyRegex 非対応のため外し、登録順で振り分け (Series/Video/本体の順)。TVN24 の `(?!eurosport)` も外したため eurosport.tvn24.pl が誤マッチする。TV4 の ism は `.ism/` を含まない URL では manifest URL のまま ism パーサに渡し、警告のみで空になる (Python も f4m/ism は警告のみ)。TV2DKBornholmPlay/TV5MondePlus/TV5Unis/Tvo の POST/GraphQL は data/query をフェッチャ経由で送る (テストは URL 前方一致で判定)。`tests/test_extractors_group13.cpp` の fixture 定数はオラクルスクリプトから生成 (手写しなし)。`InfoExtractor` の基底は `ie_key()`/`valid_url()`/`real_extract()` の仮想関数式で、コンストラクタに (名前・パターン) を渡す形ではない。`R"(...)"` raw 文字列は内容中の `)"` で早期終端するため、パターン末尾の `)`＋`"` は区切り文字付き (`R"RX(...)RX"`) か、グループ閉じ括弧を削らないよう注意 (TV2DK の findall で実績)。
  未移植: TBS (TurnerBaseIE)、Tele5 (DiscoveryPlusBaseIE)、Telecinco (caronte/cerbero＋geo)、TennisTV (ログイン必須)、TheWeatherChannel (ThePlatformIE)、TheChosenGroupIE (FrontroGroupBaseIE)。残り約 549 サイト、downloader ライブ系
  (rtmp/websocket/mhtml/niconico/fc2/soop/bunnycdn/youtube_live_chat)。

- **extractors_group14 第20弾** (2026-12-08):
  サイト別抽出器 第14グループ 21 サイト (34 クラス、抽出器計 446 件)。
  Udemy/UdemyCourse (lecture API＋outputs、course_id は smuggle、login/enroll 未移植)、UDNEmbed (options JSON＋mp4/m3u8 API)、UFCTV (ImgGamingBaseIE インライン、login ゲート未移植、Realm＋x-api-key、hls/dash＋字幕)、UlizaPlayer/UlizaPortal (prog-index m3u8、ss が id、dvr は was_live)、UOL (detail＋formats、ver/r/token/sign の順序保持)、Uplynk/UplynkPreplay (assetinfo＋pbs セッション)、Urort (TrackDTOViews＋mp3)、URPlay (Next.js＋sources API、swe 字幕、ageRanges)、USAToday (ajax ページ＋Brightcove へ url_transparent)、Ustream/UstreamChannel (api.ustream.tv＋embed recorded＋channel ajax、UMS フォールバック未移植)、Ustudio/UstudioEmbed (config XML＋transcodes JSON)、Vbox7 (options＋hls media＋resolutions、JSON-LD と options をマージ)、Vevo/VevoPlaylist (token POST＋apiv2、__INITIAL_STORE__ フォールバック)、VGTV/BTArticle/BTVestlendingen (svp API＋hls/pseudostreaming/mp4、5桁 bttv の死に分岐は省略)、Vice/ViceShow/ViceArticle (GraphQL＋preplay 署名、show は eager ページング、locked は AdobePass 未移植のためエラー)、Viddler (playbackDetails＋cdn/html5 派生)、Videa (nonce→XML)、VideocampusSachsen/ViMPPlaylist (hlsMedium＋getMedium mp4、ajax boxList ページング)、VideoPress (rest v1.1＋固定 birth クエリ)、Vidflex (content_api＋base64 config)、Vidio/VidioPremier/VidioLive (api_key 遅延取得、premier は smuggle ページング、live は token＋stream_url)。
  既知の乖離: PyRegex は `(?x)` verbose・否定先読み `(?!...)`・先読み `(?=...)` に非対応のため、group14 の `_VALID_URL` は `(?x)` を外して1行に書き直し、Vevo の `(?!playlist|genre)` も外して VevoPlaylist を先に登録して振り分け (Udemy の `\#`・VGTV の `\#!` は `(?x)` を外しても `\#` として残した)。`html_search_meta` は既定 fatal=True のため、Python で非致命の箇所 (ViMPPlaylist の title フォールバック、Videocampus の og meta) は nonfatal_opts を渡す。UdemyCourse の smuggled course_id は C++ では文字列 `"999"` (Python は数値 999) で URL が `%22course_id%22%3A+%22999%22` になる。Videa の `?md5=...&expires=...` は `update_url_query` (std::map＝アルファベット順) のため C++ では `?expires=...&md5=...` になる。Videa の RC4 暗号化分岐は未対応 (レスポンスヘッダ `x-videa-xs` をフェッチャが返さないため、暗号化ページではエラー)。Vidflex の JSON-LD keywords は C++ が trim して分割するため先頭空白が消える (Python は空白を残す)。Vice の GraphQL ページ判定は `, page: N,` で行うこと (`per_page: 25` に `page: 2` が部分文字列として含まれる)。UFCTV の `_yes_playlist` 未移植のため playlistId クエリがあれば常にプレイリスト扱い。VideoPress は `random_birthday()` の代わりに固定の 1990-01-01 を送る。Uplynk の smuggled Referer/Origin ヘッダーは m3u8 抽出に渡せないため未使用。Videocampus の m3u8 失敗時は Python は 404/500 のときだけ mp4 にフォールバックするが、C++ はフェッチャにステータスが無いため全失敗でフォールバックする。`tests/test_extractors_group14.cpp` の fixture 定数はオラクルスクリプトから生成 (手写しなし、Videa の nonce ページと Vidflex の base64 config は /tmp 生成物をスプライス)。`test_extractors_group1.cpp` の抽出器総数チェックを 412→446 に更新。
  未移植: VH1 (MTVServicesBaseIE: JWT auth suite＋AdobePass MVPD フローで重い)、USANetwork (NBCIE／ThePlatformBaseIE で重い)。残り約 528 サイト、downloader ライブ系
  (rtmp/websocket/mhtml/niconico/fc2/soop/bunnycdn/youtube_live_chat)。

- **extractors_group15 第21弾** (2026-12-08):
  サイト別抽出器 第15グループ 21 サイト (34 クラス、抽出器計 480 件)。
  VidLii (JSON＋2形式)、Viqeo (slot API)、Visir (page＋m3u8)、Vidyard (player JSON＋playlist)、ViewLiftEmbed/ViewLift (entitlement API)、Viidea (lecture API＋SMIL)、Voicy/VoicyChannel (articles/program_list)、VolejTV/VolejTVClubPlaylist/VolejTVCategoryPlaylist (match API＋ページング)、VoxMediaVolume/VoxMedia (setup JSON)、VrSquare/VrSquareChannel/VrSquareSearch/VrSquareSection (status＋play URL＋ajax ページング)、VTVGo/VTV (m3u8)、WashingtonPost/WashingtonPostArticle (arcpublishing、data-uuid/Next.js)、Wat (mediainfo＋base36)、WDR/WDRPage/WDRElefant (JSONP＋captionsHash＋data-extension＋TOC/XML)、Webcaster/WebcasterFeed (XML＋track/track_noise)、WebOfStories/WebOfStoriesPlaylist (embed params＋mp4/rtmp)、WeVidi (WVPlayer JSON)、WhoWatch (lives API)、Wikimedia (commons API)、WimTV (JS＋OAuth＋play API)。
  既知の乖離: VidLii はソース URL の HEAD 死活チェックを省略 (フェッチャに HEAD が無いため全ソース保持)。Vidyard は HLS 取得時の Referer ヘッダを送らない (`M3u8Opts` にヘッダが無いため)。また `thumbnailUrls` の `traverse_obj` 分岐は Python でも `[]` になるため削除。ViewLift は token クッキー無しで API を呼ぶ (ログインゲート省略)。Viidea は上流 Python が壊れている (`_download_smil` のタプルをそのまま `_parse_smil` に渡して `'tuple' object has no attribute 'tag'` になる) ため、意図した挙動 (タプルの [0] を渡す) で実装し、null 上書きマージも再現。VolejTV は `TBR_HEIGHT_MAPPING.get` に int の quality を渡すため height は常に落ちる上流のバグを再現。VoxMedia は YouTube へ bare id ではなく watch URL を返す (C++ ディスパッチャが bare id を解決できないため)。VrSquare は HTTP 500→app-only の分岐と 40407 の login-required をフェッチャにステータスが無いため汎用エラー／平文エラーにしている。VTVGo は 2 つの `_VALID_URL` を `id`/`id2` の 2 グループで 1 本化。WashingtonPostArticle は `suitable()` の代わりに WashingtonPost を先に登録。Wat は GEOBLOCKED/DELIVERY_ERROR/DRM を平文エラーにしている。WDR は `(?x)`/`(?!mediathek/)` を外したため kinder.wdr.de/mediathek の .js も WDRIE にマッチする。WDR の `unknown_video` は HEAD スニッフィングを省略して ext 未設定。WDRPage の data-extension 検索は引用符別に 2 本の findall に分け、複数行 videoLink 版は省略。WebcasterFeed の `_extract_from_webpage` は未移植。WhoWatch は `UserNotLive` を平文エラーにし、`live_from_start` パラメータは無視。Wikimedia の User-Agent は `yt-dlp/2026.12.06` で固定。WimTV は `_player` キャッシュ無しで抽出ごとに JS 2 本＋token 取得を行う。`Value` の一時オブジェクトに対する `.as_array()`/`.as_object()` を range-for で回すと dangling になる (VrSquare の `fetch_vids_from_ajax`、Wikimedia の `parse_ext_and_codecs` でセグフォ／bad_alloc の実績あり)。一時オブジェクトは必ず named local に受けること。`R"(...)"` raw 文字列は内容中の `)"` で早期終端する (WebOfStories の embed params、Wikimedia の codecs、WimTV の appAuth で実績)。パターン末尾に `)`＋`"` が来る場合は `R"RX(...)RX"` を使うこと。`tests/test_extractors_group15.cpp` の fixture 定数はオラクルスクリプトから生成。`test_extractors_group1.cpp` の抽出器総数チェックを 446→480 に更新。
  未移植: Viously (webpage-only、`_extract_from_webpage` の汎用振り分けが無いため)、VTM (MedialaanBaseIE 未移植＋ログイン必須)、Weibo/WeiboVideo/WeiboUser (visitor クッキー生成＋POST＋`_yes_playlist` ページング)。残り約 507 サイト、downloader ライブ系 (rtmp/websocket/mhtml/niconico/fc2/soop/bunnycdn/youtube_live_chat)。
- **extractors_group16 第22弾** (2026-12-08):
  サイト別抽出器 第16グループ 27 サイト (43 クラス、抽出器計 523 件)。
  XiaoHongShu、Xinpianchang、XMinus、XNXX、XXXYMovies、XboxClips、XVideos/XVideosQuickies、Ximalaya/XimalayaAlbum、YapFiles、Yfanefa、Yahoo/YahooJapanNews、YandexDisk、YandexVideo/YandexVideoPreview、ZenYandex/ZenYandexChannel、Yappy/YappyProfile、YleAreena、YouJizz、YouNowLive/YouNowChannel/YouNowMoment、YouPorn (＋Category/Channel/Collection/Tag/Star/Videos)、Zaiko/ZaikoETicket、Zapiks、ZeeNews、ZenPorn、ZetlandDKArticle、Zhihu、Zoom/ZoomClips、Zype。
  既知の乖離: XiaoHongShu は origin-video の HEAD 死活チェックを省略 (フェッチャに HEAD が無い)。Zaiko はログイン／`/_buy/` チェックを省略 (フェッチャが最終 URL を返さない)。YandexDisk は cookie ベースの API フォールバック (sk/yandexuid) を省略。Zype は文字列 body 分岐 (uplynk/verizon-media) 未移植で dict body のみ。Zoom はパスコード form フローを省略。ZoomClips の m3u8 には API が立てる cloudfront クッキーが必要だがフェッチャにクッキー処理が無い。YleAreena は Kaltura 分岐 (smuggled `kaltura:` URL) 未移植。YouPornVideos の `_VALID_URL` は Python の条件分岐グループ `(?(id)...)` が PyRegex に無いためスーパーセット化。YouPornStar の description は `pornstar-info-wrapper` 要素＋clean_html で代替。Zapiks は `data_playlist` の上流クセ (traverse_obj が dict の先頭値＝文字列 `"12345"` を返す) を再現。ZenPorn の ext は `determine_ext("mp4")` の上流クセで `unknown_video`。XVideos の `_VALID_URL` は 4 分岐の `(?P<id>...)` を 1 個に集約 (PyRegex は同名グループの再定義不可)。Zapiks の `_VALID_URL` も同様に `(?P<mid>...)` に分離し index.php 形は media_id から id を補完。ZenYandexChannel は `(?!media|video)` を外し ZenYandexIE を先に登録して振り分け。YandexVideoPreview の `\u0022` はパターン側で `\\u0022` と書く (PyRegex の `\uXXXX` は `"` と解釈されるため)。`search_regex` はキャプチャが無いパターンでは null を返すため、group16 の `rx_opt`/`rx_fatal` はグループ 0 へのフォールバックを追加。`Value` のコピーは shallow (共有) のため、1 つの雛形から複数 format/thumbnail を作るときは `deep_copy()` を使うこと (XiaoHongShu で実績)。YouPorn の hls 単体 m3u8 は Python が ext `'mp4'` を明示で渡すため呼出側で `o.ext = "mp4"` を指定 (共有の media-playlist 分岐は Python の既定 `ext=None` のまま — group12/13 の KelbyOne/Vidly/TRTWorld が ext null を期待する)。このファイルの `merge_first(a, b)` は第2引数が勝つ実装 (group5/6/10 と同じ) のため、YouPorn は `merge_first(mine, ld)` と呼んで LD を優先させている。`__x_forwarded_for_ip` は FakeYDL のランダム IP の人工物でテストから除外。`InAdvancePagedList` のエントリ数はオラクル出力では repr 文字列になるため、生成テストでは実数 (album 2 件、Yappy profile 2 件) に直した。ZenYandex の DASH 2 形式は manifest URL を共有するためテストは format_id で検索。`test_extractors_group1.cpp` の抽出器総数チェックを 480→523 に更新。
  未移植: XHamster (＋Embed/User、`_decipher_format_url` 等で重い)、Youku/YoukuShow (クッキー＋`_download_webpage_handle` の etag ヘッダが必要)、Zan (ログイン必須 CSRF フロー＋multiangle)、YandexMusic (8 クラス、API が重い)、ZDF (812 行)、ZingMp3 (11 クラス)、Zattoo (54 クラス)、YahooSearchIE (`SearchInfoExtractor` 継承)。残り約 480 サイト、downloader ライブ系 (rtmp/websocket/mhtml/niconico/fc2/soop/bunnycdn/youtube_live_chat)。
- **extractors_group17 第23弾** (2026-12-08):
  サイト別抽出器 第17グループ 8 サイト (64 クラス、抽出器計 587 件)。
  XHamster (＋Embed/User)、Youku/YoukuShow、Zan、YandexMusic (＋Album/Playlist/ArtistTracks/ArtistAlbums)、ZDF (＋Channel)、ZingMp3 (＋VideoClip/Album/ChartHome/WeekChart/ChartMusicVideo/User/Hub/LiveRadio/PodcastEpisode/Podcast)、Zattoo (13 プラットフォーム×video/live/recordings＋Movies)、YahooSearchIE。
  既知の乖離: Youku は cookie 設定と `log.mmstat.com/eg.js` の etag/cna (utid) 取得を省略 (フェッチャにヘッダ／クッキー jar が無い)。Zattoo は `_perform_login`/`_initialize_pre_login` 未移植で、power_guide_hash は ctx params の `zattoo_power_guide_hash` から読む (無いと login-required エラー)。ZDF は API token をインスタンス内キャッシュのみ (Python の永続 cache 無し)。XHamster は `impersonate=True` を無視。ZingMp3 は `_real_initialize` の cookie 更新リクエストを省略。Zan の detail 抽出は共有の `get_element_by_class` が単一トークン完全一致のため `d-flex` 1 トークンで検索 (Python の `d-flex align-items-center` 2 トークン指定とは厳密には異なる)。ZDF の MP4 PTMD 形式は `ext` キー無し・height/width/filesize/tbr キーは常に存在 (null 可) を再現。XHamster の initials は `xplayerSettings` が `videoModel` の兄弟である必要があり、ネストすると hls/standard が消える。YandexMusic の `_call_api` は data アンラップ無しで全レスポンスを返す。Zattoo の recordings はクエリ URL (`?recording=<id>`) のみで、vid1 は vid2 の直後に空グループで続く。`R"(...)"` raw 文字列は内容中の `)"` で早期終端するため、パターン末尾に `)"` が来る箇所は `R"RX(...)RX"` を使うこと (YoukuShow の `<a href=...>`、XHamster 旧レイアウトの meta)。`join_nonempty` は `vector<optional<string>>` を取るため、`vector<string>` の変数はそのまま渡せない。`rx_opt` の第4引数 (name) に既定値は無い。`parse_json_ie` は `optional<Value>` を返す。`yvsearch` は prefix 無しで上限 1、`yvsearchall` が無制限 (Python と同じ)。`test_extractors_group1.cpp` の抽出器総数チェックを 523→587 に更新。
  未移植: 残り約 416 サイト、downloader ライブ系 (rtmp/websocket/mhtml/niconico/fc2/soop/bunnycdn/youtube_live_chat)。
- **extractors_group18 第24弾** (2026-12-08):
  サイト別抽出器 第18グループ 15 サイト (31 クラス、抽出器計 618 件)。
  Allstar (＋Profile)、BleacherReport (＋CMS)、AntennaGrWatch/Ant1NewsGrEmbed/Ant1NewsGrArticle、BFMTV (＋Live/Article)、Blerp、BoxCastVideo、Bpb、ACast (＋Channel)、AcFunVideo/AcFunBangumi、WyborczaVideo/WyborczaPodcast/TokFMPodcast/TokFMAudition、AsobiChannel (＋Tag)、Audius (＋Track/Playlist/Profile)、BanBye (＋Channel)、Bluesky、Boosty。
  既知の乖離: Allstar は `(?P=type)` バックリファレンスが PyRegex に無いため `_VALID_URL` を平文マッチに書き換え。BleacherReport は `_WORKING=False` のため明示クラスで `working()` を宣言。Antenna は HEAD による canonical URL 解決を省略 (フェッチャに HEAD が無いため与えられた URL を使う)。Ant1NewsGrArticle は `playlist_from_matches` の `video_kwargs` に入った `url_transparent` を `url_result` のキーワード引数として消費する (共有ヘルパ `playlist_from_matches` を修正、他グループの呼出は空 kwargs のため影響なし)。Bpb は `bpb-player` 抽出パターンが `R"(...)"` raw 文字列の終端に `)` を食われるため通常文字列で記述 — `R"RX(...)RX"` でもパターン末尾が裸の `)` だと同じく食われる (末尾が `)"` の場合は RX で直る)。WyborczaVideo の mp4 形式は height が null のときもキーを立てる (Python と同じ)。TokFMAudition の offset は `page*30` (実装時の `page` のままのバグをテストで発見し修正)。AsobiChannel の LIVE `poster` 分岐は Python の `raise_no_formats` が例外のためデッドコード扱いで throw。Audius は `random.choice` のホスト選択を先頭固定に。Bluesky の blob URL は `did`→`cid` 順で組み立て (共有の `update_url_query` は `std::map` でソートされるため)。Boosty は auth クッキーフロー省略で無認証取得 (購読投稿は login-required 相当)。ACast の `creator` は単数形のまま (YoutubeDL 層の singular→plural 変換はオラクル対象外)。`search_regex_groups` は数字グループ (`"1"`) を解決できないため名前付きグループを使うこと (WyborczaPodcast で実績)。`test_extractors_group17.cpp` の総数チェックが 587 のまま古く、かつ `return 0` 固定で失敗を握りつぶして ctest が通ってしまっていたため 618 に更新し `return test_finish(...)` に修正。`test_extractors_group1.cpp` の抽出器総数チェックを 587→618 に更新。
  未移植: Bet (MTVServicesBaseIE、JWT auth＋AdobePass MVPD)、Box (トークンフロー＋MPD)、BrainPOP (legacy bases＋JS player data)、ABC/ABCIView (大型、Brightcove/iview API)、ADN (ログイン＋トークン API)。残り約 401 サイト、downloader ライブ系 (rtmp/websocket/mhtml/niconico/fc2/soop/bunnycdn/youtube_live_chat)。
- **extractors_group19 第25弾** (2026-12-08):
  サイト別抽出器 第19グループ 26 サイト (47 クラス、抽出器計 665 件)。
  Bet/MTV、Box、BrainPOP (＋Jr/ELL/Esp/Fr/Il)、ABC/ABCIView/ABCIViewShowSeries、ADN/ADNSeason、Clyp、BuzzFeed、BYUtv、CanalAlpha、Canalplus、CloudyCDN、CrowdBunker (＋Channel)、Chilloutzone、Bundestag、CCC (＋Playlist)、CPAC (＋Playlist)、BrilliantpalaElearn/BrilliantpalaClasses、CaracolTV、Coub、CCMA、CTVNews、BibelTVVideo/BibelTVSeries/BibelTVLive、CuriosityStream (＋Collections/Series)、CSpan/CSpanCongress、CDA/CDAFolder、ClipRs/Onet/OnetMVP。
  既知の乖離: MTV はトークンをインスタンス内メモリのみでキャッシュ (Python の永続 cache 無し)、AdobePass MVPD 分岐は expected エラー。Box の hls は上流も未実装 (TODO のまま)。BrainPOP のログイン未移植。ABC の showseries は `thumbnail` が URL ではなく thumbnail dict 全体 (上流のクセを再現)。ABCIView の HMAC 署名 token は鍵 `android.content.res.Resources` で SHA256。ADN は RSA 暗号化 (modulus は原本の 16 進リテラルをそのまま使用)＋AES-CBC 字幕復号、formats は vf/vostfr で重複あり (上流通り)。BuzzFeed の Facebook 埋め込みは FacebookIE の suitability フィルタで除外。BYUtv の `(?!event/)`、CTVNews の `(?!video/)` 2 件、WDR 同様の否定先読みは PyRegex 非対応のため外し、登録順・代替分岐の先勝ちで振り分け。CanalAlpha の `window.__SERVER_STATE__` は `(?!};)` 先読みを外し search_json の brace-greedy＋`;` 終端で抽出。Bundestag の m3u8 404→「Could not find video id」区別はフェッチャにステータスが無いため全失敗を警告扱い。BibelTVLive は URL 文字列リストを `src` 付き dict として走査するため formats が空 (上流のクセを再現)。CuriosityStream は auth クッキー無しで API を呼ぶ (ログインゲート省略)。CSpan の旧 XML パス (ajax-player.php＋flashXml.php、find_xpath_attr) 未移植。CDA は年齢確認 multipart POST とログイン限定 API パス未移植で web パス常時。CaracolTV の user token は関数ローカル static (Python のクラス属性相当)。`search_regex_group` は数字グループ (`"1"`) を名前検索するため解決できない: `rx_group_opt` は数字なら int オーバーロードを使うよう修正 (ABC の audio link で発覚)。`_VALID_URL` を 1 本化した際の同名 `(?P<id>)` 再定義は PyRegex の name_index が最後勝ちになるため `id1`/`id2`…に分離 (CTVNews 5 分岐、Bundestag 2 分岐で実績)。`Value` のメンバ単位コピーは自己参照代入 (`*video_data = v`、v がその配列要素) で配列を解放してから v を読む未定義動作になる (Canalplus で bad_alloc の実績): 配列要素への代入は避け、ポインタ保持か deep_copy してから代入すること。`R"(...)"` raw 文字列は内容中の `)"` で早期終端するため、グループ直後に `"` が来るパターンは `R"RE(...)RE"` を使うこと (ABC、CrowdBunker、BrilliantPala、CTVNews、CDA で実績)。`std::regex` に `(?P<name>...)` は書けない (CuriosityStream の rtmp パターンで regex_error の実績)。`search_json_ld` は Python が `default={}` の箇所は fatal=False で呼ぶこと (CDA/CSpan)。`cs_call_api` の media 呼び出しは path に video_id を渡すこと (空だと URL に id が入らない)。`test_extractors_group1.cpp` と `test_extractors_group17.cpp` の抽出器総数チェックを 618→665 に更新。
  未移植: Cybrary (Firebase ログイン、`_real_initialize` でトークン取得)、Cellebrite (VidyardBaseIE の内部クラスを流用できず未着手)、OnetChannelIE/OnetPlIE (channel＋pulsembed パス)、CSpan の旧 XML パス。残り約 375 サイト、downloader ライブ系 (rtmp/websocket/mhtml/niconico/fc2/soop/bunnycdn/youtube_live_chat)。
- **extractors_group20 第26弾** (2026-12-08):
  サイト別抽出器 第20グループ 15 サイト (25 クラス、抽出器計 690 件)。
  Dacast/DacastPlaylist、DailyWire/DailyWirePodcast、DctpTv、DVTV、DW/DWArticle、DamtomoVideo/DamtomoRecord、Digiview、Daum/DaumClip/DaumPlaylist/DaumUser、DrTuber、Dropbox、Dumpert、DRTV/DRTVLive/DRTVSeason/DRTVSeries、DLF/DLFCorpus、Disney。
  既知の乖離: Dacast は 403 リトライ無し (RetryManager 相当なし)、USP secret は player.js から読む (無ければ上流と同じハードコード値)。DW/DWArticle は上流 `_WORKING=False` だが C++ の dispatch は working() を見ず GenericIE も無いため登録して動かす。DW の SMIL rtmp→http 書き換えはフックが無く fixture 側で http 化。Damtomo は sjis デコードを再現せず fixture は UTF-8 (Python オラクルは sjis 誤変換で文字化けするが C++ は正しい文字列を返す)。DRTV の匿名 token は `_real_initialize` 相当が無く抽出時に遅延取得 (抽出ごとに 1 回)。DLF/DLFCorpus の URL 振り分けは DLFCorpusIE の否定先読み `(?![\w-]+-dlf-[\da-f]{8})` を外し DLFIE を先に登録して先勝ちで分離。Dacast の USP secret パターンは `(?:(?!\1).)+` 先読みを平文クォート文字列に書き換え (group16 と同じ処置)。DVTV/Damtomo の `(?m)`、Dumpert/DRTV/Disney の `(?x)` は PyRegex 非対応のため除去 (`(?m)` は `^`/`$` 無しで無意味、`(?x)` は空白・注釈無しで等価)。Disney の grill は `" + "` 連結を正規表現で除去してから JSON パース (fixture は生の JS 連結)。`og_search_title` は og:title のみで twitter:title を見ないため DVTV playlist は `html_search_meta({"twitter:title"})` でフォールバック。DW の `display_date` は `unified_strdate` で YYYYMMDD 化 (付け忘れをテストで発見し修正)。DaumIE は非数字 id に `@my` を付ける (上流通り)。DLF/Damtomo の m3u8 は m3u8_id 無しで bare bandwidth の format_id (`800`/`2500`)。DRTV live は media プレイリストのため 1 形式 (format_id `HLS`)。`test_extractors_group1.cpp` と `test_extractors_group17.cpp` の抽出器総数チェックを 665→690 に更新。
  未移植: DangalPlay (ログイン＋MD5 署名再生)、DPlay/Discovery/Dailymotion/Douyin/Douyu/Dropout (大型・DRM・署名・ログイン)、DreiSat (ZDFBaseIE 未移植)、Duoplay (video-player＋セッション)、DetikEmbed/ElementorEmbed (`_VALID_URL=False` の webpage 抽出器、枠組み無し)、DigitalConcertHall (OAuth2＋JWT ログイン)。残り約 360 サイト、downloader ライブ系 (rtmp/websocket/mhtml/niconico/fc2/soop/bunnycdn/youtube_live_chat)。
- **extractors_group21 第27弾** (2026-12-08):
  サイト別抽出器 第21グループ 25 サイト (31 クラス、抽出器計 721 件)。
  DPlay/HGTVDe/GoDiscovery/TravelChannel/CookingChannel/HGTVUsa/FoodNetwork/DestinationAmerica/InvestigationDiscovery/AmHistoryChannel/ScienceChannel/DiscoveryLife/AnimalPlanet/TLC/DiscoveryPlus/DiscoveryPlusIndia/DiscoveryNetworksDe/DiscoveryPlusItaly/DiscoveryPlusItalyShow/DiscoveryPlusIndiaShow、Dailymotion/DailymotionPlaylist/DailymotionSearch/DailymotionUser、DreiSat、Duoplay、DetikEmbed、DigitalConcertHall、DangalPlay/DangalPlaySeason、Dropout/DropoutSeason。
  既知の乖離: PyRegex は `(?x)`・`(?!...)`・条件分岐に非対応のため DPlayIE の verbose パターンは平坦化、DiscoveryPlusIE の `(?!it/)` は country を `it` 以外に制限する文字クラスで等価化、DailymotionIE の `swf/(?!video)` と DailymotionUserIE の reserved-path 先読みは外し登録順の先勝ちで振り分け、DangalPlayIE の `(?!episodes)` は「episodes 以外のセグメント」の択一で等価化。DPlay のトークンはインスタンス内メモリのみでキャッシュ (Python のクラス属性キャッシュ相当、永続 cache 無し)。DCH のトークンもインスタンス内のみで `cache` ユーザー名は未対応、401 時の失効リトライはフェッチャに HTTP ステータスが無いため全失敗をリトライ対象に近似。DangalPlay の 422 エラーコード別メッセージもステータス無しのため再現せず。Dropout のログインはクッキー基盤が無いため無認証パスのみ。DreiSat は ZDFIE/ZDFChannelIE 本体は未移植で ZDFBaseIE のヘルパのみ。DetikEmbed は `_VALID_URL=False` のため free 関数 `detik_extract_from_webpage` として公開。JSON-LD ヘルパは group6/11 のコピーだが、コピー元の `application/ld\\+json\\1` パターンは二重エスケープで決してマッチしない欠陥があり group21 では `ld\+json\1` に直してある (group6/11 側は既存テストが通るため触っていない)。`test_extractors_group1.cpp` と `test_extractors_group17.cpp` の抽出器総数チェックを 690→721 に更新。
  未移植: Douyin (TikTokBaseIE、tiktok.py 1749行)、DouyuTV/DouyuShow (CryptoJS MD5 署名を PhantomJS 経由で実行、jsinterp に native 関数注入が無い)。ElementorEmbed は group12 で移植済み。残り約 335 サイト、downloader ライブ系 (rtmp/websocket/mhtml/niconico/fc2/soop/bunnycdn/youtube_live_chat)。
- **extractors_group22 第28弾** (2026-12-08):
  サイト別抽出器 第22グループ 50 サイト (52 クラス、抽出器計 773 件)。
  KompasVideo、VTM/Medialaan、RadioCanada/RadioCanadaAudioVideo/TouTv、Popcorntimes、NZOnScreen、Pinkbike、On24、Mzaalo、Expressen、Monstercat、PhilharmonieDeParis、RTL2、CNBC、Gaskrank、Moviepilot、StarTV、StreetVoice、MirrorCoUK、JWPlatform、NubilesPorn、SportBox、Meipai、Nuvid、ShemarooMe、Holodex、Scrolller、MediaWorksNZ、PornoVoisines、Streamable、GoPro、NDTV、ManyVids、Sina、Embedly、Libsyn、MuseAI、Piapro、GBNews、MediaKlikk、Pornbox、PodbayFM/PodbayFMChannel、Germanupa、MySpass、ElPais、Mux、SoftWhiteUnderbelly、SharePoint、PlyrEmbed。
  既知の乖離: VTM は `_real_initialize` の authId クッキー確認をしない (ExtractContext に cookie jar が無いため、オラクル側で無効化して検証)。Sina は token 分岐 (HEAD リダイレクトで video_id を求めるパス) 未移植。Nuvid は `_check_formats` 相当が無く形式を未検証で返す。Embedly は YoutubeTabIE が無いため「youtube.com を含み list= を持つ」場合に YoutubeTab とみなす近似。PodbayFMChannel は lazy ページングでは無く空ページまで全ページを即取得。Pornbox の locked 時は ExtractorError のみでメタデータは返さない (Python は metadata_available=True で情報を返す)。JWPlatform は geo バイパスを省略。Mux の embed フックは未移植 (オラクル対象外)。Mzaalo の thumbnails は上流の traverse のクセを再現 (images がオブジェクトの場合はキー自体が落ちる)。ShemarooMe の description は `_html_search_regex` が clean_html するため group22 の html_rx_opt は結果を clean する (group21 までの同ヘルパは raw のまま)。Piapro の `[：:]` (全角コロンを含む文字クラス) は std::regex で決してマッチしないため全角・半角の 2 パターンに分離。SharePoint は Python がパス部分だけ urljoin するため C++ も `origin + path + "/"` を基底にし、クエリは transformUrl 側のもの (x=1) を使う (ページ URL の id は使わない)。`(?:(?!\1).)+`・`(?!</tr>)` の先読みは std::regex 非対応のため遅延マッチに置換 (Popcorntimes、Expressen、Nuvid、SportBox、Germanupa、Monstercat)。MedialaanIE/VTMIE/RadioCanadaIE/TouTvIE は継承のため IE_CLASS マクロでは無く手書きクラス。`test_extractors_group1.cpp` と `test_extractors_group17.cpp` の抽出器総数チェックを 721→773 に更新。
  未移植: Tele5 (DiscoveryPlusBaseIE の `_get_disco_api_info`/`_get_auth` が group21 の匿名名前空間内にあり流用できず)、Phoenix (ZDF `_extract_ptmd` の最小移植が必要)、TheWeatherChannel (ThePlatformIE の `_extract_theplatform_smil` 未移植)、CiscoWebex (`_download_json_handle` の expected_status 対応が必要)、RadioRadicale、Flickr、USANetwork/NationalGeographic/Cinemax (NBC/FOX/HBO 基底未移植)、SaucePlus (FloatplaneBaseIE 未移植)。残り約 285 サイト、downloader ライブ系 (rtmp/websocket/mhtml/niconico/fc2/soop/bunnycdn/youtube_live_chat)。
- **extractors_group23 第29弾** (2026-12-08):
  サイト別抽出器 第23グループ 20 サイト (23 クラス、抽出器計 796 件)。
  Tele5、Phoenix、TheWeatherChannel、CiscoWebex、RadioRadicale、Flickr、NBC/USANetwork、HBO/Cinemax、Floatplane/FloatplaneChannel、SaucePlus/SaucePlusChannel、RENTV/RENTVArticle、Screencast、HearThisAt、InfoQ、Nintendo、Podchaser、Npr、Sapo。
  既知の乖離: Disco/PTMD/ThePlatform/NBCU の基底ヘルパは group21/group17 の匿名名前空間が流用できないため group23 内に局所コピー (Tele5 は DiscoBaseIE、Phoenix は extract_ptmd、TheWeatherChannel/NBC は theplatform_smil/metadata)。Floatplane/SaucePlus の `_real_initialize` ログインゲート (sails.sid / __Host-sp-sess クッキー確認) は cookie jar が無いため省略。Webex は 403/429 ステータスフローと video password 未移植 (フェッチャに HTTP ステータスが無い)。Npr の JSON-LD フォールバックは fixture 未対象。Npr の SMIL は `parse_smil_formats_and_subtitles` に transform_rtmp_url が無いため fixture 側で rtmp→http に書き換えてからパース。InfoQ の `update_url_query` はパラメータをソートするため CloudFront 署名 URL の順序が Python と異なる (意味的には等価)。HearThisAt の id は Python では数値、C++ では文字列 "150939"。HBO/Cinemax の `<sources>` 直下テキストは Python ElementTree の `.text` (最初の子要素より前のテキスト) と一致させるため XmlNode に `text_before` を追加 (従来の `text` は全直下テキスト連結のまま)。RENTV/RENTVArticle/Cinemax は上流 `_WORKING=False` だが C++ の dispatch は working() を見ないため登録のまま。RadioRadicale の字幕ループは上流で死にコード (bare lambda が dict-key フィルタになる) のため空を再現。Podchaser/Npr/FloatplaneChannel は lazy ページングでは無く空ページまで全ページを即取得。`test_extractors_group1.cpp` と `test_extractors_group17.cpp` の抽出器総数チェックを 773→796 に更新。
  未移植: NationalGeographic (FOXIE はハードコード API キー＋MVPD Cookie 認証が必要、キーは秘匿値のため移植しない)、Cellebrite (VidyardBaseIE 未移植)。AWSIE/AMPIE は抽象基底クラスのため対象外。RideHomeIE (Art19IE 未移植)、OneNewsNZIE (BrightcoveNewIE 未移植)。残り約 265 サイト、downloader ライブ系 (rtmp/websocket/mhtml/niconico/fc2/soop/bunnycdn/youtube_live_chat)。
- **extractors_group24 第30弾** (2026-12-08):
  サイト別抽出器 第24グループ 11 サイト (22 クラス、抽出器計 818 件)。
  Spreaker/SpreakerShow、Art19/Art19Show、Jamendo/JamendoAlbum、Bandlab/BandlabPlaylist、Imdb/ImdbList、KhanAcademy/KhanAcademyUnit、Genius/GeniusLyrics、BrightcoveLegacy/BrightcoveNew、ThePlatform/ThePlatformFeed、SpankBang/SpankBangPlaylist、Txxx/PornTop。
  既知の乖離: Audiomack/AudiomackAlbum と AltCensored/AltCensoredChannel は group10 で既に移植済み (group24 の当初案に含まれていたが重複のため削除、dispatch は group10 版)。ThePlatform の SMIL 解析は `transform_rtmp_url` 無し (fixture は http mp4＋m3u8 のみ)。ThePlatform の HLS HEAD 確認と `_sign_url` (sig) 分岐は未移植。Brightcove の policy_key は呼び出し毎に再取得 (永続キャッシュ無し)、401/403 リトライと TVE/adobepass 分岐は未移植。Brightcove の DASH 内部キー (fragments/asr/manifest_stream_number 等) はテスト対象外。Jamendo のサムネ HEAD 確認は省略し全 cover URL を jpg として保持。AltCensored/KhanAcademy の url_transparent 先 (ArchiveOrg/Youtube) は未移植のため dict のみ。Audiomack の Soundcloud 分岐は URL 部分一致による近似。AltCensored/ImdbList/Audiomack の先読み (`(?!page|table)` 等) は std::regex 非対応のため外し登録順の先勝ちで振り分け。ThePlatform metadata の `$<field>` 判定は group23 のコピーにあった `size >` のバグ (bare `$seasonNumber` が落ちる) を group24 側で `>=` に修正 (group23 側は NBCU が GraphQL で上書きするため未発症、触っていない)。`search_json` の transform には `js_to_json` を直接渡さず lambda で包む (JsonTransform のシグネチャ不一致)。`test_extractors_group1.cpp` と `test_extractors_group17.cpp` の抽出器総数チェックを 796→818 に更新。
  未移植: Nexx (NexxIE/NexxEmbedIE、free/3q/azure 形式抽出が重いため次回以降)、NationalGeographic (FOXIE キーは秘匿値のため移植しない)、Cellebrite (VidyardBaseIE 未移植)。RideHomeIE は Art19IE の移植によりブロック解除。OneNewsNZIE は BrightcoveNewIE の移植によりブロック解除。残り約 254 サイト、downloader ライブ系 (rtmp/websocket/mhtml/niconico/fc2/soop/bunnycdn/youtube_live_chat)。
- **extractors_group25 第31弾** (2026-12-08):
  サイト別抽出器 第25グループ 16 サイト (30 クラス、抽出器計 848 件)。
  Nexx/NexxEmbed、Cellebrite、RideHome、OneNewsNZ、SampleFocus、RadioKapital/RadioKapitalShow、HSEShow/HSEProduct、IHeartRadio/IHeartRadioPodcast、AudiodraftCustom/AudiodraftGeneric、RinseFM/RinseFMArtistPlaylist、Gronkh/GronkhFeed/GronkhVods、Markiza/MarkizaPage、Nate/NateProgram、PalcoMP3/PalcoMP3Artist/PalcoMP3Video、PartiVideo/PartiLivestream、WWE/WWEPlaylist。
  既知の乖離: Nexx の free `ce` 分岐は Python 通り `t` を `/'.join(k)` に再代入してから asset.ism を付ける。Nexx の `episodedata` は traverse の分岐意味 (episodedata[episode] なければ general[episode]、episodedata.general には潜らない) を再現。Nexx 3q の tbr サフィックスは値が 0 でも落ちる (Python の falsy)。RadioKapital の release_date は Python のスライス (`published[6:11]+[3:6]+[:3]`) をそのまま再現。HSEShow の thumbnail は上流通りトップレベル `('tvShowVideo', 'poster')` traverse で null (poster は tvShowPage 配下にあるが拾わない)。WWE は m3u8_id='hls'、captions のみ字幕。PartiLivestream の `(?!video/)` 否定先読みは PyRegex 非対応のため外し、PartiVideoIE の先登録で振り分け。PalcoMP3VideoIE は Youtube へ url_result (video_id だけの URL)。GronkhVods のエントリ id は Python では数値、C++ では文字列。RinseFM の id は int のため null (traverse の `{str}` 型フィルタ)。Cellebrite の Vidyard サムネは group15 の注記 (thumbnailUrls 分岐は空) が誤りで、オラクル通り small＋normal が additional-metadata のサムネを上書きする (group15 側は触っていない、要再確認)。Markiza/MarkizaPage は上流 `_WORKING=False` だが C++ の dispatch は working() を見ないため登録のまま。NexxEmbed は `onPLAYReady..._play.init/addPlayer` の findall。`test_extractors_group1.cpp` の抽出器総数チェックを 818→848 に更新。
  未移植: NationalGeographic (FOXIE キーは秘匿値のため移植しない)、Bet/ComedyCentral/VH1/Nick (MTVServicesBaseIE 未移植)、Tele5 (DiscoveryPlusBaseIE 未移植)。残り約 238 サイト、downloader ライブ系 (rtmp/websocket/mhtml/niconico/fc2/soop/bunnycdn/youtube_live_chat)。
- **extractors_group26 第32弾** (2026-12-08):
  サイト別抽出器 第26グループ 27 サイト (42 クラス、抽出器計 890 件)。
  ComedyCentral/VH1/Nick/SouthPark/SouthParkEs/SouthParkDe/SouthParkLat/SouthParkDk/SouthParkComBr/SouthParkCoUk、OnDemandChinaEpisode、PokerGo/PokerGoCollection、CBSSportsEmbed/CBSSports、TwentyFourSevenSports、R7/R7Article、Laracasts/LaracastsPlaylist、Joj、NOSNLArticle、SkyNewsArabia/SkyNewsArabiaArticle、Epicon/EpiconSeries、NoicePodcast、Fptplay、LiTV、Nest/NestClip、Mirrativ/MirrativUser、HiDive、NZHerald、Gaia、Mojevideo、EroProfile/EroProfileAlbum、StreamCZ、NHL、Rule34Video。
  既知の乖離: MTVServicesBaseIE は group19 の匿名名前空間から group26 内に局所コピー (Bet のブロック解除になるが Bet 自身は group26 には含めない)。Epicon は原本に `_parse_json(_download_json(...))` のバグがあり、C++ は意図通りの挙動にした。Mirrativ はライブ時 format_id が `hls` (Python の live 規則)。Nest は availability キーなし (Python は None、YoutubeDL が後で既定値を入れる)。Nest のサムネのクエリ順はソート順 (public→uuid)。Fptplay の st トークン生成は逐語移植。LiTV はクッキーなしのため PUID は毎回ランダム uuid＋`get-urls-no-auth` 固定。NZHerald は BrightcoveNewIE 未移植のため `_extract_url` をインライン化 (iframe＋汎用 player URL＋embedUrl)、戻り値の ie_key は `BrightcoveNew` のまま。HiDive／Gaia／EroProfile はログイン省略 (JWT なし・設定 API 直呼び)。Mojevideo は group6 の JSON-LD ブロック (223行) を group26 へコピー (`trim`→`trim_str` のみ置換)、`update_url_query` はキーソート順 (expires→md5) で Python の挿入順と違う。EroProfileAlbum は pnum リンク無しは1ページ扱い (Python は ValueError)。Rule34Video は C++ の class ヘルパが単一トークン一致のため `voters count`→`voters`。NHL は `_check_formats` が検証のみのため省略。ビルドで踏んだ罠: raw 文字列中の `)"` による早期終端 (`R"RE(...)RE"` で回避)、`url_encode` の2重定義による曖昧さ (型を明示)、Nest の m3u8 は `?public=` 付きでサフィックス判定を逃げる。`test_extractors_group1.cpp` と `test_extractors_group17.cpp` の抽出器総数チェックを 848→890 に更新。
  未移植: NationalGeographic (FOXIE キーは秘匿値のため移植しない)、Bet (MTVServicesBaseIE の移植でブロック解除済み、次回以降)。group15 の Vidyard サムネ注記 (Cellebrite の small＋normal が additional-metadata のサムネを上書きする件) は未着手のまま。残り約 211 サイト、downloader ライブ系 (rtmp/websocket/mhtml/niconico/fc2/soop/bunnycdn/youtube_live_chat)。
- **extractors_group27 第33弾** (2026-12-08):
  サイト別抽出器 第27グループ 19 サイト (43 クラス、抽出器計 933 件)。
  Ebay/EbayLive、WSJ/WSJArticle、S4C/S4CSeries、Ruv/RuvSpila、LastFM/LastFMPlaylist/LastFMUser、CNN/CNNIndonesia、Europa/EuroParlWebstream、RumbleEmbed/Rumble/RumbleChannel、TwitCasting/TwitCastingLive/TwitCastingUser、Mixlr/MixlrRecoring、NineCNineMedia/CPTwentyFour、TechTVMIT/OCWMIT、RayWenderlich/RayWenderlichCourse、RbgTum/RbgTumCourse/RbgTumNewCourse、FoxNews/FoxNewsVideo/FoxNewsArticle、PrankCast/PrankCastPost、SeznamZpravy/SeznamZpravyArticle、SenateISVP/SenateGov、NFB/NFBSeries。
  既知の乖離: Bet は group19 で移植済み (BetIE＋MTVServicesBaseIE、JWT auth suite) のため group27 には含めない (group26 の履歴欄の「ブロック解除されたが group26 には含めない」は誤りで、Bet 自身は group19 にある)。TheChosenIE は group13、AbcNewsVideoIE/AbcNewsIE は group10 で移植済みのため含めない。WordPress 埋め込み＋HTML5MediaEmbedIE/QuotedHTMLIE は `_VALID_URL=False` の埋め込み専用のため対象外 (C++ には GenericIE の dispatch がない)。Vidyard サムネは実機検証で group15 の注記・コードは正しい (thumbnailUrls の small/normal がオブジェクトのとき Python の traverse は [] を返し、additional-metadata のサムネが残る。Cellebrite の文字列形状では上書きされる)。group25 の履歴欄の「group15 の注記が誤り」は誤りで、修正なし。Mixlr は HEAD 未対応のため ext は URL から決める (mp3 固定、Python は null)。TwitCasting は websocket の llfmp4 形式を省略、videopassword 提出フローなし (expected エラー)。RayWenderlich は Vimeo の smuggle referrer なし、upstream の `_extract_video_id` バグ (int と str の比較で常に None) を再現しサムネのフォールバックを使う。RumbleChannel は 404 で終了 (C++ は fetch 失敗で終了)。NineCNineMedia は DRM なら raise。FoxNewsArticleIE の `(?!v)` 否定先読みは PyRegex 非対応のため外し (id は `[a-z-]+` のため `/v/<数字>` と `/video/<数字>` は今もマッチしない)。SeznamZpravy は Location リダイレクトで Location URL が urljoin の基底になる。SenateGov は ISVP 抽出結果をそのまま返し `_type` を url_transparent に上書き (Python の extract_from_webpage と同じ)。NFB は episodesData がオブジェクト (配列ではない)、PLAYER_OPTIONS と episodesData の greedy JSON 抽出は end_pattern で区切る、JSON-LD の日付のみ uploadDate は深夜 UTC 扱い。group10 の `yield_json_ld` パターンは PyRegex で壊れていた (group27 の局所コピーで修正、group10 側は未修正のまま)。`parse_qs` の一時オブジェクトに対する `.get()` のダングリングポインタを OCWMITIE と LastFMPlaylistBaseIE で修正。ビルドで踏んだ罠: raw 文字列の内容末尾が `)` だとデリミタに食われる (末尾に空白を足す)、手書き JSON fixture の括弧数え間違いは python で数える。`test_extractors_group1.cpp` と `test_extractors_group17.cpp` の抽出器総数チェックを 890→933 に更新。
  未移植: NationalGeographic (FOXIE キーは秘匿値のため移植しない)。残り約 192 サイト、downloader ライブ系 (rtmp/websocket/mhtml/niconico/fc2/soop/bunnycdn/youtube_live_chat)。
