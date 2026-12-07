#!/usr/bin/env python3
"""Generate src/iso639_map.hpp from yt-dlp's ISO639Utils._lang_map."""
import re
from pathlib import Path

root = Path(__file__).resolve().parent.parent
src = (root.parent / 'yt-dlp-src/yt_dlp/utils/_utils.py').read_text()
m = re.search(r"_lang_map = \{(.*?)\n    \}", src, re.S)
pairs = re.findall(r"'([a-z]{2,3})': '([a-z]{3})'", m.group(1))
out = root / 'src/iso639_map.hpp'
with open(out, 'w') as f:
    f.write("// ISO 639-1 -> ISO 639-2/T map, generated from yt_dlp/utils/_utils.py\n")
    f.write("// (ISO639Utils._lang_map) by scripts/gen_iso639_map.py. Do not edit by hand.\n")
    f.write("#pragma once\n\n#include <map>\n#include <string>\n\nnamespace ytdlp {\n\n")
    f.write("inline const std::map<std::string, std::string>& iso639_lang_map() {\n")
    f.write("    static const std::map<std::string, std::string> kMap = {\n")
    for k, v in pairs:
        f.write(f"        {{\"{k}\", \"{v}\"}},\n")
    f.write("    };\n    return kMap;\n}\n\n")
    f.write("// ISO639Utils.short2long(code): 639-1 -> 639-2/T (first 2 chars).\n")
    f.write("inline std::string iso639_short2long(const std::string& code) {\n")
    f.write("    if (code.size() < 2) return \"\";\n")
    f.write("    auto it = iso639_lang_map().find(code.substr(0, 2));\n")
    f.write("    return it == iso639_lang_map().end() ? std::string() : it->second;\n}\n\n")
    f.write("// ISO639Utils.long2short(code): 639-2/T -> 639-1 (linear scan).\n")
    f.write("inline std::string iso639_long2short(const std::string& code) {\n")
    f.write("    for (const auto& kv : iso639_lang_map()) {\n")
    f.write("        if (kv.second == code) return kv.first;\n    }\n")
    f.write("    return \"\";\n}\n\n}  // namespace ytdlp\n")
print(f"{len(pairs)} pairs -> {out}")
