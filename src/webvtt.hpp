// Port of yt_dlp/webvtt.py (HEAD 2dac3f3).
// Python strings are std::string holding UTF-8 bytes here (Python decodes
// the fragment as UTF-8 first). Timestamps are MPEG PES ticks (90 kHz),
// exactly as in Python (_parse_ts / _format_ts).
#pragma once
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

namespace ytdlp {

struct ParseError : std::runtime_error {
    size_t pos;
    ParseError(size_t p, const std::string& near)
        : std::runtime_error("Parse error at position " + std::to_string(p) + " (near " + near + ")"), pos(p) {}
};

enum class BlockKind { Magic, Style, Region, Comment, Cue };

struct Block {
    BlockKind kind;
    // Raw text, for Style/Region/Comment blocks (Block.write_into).
    std::string raw;
    // Magic fields
    std::optional<std::string> extra;
    std::optional<int64_t> mpegts, local;
    std::string meta;
    // Cue fields
    std::optional<std::string> id;
    int64_t start = 0, end = 0;
    std::optional<std::string> settings;
    std::string text;

    void write_into(std::string& out) const;
    // CueBlock only
    std::string as_json() const;
    static Block from_json(const std::string& json);
    bool hinges(const Block& other) const;
    bool operator==(const Block& other) const;
};

// parse_fragment: returns blocks in order; throws ParseError like Python.
std::vector<Block> parse_fragment(const std::string& frag_content);
std::vector<Block> parse_fragment_bytes(const std::vector<uint8_t>& frag_content);

// Helpers (mirroring Python module functions)
int64_t parse_ts_to_ticks(int64_t hours, int64_t minutes, int64_t seconds, int64_t millis);
std::string format_ts(int64_t ts_ticks);
std::string json_escape(const std::string& s);

} // namespace ytdlp
