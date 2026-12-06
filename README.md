# yt-dlp コア以外モジュールの C++ 移植

原本: yt-dlp `yt_dlp/` (https://github.com/yt-dlp/yt-dlp, HEAD `2dac3f3`, 2026.12.06)
方針: コア (`YoutubeDL.py` / `downloader/` / `networking/` / `extractor/`
/ `utils/_utils.py` / `jsinterp.py`) はユーザーが担当。ここはコア以外だけ。
C++17。外部依存は OpenSSL のみ（AES は Python 純粋実装の逐語ポートで、
OpenSSL はテストのクロスチェックにだけ使う）。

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

合計 317 checks、全て通過 (2026-12-06)。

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
- AES は純粋実装なので OpenSSL EVP より遅い。速さが必要なら
  `*_bytes` だけ EVP に切り替える余地がある (ベクタで縛ってから)。
- 次の候補 (未着手): `cookies.py` (1,420行、`aes` 依存)、
  `utils/progress.py` 以外の小さな周辺モジュール。
