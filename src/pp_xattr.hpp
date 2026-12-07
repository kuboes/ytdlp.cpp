// Port of yt_dlp/postprocessor/xattrpp.py (79 lines).
// XATTR_MAPPING order is kept (description last, as in Python, because
// of the 4kB ext4 limit). write_xattr() in postprocessor.cpp wraps
// setxattr(2); the Windows ADS path and the setfattr/xattr binary
// fallback are not applicable to this POSIX-only port (see README).
#pragma once

#include <string>
#include <utility>
#include <vector>

#include "infodict.hpp"
#include "postprocessor.hpp"

namespace ytdlp {

class XAttrMetadataPP : public PostProcessor {
public:
    explicit XAttrMetadataPP(PpYdl* ydl = nullptr);

    std::pair<std::vector<std::string>, Value> run_impl(Value info) override;

    static const std::vector<std::pair<std::string, std::string>>& xattr_mapping();
    static const std::string& apple_plist_template();
};

}  // namespace ytdlp
