# ytdlp.cpp をブラウザで動かす (WebAssembly)

最終目標は **ytdlp.cpp 全体をブラウザで動かす**こと。URL を入れたら動画情報
を取って、ダウンロードまでいける形を目指す。ただし移植が全部終わるのを
待たない。移植が進んだモジュールから順にここへ載せていく。

## いま動くもの (2026-12-07, 第1弾)

| モジュール | 使い方 (JS) |
|---|---|
| aes | `aes_cbc/ctr/ecb_encrypt_hex`, `*_decrypt_hex`, `aes_gcm_decrypt_hex`, `aes_decrypt_text`。バイナリ安全版は `*_bytes_hex`（入出力とも16進数） |
| webvtt | `webvtt_parse_json(fragment)` → キューの JSON、`webvtt_format_ts(ticks)` |
| progress | `new ProgressCalculator(0)`、`update(累積バイト)`、`speed_smooth()`、`eta_smooth()` |

デモ: https://ytdlp-wasm.pages.dev/ — AES の暗号化・復号、WebVTT パース、
Progress のシミュレーションができる。見た目は unslop の紙とインク調。

## ビルド

Emscripten が要る。この VM には入っていないので emsdk から入れる:

```sh
git clone --depth 1 https://github.com/emscripten-core/emsdk.git ~/emsdk
cd ~/emsdk
# tar が chown で失敗するので TAR_OPTIONS を付けること（この VM の癖）
TAR_OPTIONS='--no-same-owner' ./emsdk install latest
./emsdk activate latest
source ~/emsdk/emsdk_env.sh
```

確認済み: emcc 7.0.3、node v24。`~/emsdk` はホーム直下なので VM 置き換え
でも残る。ビルドと検証:

```sh
cd ~/workspace/yt-dlp-cpp/cpp
./wasm/build.sh            # -> web/ytdlp.js + web/ytdlp.wasm
node wasm/test_wasm.mjs    # 39 checks、ネイティブの ctest と同じベクタ
```

`web/ytdlp.wasm` は 298,600 バイト (2026-12-07 時点)。デモの公開は
`web/deploy.py` (Cloudflare Pages Direct Upload API、プロジェクト
`ytdlp-wasm`)。

## OpenSSL はどうしたか

Emscripten に OpenSSL のポートは無い。選んだのは**純粋実装への
フォールバック**で、OpenSSL を wasm 用にビルドする道は選ばなかった。理由:

- `src/aes.cpp` の `*_bytes` はもともと List 版（Python 純粋実装の逐語
  ポート）へのフォールバックを持っていて、EVP は速度最適化にすぎない。
- `YTDLP_NO_OPENSSL` を定義すると `*_bytes` が List 版に直接委譲する
  （`src/aes.cpp` の `#ifdef` だけ。ネイティブの挙動は不変）。
- List 版が参照実装そのものなので、結果はネイティブの ctest と同一。
  `wasm/test_wasm.mjs` が `vectors/aes_random.hpp` のベクタと
  `tests/test_aes.cpp` の既知値でそれを確認している (39 checks 全通過)。
- 代償は速度だけ。デモ程度のデータ量では問題にならない。

cookies / update / utils_parse が使う OpenSSL (PBKDF2 / HMAC / SHA 等)
も同じ方針になる見込み。ただしそれらのモジュールはまだ wasm に載せて
いない。載せる時点で、純粋実装でまかなうか、OpenSSL を wasm 用に
ビルドするかをモジュールごとに判断する。

## 動かないもの・ブラウザの制限

- **ネットワーク系は動かない**: socks、downloader、networking は生ソケッ
  トやプロセスを前提にしていて、ブラウザではそのまま動かない。
  動かないものは動かないと明記する。無理にごまかさない。
- **まだ移植されていないもの**: extractor、downloader、networking の大半、
  YoutubeDL 本体。ブラウザで URL を入れて動画情報を取るには、まずこの
  移植が要る。移植の PDCA が最優先。
- **ブラウザの制限** (移植が終わっても残る):
  - 生ソケットは使えない。fetch は CORS に縛られる。
  - 動画サイトへの直接 fetch は、ほとんどのサイトで CORS に弾かれる。
  - ファイル保存はブラウザのダウンロード経由になる。
  - そのため、情報取得・ダウンロードには CORS を通す仕組み（CORS プロ
    キシや Cloudflare Worker 経由の fetch など）が別途要る。**設計として
    報告してから作る。勝手に作り込まない。** 2026-12-07 時点では未設計・
    未着手。
- **URL 入力 → 情報取得 → ダウンロード**: 2026-12-07 時点ではどこまでも
  行っていない。動いているのは AES / WebVTT / Progress の計算だけ。
  デモの入力欄は暗号化・パース用のもので、動画 URL を入れる場所ではない。

## 増やし方

1. 移植が終わったモジュールの `.cpp` を `wasm/build.sh` の `em++` の行に足す。
2. JS から呼ぶ関数を `wasm/bindings.cpp` に Embind で足す
   （文字列は UTF-8、バイナリは16進数で渡す。`std::string` 経由の生バイ
   トは UTF-8 変換で壊れるので `*_bytes_hex` 形にすること）。
3. `wasm/test_wasm.mjs` にネイティブと同じベクタのチェックを足す。
4. デモ (`web/`) にパネルを足す。`web/deploy.py` で再デプロイ。

WASM ビルド物 (`.wasm` / `.js`) は 300 KB 弱と小さいので、リポジトリに
含めて push する（ビルド済み成果物をそのまま Pages に上げる運用）。
