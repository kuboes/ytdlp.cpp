// Embind surface for ytdlp.cpp in the browser.
//
// Phase 1 (2026-12-07): the modules that are ported and pure so far —
// aes, webvtt, progress. More modules are added here as the port lands
// them; the end goal is the whole of ytdlp.cpp (see wasm/README.md).
// Strings cross the boundary as UTF-8; binary data as lowercase hex.
// C++ exceptions (bad tag, bad padding mode, WebVTT ParseError) surface
// in JS as thrown errors.
#include <emscripten/bind.h>
#include <cstdint>
#include <string>
#include <vector>

#include "aes.hpp"
#include "infodict.hpp"
#include "progress.hpp"
#include "webvtt.hpp"

using namespace ytdlp;
using namespace emscripten;

namespace {

Bytes from_hex(const std::string& h) {
    auto hexval = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        throw std::invalid_argument("bad hex");
    };
    if (h.size() % 2) throw std::invalid_argument("odd hex length");
    Bytes out;
    out.reserve(h.size() / 2);
    for (size_t i = 0; i < h.size(); i += 2)
        out.push_back((uint8_t)((hexval(h[i]) << 4) | hexval(h[i + 1])));
    return out;
}

std::string to_hex(const Bytes& b) {
    static const char* d = "0123456789abcdef";
    std::string out;
    out.reserve(b.size() * 2);
    for (uint8_t x : b) { out += d[x >> 4]; out += d[x & 15]; }
    return out;
}

std::string bytes_to_string(const Bytes& b) {
    return std::string(b.begin(), b.end());
}

Bytes string_to_bytes(const std::string& s) {
    return Bytes(s.begin(), s.end());
}

std::string aes_cbc_encrypt_hex(const std::string& text, const std::string& key_hex,
                                const std::string& iv_hex, const std::string& mode) {
    return to_hex(aes_cbc_encrypt_bytes(string_to_bytes(text), from_hex(key_hex),
                                        from_hex(iv_hex), mode));
}
// Hex-in variants: binary-safe (a JS string round-trips through UTF-8,
// so raw bytes must travel as hex, not as a string).
std::string aes_cbc_encrypt_bytes_hex(const std::string& data_hex, const std::string& key_hex,
                                      const std::string& iv_hex, const std::string& mode) {
    return to_hex(aes_cbc_encrypt_bytes(from_hex(data_hex), from_hex(key_hex),
                                        from_hex(iv_hex), mode));
}
std::string aes_cbc_decrypt_hex(const std::string& cipher_hex, const std::string& key_hex,
                                const std::string& iv_hex) {
    return bytes_to_string(aes_cbc_decrypt_bytes(from_hex(cipher_hex), from_hex(key_hex),
                                                 from_hex(iv_hex)));
}
// Binary-safe variants: decrypted bytes as hex (UTF-8 string return would
// mangle non-text bytes). Same for CTR/ECB/GCM and decrypt_text.
std::string aes_cbc_decrypt_bytes_hex(const std::string& cipher_hex, const std::string& key_hex,
                                      const std::string& iv_hex) {
    return to_hex(aes_cbc_decrypt_bytes(from_hex(cipher_hex), from_hex(key_hex),
                                        from_hex(iv_hex)));
}
std::string aes_ctr_encrypt_hex(const std::string& text, const std::string& key_hex,
                                const std::string& iv_hex) {
    return to_hex(aes_ctr_encrypt(string_to_bytes(text), from_hex(key_hex), from_hex(iv_hex)));
}
std::string aes_ctr_encrypt_bytes_hex(const std::string& data_hex, const std::string& key_hex,
                                      const std::string& iv_hex) {
    return to_hex(aes_ctr_encrypt(from_hex(data_hex), from_hex(key_hex), from_hex(iv_hex)));
}
std::string aes_ctr_decrypt_hex(const std::string& cipher_hex, const std::string& key_hex,
                                const std::string& iv_hex) {
    return bytes_to_string(aes_ctr_decrypt(from_hex(cipher_hex), from_hex(key_hex), from_hex(iv_hex)));
}
std::string aes_ctr_decrypt_bytes_hex(const std::string& cipher_hex, const std::string& key_hex,
                                      const std::string& iv_hex) {
    return to_hex(aes_ctr_decrypt(from_hex(cipher_hex), from_hex(key_hex), from_hex(iv_hex)));
}
std::string aes_ecb_encrypt_hex(const std::string& text, const std::string& key_hex) {
    return to_hex(aes_ecb_encrypt(string_to_bytes(text), from_hex(key_hex)));
}
std::string aes_ecb_encrypt_bytes_hex(const std::string& data_hex, const std::string& key_hex) {
    return to_hex(aes_ecb_encrypt(from_hex(data_hex), from_hex(key_hex)));
}
std::string aes_ecb_decrypt_hex(const std::string& cipher_hex, const std::string& key_hex) {
    return bytes_to_string(aes_ecb_decrypt(from_hex(cipher_hex), from_hex(key_hex)));
}
std::string aes_ecb_decrypt_bytes_hex(const std::string& cipher_hex, const std::string& key_hex) {
    return to_hex(aes_ecb_decrypt(from_hex(cipher_hex), from_hex(key_hex)));
}
std::string aes_gcm_decrypt_hex(const std::string& cipher_hex, const std::string& key_hex,
                                const std::string& tag_hex, const std::string& nonce_hex) {
    return bytes_to_string(aes_gcm_decrypt_and_verify_bytes(
        from_hex(cipher_hex), from_hex(key_hex), from_hex(tag_hex), from_hex(nonce_hex)));
}
std::string aes_gcm_decrypt_bytes_hex(const std::string& cipher_hex, const std::string& key_hex,
                                      const std::string& tag_hex, const std::string& nonce_hex) {
    return to_hex(aes_gcm_decrypt_and_verify_bytes(
        from_hex(cipher_hex), from_hex(key_hex), from_hex(tag_hex), from_hex(nonce_hex)));
}
std::string aes_decrypt_text_js(const std::string& data_b64, const std::string& password,
                                int key_size_bytes) {
    return bytes_to_string(aes_decrypt_text(data_b64, password, key_size_bytes));
}

