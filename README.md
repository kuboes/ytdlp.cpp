# yt-dlp コア以外モジュールの C++ 移植

原本: yt-dlp `yt_dlp/` (https://github.com/yt-dlp/yt-dlp, HEAD `2dac3f3`, 2026.12.06)
方針: コア (`YoutubeDL.py` / `downloader/` / `networking/` / `extractor/`
/ `utils/_utils.py` / `jsinterp.py`) は 2026-12-07 の本人指示で Muse が
担当することになった (従来はユーザー担当)。ここはコア以外だけ。
C++17。外部依存は OpenSSL のみ（AES の List 版は Python 純粋実装の逐語
ポートで、`*_bytes` は OpenSSL EVP を使う。詳細は下の「AES」項）。

## ビルド・テスト

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
ctest --test-dir build --output-on-failure
```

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
| postprocessor (共通基盤) | `yt_dlp/postprocessor/common.py` (215行) + `utils/_utils.py` の一部 (hyphenate_date / shell_quote / write_xattr / prepend_extension / cli_configuration_args) | `src/postprocessor.{hpp,cpp}`, `src/infodict.{hpp,cpp}` (JSON Value 型) | `tests/test_postprocessor.cpp` (54 checks) |
| pp_exec | `yt_dlp/postprocessor/exec.py` (49行) | `src/pp_exec.{hpp,cpp}` | 同上 (ExecPP の parse_cmd / run / フック) |
| pp_movefiles | `yt_dlp/postprocessor/movefilesafterdownload.py` (53行) | `src/pp_movefiles.{hpp,cpp}` | 同上 (移動・overwrites=false・欠損警告) |
| pp_xattr | `yt_dlp/postprocessor/xattrpp.py` (79行) | `src/pp_xattr.{hpp,cpp}` | 同上 (実ファイルに setxattr して getxattr で検証) |
| sponsorblock | `yt_dlp/postprocessor/sponsorblock.py` (105行) | `src/pp_sponsorblock.{hpp,cpp}` | `tests/test_sponsorblock.cpp` (38 checks) |
| metadataparser | `yt_dlp/postprocessor/metadataparser.py` (128行) | `src/pp_metadataparser.{hpp,cpp}` | `tests/test_metadataparser.cpp` (41 checks) |
| modify_chapters | `yt_dlp/postprocessor/modify_chapters.py` (336行) + `ffmpeg.py` の純粋部分 (`_quote_for_ffmpeg` / `_concat_spec`) | `src/pp_modify_chapters.{hpp,cpp}` | `tests/test_modify_chapters.cpp` (152 checks) |
| plugins | `yt_dlp/plugins.py` (247行) | `src/plugins.{hpp,cpp}` | `tests/test_plugins.cpp` (31 checks) |

合計 2,050 checks、全て通過 (2026-12-07)。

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
- 次の候補: `postprocessor/embedthumbnail.py` (ffmpeg/mutagen 依存)、
  コア (`YoutubeDL.py` / `downloader/` / `networking/` / `extractor/` /
  `utils/_utils.py` / `jsinterp.py`)。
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
  クラス絞り込み・レジストリ統合は移植済み。`get_user_config_dirs` /
  `get_system_config_dirs` / `get_executable_path` は options.cpp の
  既存ポートを再利用。`iter_modules` の zip 内パッケージ
  (`__init__.py` 付きディレクトリ) は未対応 (ファイル直置きのみ)。
- embedthumbnail.py は未移植 (ffmpeg 実行＋mutagen/AtomicParsley
  依存が大きく、コアの FFmpegPostProcessor 待ち)。
