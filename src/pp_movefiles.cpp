// Port of yt_dlp/postprocessor/movefilesafterdownload.py. See the header.
#include "pp_movefiles.hpp"

#include <filesystem>
#include <fstream>
#include <system_error>

namespace ytdlp {
namespace fs = std::filesystem;

void move_file(const std::string& from, const std::string& to) {
    std::error_code ec;
    fs::rename(from, to, ec);
    if (!ec) return;
    // Cross-device: copy + remove (shutil.move fallback).
    fs::copy_file(from, to, fs::copy_options::overwrite_existing, ec);
    if (ec) throw PostProcessingError("Unable to move file: " + ec.message());
    fs::remove(from, ec);
}

MoveFilesAfterDownloadPP::MoveFilesAfterDownloadPP(PpYdl* ydl, bool downloaded)
    : PostProcessor(ydl, "MoveFiles"), downloaded_(downloaded) {}

std::pair<std::vector<std::string>, Value> MoveFilesAfterDownloadPP::run_impl(Value info) {
    const Value* filepath_v = info.find("filepath");
    if (!filepath_v || !filepath_v->is_string()) {
        throw PostProcessingError("Missing 'filepath' in info dict");
    }
    std::string filepath = filepath_v->as_string();
    fs::path dl_path(filepath);
    std::string dl_dir = dl_path.parent_path().string();
    std::string dl_name = dl_path.filename().string();

    std::string finaldir = info.get_string("__finaldir", dl_dir);
    if (info.find("__finaldir") == nullptr || !info.find("__finaldir")->is_string()) {
        finaldir = dl_dir;
    }
    std::string finalpath = (fs::path(finaldir) / dl_name).string();

    Value* files_to_move = info.find("__files_to_move");
    if (downloaded_) {
        if (!files_to_move || !files_to_move->is_object()) {
            info.set("__files_to_move", Value::object({}));
            files_to_move = info.find("__files_to_move");
        }
        files_to_move->set(filepath, Value(finalpath));
    }

    bool overwrites = true;
    Value ow = get_param("overwrites", Value(true));
    if (ow.is_bool()) overwrites = ow.as_bool();

    auto make_newfilename = [&](const std::string& old) {
        return (fs::path(finaldir) / fs::path(old).filename()).string();
    };

    if (files_to_move && files_to_move->is_object()) {
        // Snapshot the map: run() mutates nothing here, but moving while
        // iterating the live object would be fragile.
        Value::Object entries = files_to_move->as_object();
        for (const auto& kv : entries) {
            std::string oldfile = kv.first;
            std::string newfile = kv.second.is_string() ? kv.second.as_string() : "";
            if (newfile.empty()) newfile = make_newfilename(oldfile);
            std::error_code ec;
            if (fs::equivalent(oldfile, newfile, ec) && !ec) continue;
            if (!fs::exists(oldfile)) {
                report_warning("File \"" + oldfile + "\" cannot be found");
                continue;
            }
            if (fs::exists(newfile)) {
                if (overwrites) {
                    report_warning("Replacing existing file \"" + newfile + "\"");
                    fs::remove(newfile, ec);
                } else {
                    report_warning("Cannot move file \"" + oldfile +
                                   "\" out of temporary directory since \"" + newfile +
                                   "\" already exists. ");
                    continue;
                }
            }
            try {
                fs::create_directories(fs::path(newfile).parent_path());
            } catch (const std::exception& e) {
                throw PostProcessingError(std::string("Unable to create directory: ") + e.what());
            }
            to_screen("Moving file \"" + oldfile + "\" to \"" + newfile + "\"");
            move_file(oldfile, newfile);
        }
    }

    info.set("filepath", Value(finalpath));
    return {{}, std::move(info)};
}

}  // namespace ytdlp
