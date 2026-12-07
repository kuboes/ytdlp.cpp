#!/bin/bash
# Build ytdlp.cpp for the browser with Emscripten.
# Usage: wasm/build.sh  (run from cpp/)
# Output: web/ytdlp.js + web/ytdlp.wasm  (the demo page loads them)
# Needs emsdk on PATH: source ~/emsdk/emsdk_env.sh  (see wasm/README.md)
set -e
cd "$(dirname "$0")/.."
if ! command -v em++ >/dev/null 2>&1; then
  echo "em++ not found. Run: source ~/emsdk/emsdk_env.sh" >&2
  exit 1
fi
mkdir -p web
em++ -O2 -std=c++17 -DYTDLP_NO_OPENSSL \
  -I src \
  src/aes.cpp src/webvtt.cpp src/infodict.cpp src/progress.cpp \
  wasm/bindings.cpp \
  --bind \
  -s MODULARIZE=1 \
  -s EXPORT_NAME=createYtdlpModule \
  -s ALLOW_MEMORY_GROWTH=1 \
  -s DISABLE_EXCEPTION_CATCHING=0 \
  -o web/ytdlp.js
ls -l web/ytdlp.js web/ytdlp.wasm