// WebVTT: one JSON object per block. Cues carry ticks (90 kHz, as in
// Python) plus formatted timestamps; other blocks carry their raw text.
std::string webvtt_parse_json(const std::string& fragment) {
    auto blocks = parse_fragment(fragment);
    std::string out = "[";
    bool first = true;
    for (const auto& b : blocks) {
        if (!first) out += ",";
        first = false;
        out += "{";
        const char* kind = "?";
        switch (b.kind) {
            case BlockKind::Magic: kind = "magic"; break;
            case BlockKind::Style: kind = "style"; break;
            case BlockKind::Region: kind = "region"; break;
            case BlockKind::Comment: kind = "comment"; break;
            case BlockKind::Cue: kind = "cue"; break;
        }
        out += "\"kind\":" + json_escape(kind);
        if (b.kind == BlockKind::Cue) {
            out += ",\"id\":"; out += b.id ? json_escape(*b.id) : "null";
            out += ",\"start\":" + std::to_string(b.start);
            out += ",\"end\":" + std::to_string(b.end);
            out += ",\"start_ts\":" + json_escape(format_ts(b.start));
            out += ",\"end_ts\":" + json_escape(format_ts(b.end));
            out += ",\"settings\":"; out += b.settings ? json_escape(*b.settings) : "null";
            out += ",\"text\":" + json_escape(b.text);
        } else {
            out += ",\"raw\":" + json_escape(b.raw);
            if (b.mpegts) out += ",\"mpegts\":" + std::to_string(*b.mpegts);
            if (b.local) out += ",\"local\":" + std::to_string(*b.local);
            if (b.extra) out += ",\"extra\":" + json_escape(*b.extra);
        }
        out += "}";
    }
    out += "]";
    return out;
}

std::string webvtt_format_ts(int64_t ticks) { return format_ts(ticks); }

double opt_or(const std::optional<double>& v, double fallback) {
    return v.has_value() ? *v : fallback;
}

} // namespace

EMSCRIPTEN_BINDINGS(ytdlp) {
    function("aes_cbc_encrypt_hex", &aes_cbc_encrypt_hex);
    function("aes_cbc_encrypt_bytes_hex", &aes_cbc_encrypt_bytes_hex);
    function("aes_cbc_decrypt_hex", &aes_cbc_decrypt_hex);
    function("aes_cbc_decrypt_bytes_hex", &aes_cbc_decrypt_bytes_hex);
    function("aes_ctr_encrypt_hex", &aes_ctr_encrypt_hex);
    function("aes_ctr_encrypt_bytes_hex", &aes_ctr_encrypt_bytes_hex);
    function("aes_ctr_decrypt_hex", &aes_ctr_decrypt_hex);
    function("aes_ctr_decrypt_bytes_hex", &aes_ctr_decrypt_bytes_hex);
    function("aes_ecb_encrypt_hex", &aes_ecb_encrypt_hex);
    function("aes_ecb_encrypt_bytes_hex", &aes_ecb_encrypt_bytes_hex);
    function("aes_ecb_decrypt_hex", &aes_ecb_decrypt_hex);
    function("aes_ecb_decrypt_bytes_hex", &aes_ecb_decrypt_bytes_hex);
    function("aes_gcm_decrypt_hex", &aes_gcm_decrypt_hex);
    function("aes_gcm_decrypt_bytes_hex", &aes_gcm_decrypt_bytes_hex);
    function("aes_decrypt_text", &aes_decrypt_text_js);
    function("webvtt_parse_json", &webvtt_parse_json);
    function("webvtt_format_ts", &webvtt_format_ts);

    class_<ProgressCalculator>("ProgressCalculator")
        .constructor<int64_t>()
        .function("downloaded", &ProgressCalculator::downloaded)
        .function("elapsed", &ProgressCalculator::elapsed)
        .function("update", +[](ProgressCalculator& p, int64_t size) { p.update(size); })
        .function("update_none", +[](ProgressCalculator& p) { p.update(std::nullopt); })
        .function("speed", +[](const ProgressCalculator& p) {
            return opt_or(p.speed().value(), -1.0); })
        .function("speed_smooth", +[](const ProgressCalculator& p) {
            return opt_or(p.speed().smooth(), -1.0); })
        .function("eta", +[](const ProgressCalculator& p) {
            return opt_or(p.eta().value(), -1.0); })
        .function("eta_smooth", +[](const ProgressCalculator& p) {
            return opt_or(p.eta().smooth(), -1.0); })
        .function("total", +[](const ProgressCalculator& p) {
            auto t = p.total(); return t.has_value() ? (double)*t : -1.0; })
        .function("set_total", +[](ProgressCalculator& p, double v) {
            p.set_total(v < 0 ? std::nullopt : std::optional<int64_t>((int64_t)v)); });
}
