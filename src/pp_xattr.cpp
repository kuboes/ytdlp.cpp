// Port of yt_dlp/postprocessor/xattrpp.py. See the header.
#include "pp_xattr.hpp"

#include <sys/stat.h>

namespace ytdlp {

const std::vector<std::pair<std::string, std::string>>& XAttrMetadataPP::xattr_mapping() {
    static const std::vector<std::pair<std::string, std::string>> kMapping = {
        {"user.xdg.referrer.url", "webpage_url"},
        {"user.dublincore.title", "title"},
        {"user.dublincore.date", "upload_date"},
        {"user.dublincore.contributor", "uploader"},
        {"user.dublincore.format", "format"},
        // Last: may get close to the xattr limits (e.g. 4kB on ext4).
        {"user.dublincore.description", "description"},
        {"com.apple.metadata:kMDItemWhereFroms", "webpage_url"},
    };
    return kMapping;
}

const std::string& XAttrMetadataPP::apple_plist_template() {
    static const std::string kTemplate =
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
        "<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" "
        "\"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n"
        "<plist version=\"1.0\">\n"
        "<array>\n"
        "\t<string>%s</string>\n"
        "</array>\n"
        "</plist>";
    return kTemplate;
}

XAttrMetadataPP::XAttrMetadataPP(PpYdl* ydl) : PostProcessor(ydl, "XAttrMetadata") {}

std::pair<std::vector<std::string>, Value> XAttrMetadataPP::run_impl(Value info) {
    std::string filepath = info.get_string("filepath");
    struct stat st {};
    if (::stat(filepath.c_str(), &st) != 0) {
        throw PostProcessingError("Cannot stat file: " + filepath);
    }
    double mtime = static_cast<double>(st.st_mtime);
    to_screen("Writing metadata to file's xattrs");
    for (const auto& [xattrname, infoname] : xattr_mapping()) {
        try {
            const Value* v = info.find(infoname);
            if (!v || !v->truthy()) continue;
            std::string value = v->is_string() ? v->as_string() : v->dump();
            if (infoname == "upload_date") {
                value = hyphenate_date(value);
            } else if (xattrname == "com.apple.metadata:kMDItemWhereFroms") {
                // Colon in xattr name throws errors on Windows/NTFS and Linux.
                continue;  // darwin-only in Python
            }
            write_xattr(filepath, xattrname,
                        std::vector<uint8_t>(value.begin(), value.end()));
        } catch (const XAttrUnavailableError& e) {
            throw PostProcessingError(e.what());
        } catch (const XAttrMetadataError& e) {
            if (e.reason == "NO_SPACE") {
                report_warning("There's no disk space left, disk quota exceeded or filesystem "
                               "xattr limit exceeded. Extended attribute \"" +
                               xattrname + "\" was not written.");
            } else if (e.reason == "VALUE_TOO_LONG") {
                report_warning("Unable to write extended attribute \"" + xattrname +
                               "\" due to too long values.");
            } else {
                throw PostProcessingError(
                    "This filesystem doesn't support extended attributes. "
                    "You may have to enable them in your \"/etc/fstab\"");
            }
        }
    }
    try_utime(filepath, mtime, mtime);
    return {{}, std::move(info)};
}

}  // namespace ytdlp
