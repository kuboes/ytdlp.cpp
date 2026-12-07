// Port of yt_dlp/postprocessor/movefilesafterdownload.py (53 lines).
// shutil.move is std::filesystem::rename with a copy+remove fallback
// for cross-volume moves (Python: os.rename cannot move between volumes).
#pragma once

#include <string>
#include <utility>
#include <vector>

#include "infodict.hpp"
#include "postprocessor.hpp"

namespace ytdlp {

class MoveFilesAfterDownloadPP : public PostProcessor {
public:
    explicit MoveFilesAfterDownloadPP(PpYdl* ydl = nullptr, bool downloaded = true);
    std::string pp_key() const override { return "MoveFiles"; }

    std::pair<std::vector<std::string>, Value> run_impl(Value info) override;

private:
    bool downloaded_;
};

// shutil.move equivalent: rename, falling back to copy+remove.
void move_file(const std::string& from, const std::string& to);

}  // namespace ytdlp
