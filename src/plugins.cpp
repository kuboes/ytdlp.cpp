// Port of yt_dlp/plugins.py. See the header.
#include "plugins.hpp"

#include "options.hpp"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <unistd.h>

namespace ytdlp {
namespace fs = std::filesystem;

namespace {

std::vector<std::string> dedup_keep_order(const std::vector<std::string>& items) {
    std::vector<std::string> out;
    for (const auto& x : items) {
        if (std::find(out.begin(), out.end(), x) == out.end()) out.push_back(x);
    }
    return out;
}

bool ends_with(const std::string& s, const std::string& suffix) {
    return s.size() >= suffix.size() &&
           s.compare(s.size() - suffix.size(), suffix.size(), suffix) == 0;
}

std::vector<std::string> split_dots(const std::string& s) {
    std::vector<std::string> out;
    size_t start = 0;
    while (true) {
        size_t dot = s.find('.', start);
        if (dot == std::string::npos) {
            out.push_back(s.substr(start));
            break;
        }
        out.push_back(s.substr(start, dot - start));
        start = dot + 1;
    }
    return out;
}

std::string join_path(const std::vector<std::string>& parts) {
    std::string out;
    for (size_t i = 0; i < parts.size(); ++i) {
        if (i) out += '/';
        out += parts[i];
    }
    return out;
}

uint16_t read_u16(const std::vector<uint8_t>& d, size_t off) {
    return static_cast<uint16_t>(d[off] | (d[off + 1] << 8));
}

uint32_t read_u32(const std::vector<uint8_t>& d, size_t off) {
    return static_cast<uint32_t>(d[off]) | (static_cast<uint32_t>(d[off + 1]) << 8) |
           (static_cast<uint32_t>(d[off + 2]) << 16) |
           (static_cast<uint32_t>(d[off + 3]) << 24);
}

}  // namespace

std::set<std::string> dirs_in_zip(const std::string& archive) {
    std::ifstream in(archive, std::ios::binary);
    if (!in) return {};
    std::vector<uint8_t> data((std::istreambuf_iterator<char>(in)),
                              std::istreambuf_iterator<char>());
    // Find the End Of Central Directory record (scan the tail).
    size_t eocd = std::string::npos;
    size_t scan_from = data.size() > 65557 ? data.size() - 65557 : 0;
    for (size_t i = data.size(); i >= 4; --i) {
        if (data[i - 4] == 0x50 && data[i - 3] == 0x4B && data[i - 2] == 0x05 &&
            data[i - 1] == 0x06) {
            eocd = i - 4;
            break;
        }
        if (i - 4 <= scan_from) break;
    }
    if (eocd == std::string::npos || eocd + 22 > data.size()) return {};
    uint16_t total = read_u16(data, eocd + 10);
    uint32_t cd_offset = read_u32(data, eocd + 16);
    std::set<std::string> out;
    size_t p = cd_offset;
    for (uint16_t n = 0; n < total; ++n) {
        if (p + 46 > data.size()) break;
        if (read_u32(data, p) != 0x02014b50) break;
        uint16_t name_len = read_u16(data, p + 28);
        uint16_t extra_len = read_u16(data, p + 30);
        uint16_t comment_len = read_u16(data, p + 32);
        if (p + 46 + name_len > data.size()) break;
        std::string name(data.begin() + static_cast<long>(p + 46),
                         data.begin() + static_cast<long>(p + 46 + name_len));
        // Parents of the entry (Path(file).parents, excluding '.').
        std::string cur = name;
        while (true) {
            size_t slash = cur.rfind('/');
            if (slash == std::string::npos) break;
            cur = cur.substr(0, slash);
            if (!cur.empty()) out.insert(cur);
        }
        p += 46 + name_len + extra_len + comment_len;
    }
    return out;
}

std::vector<std::string> zip_namelist(const std::string& archive) {
    std::ifstream in(archive, std::ios::binary);
    if (!in) return {};
    std::vector<uint8_t> data((std::istreambuf_iterator<char>(in)),
                              std::istreambuf_iterator<char>());
    size_t eocd = std::string::npos;
    size_t scan_from = data.size() > 65557 ? data.size() - 65557 : 0;
    for (size_t i = data.size(); i >= 4; --i) {
        if (data[i - 4] == 0x50 && data[i - 3] == 0x4B && data[i - 2] == 0x05 &&
            data[i - 1] == 0x06) {
            eocd = i - 4;
            break;
        }
        if (i - 4 <= scan_from) break;
    }
    if (eocd == std::string::npos || eocd + 22 > data.size()) return {};
    uint16_t total = read_u16(data, eocd + 10);
    uint32_t cd_offset = read_u32(data, eocd + 16);
    std::vector<std::string> out;
    size_t p = cd_offset;
    for (uint16_t n = 0; n < total; ++n) {
        if (p + 46 > data.size()) break;
        if (read_u32(data, p) != 0x02014b50) break;
        uint16_t name_len = read_u16(data, p + 28);
        uint16_t extra_len = read_u16(data, p + 30);
        uint16_t comment_len = read_u16(data, p + 32);
        if (p + 46 + name_len > data.size()) break;
        out.emplace_back(data.begin() + static_cast<long>(p + 46),
                         data.begin() + static_cast<long>(p + 46 + name_len));
        p += 46 + name_len + extra_len + comment_len;
    }
    return out;
}

PluginSystem::PluginSystem()
    : executable_path_(get_executable_path(Env::from_real_environ())) {
    const char* base = __FILE__;
    base_package_path_ = fs::path(base).parent_path().parent_path().string();
}

void PluginSystem::register_plugin_spec(PluginSpec spec) {
    if (specs_.find(spec.module_name) == specs_.end()) {
        specs_.emplace(spec.module_name, std::move(spec));
    }
}

std::vector<std::string> PluginSystem::candidate_plugin_paths(const std::string& candidate) {
    fs::path p(candidate);
    std::error_code ec;
    if (!fs::is_directory(p, ec)) {
        throw std::invalid_argument("Invalid plugin directory: " + candidate);
    }
    std::vector<std::string> out;
    for (const auto& entry : fs::directory_iterator(p, ec)) {
        out.push_back(entry.path().string());
    }
    return out;
}

std::vector<std::string> PluginSystem::default_plugin_paths() const {
    std::vector<std::string> roots;
    auto add_roots = [&](const std::vector<std::string>& dirs, const std::string& folder) {
        for (const auto& d : dedup_keep_order(dirs)) {
            if (d == base_package_path_) continue;
            std::error_code ec;
            fs::path dir = fs::path(d) / folder;
            if (!fs::is_directory(dir, ec)) continue;
            for (const auto& entry : fs::directory_iterator(dir, ec)) {
                roots.push_back(entry.path().string());
            }
        }
    };
    // yt-dlp config folders: <dir>/plugins
    Env env = Env::from_real_environ();
    std::vector<std::string> cfg;
    for (const auto& d : get_user_config_dirs("yt-dlp", env)) cfg.push_back(d);
    for (const auto& d : get_system_config_dirs("yt-dlp")) cfg.push_back(d);
    add_roots(cfg, "plugins");
    // yt-dlp-plugins folders
    std::vector<std::string> plug;
    plug.push_back(executable_path_);
    for (const auto& d : get_user_config_dirs("", env)) plug.push_back(d);
    for (const auto& d : get_system_config_dirs("")) plug.push_back(d);
    add_roots(plug, "yt-dlp-plugins");
    // PYTHONPATH directories (sys.path, minus the base package path)
    for (const auto& p : sys_path_) {
        if (p == base_package_path_) continue;
        roots.push_back(p);
    }
    return roots;
}

std::vector<std::string> PluginSystem::search_locations(const std::string& fullname) const {
    std::vector<std::string> parts = split_dots(fullname);
    std::vector<std::string> out;
    for (const auto& candidate : plugin_dirs) {
        std::vector<std::string> locations;
        if (candidate == "default") {
            locations = default_plugin_paths();
        } else {
            locations = candidate_plugin_paths(candidate);
        }
        for (const auto& path : dedup_keep_order(locations)) {
            fs::path cand = fs::path(path) / join_path(parts);
            std::error_code ec;
            try {
                if (fs::is_directory(cand, ec)) {
                    out.push_back(cand.string());
                } else if ((ends_with(path, ".zip") || ends_with(path, ".egg") ||
                            ends_with(path, ".whl")) &&
                           fs::is_regular_file(path, ec)) {
                    if (dirs_in_zip(path).count(join_path(parts))) {
                        out.push_back(cand.string());
                    }
                }
            } catch (const std::exception&) {
                std::cerr << "Permission error while accessing modules in \"" << path << "\"\n";
            }
        }
    }
    return dedup_keep_order(out);
}

std::vector<std::string> PluginSystem::find_spec(const std::string& fullname) const {
    std::vector<std::string> locs = search_locations(fullname);
    if (locs.empty()) throw ModuleNotFoundError(fullname);
    return locs;
}

void PluginSystem::invalidate_caches() {
    // dirs_in_zip has no cache in this port (re-read each time).
}

std::vector<std::string> PluginSystem::directories() const {
    try {
        return find_spec(kPluginPackageName);
    } catch (const ModuleNotFoundError&) {
        return {};
    }
}

std::vector<PluginSystem::ModuleRef> PluginSystem::iter_modules(
    const std::string& subpackage) const {
    std::vector<ModuleRef> out;
    std::string fullname = std::string(kPluginPackageName) + "." + subpackage;
    std::vector<std::string> locs;
    try {
        locs = find_spec(fullname);
    } catch (const ModuleNotFoundError&) {
        return out;
    }
    for (const auto& loc : locs) {
        std::error_code ec;
        if (!fs::is_directory(loc, ec)) {
            // Zip location: the loc is '<zip>/yt_dlp_plugins/<sub>'.
            std::string suffix = "/" + std::string(kPluginPackageName) + "/" + subpackage;
            if (ends_with(loc, suffix)) {
                std::string zip = loc.substr(0, loc.size() - suffix.size());
                std::string prefix = std::string(kPluginPackageName) + "/" + subpackage + "/";
                for (const auto& name : zip_namelist(zip)) {
                    if (name.rfind(prefix, 0) != 0) continue;
                    std::string rest = name.substr(prefix.size());
                    if (rest.empty() || rest.find('/') != std::string::npos) continue;
                    if (ends_with(rest, ".py")) {
                        out.push_back({fullname + "." + rest.substr(0, rest.size() - 3),
                                       zip + "!" + name});
                    }
                }
            }
            continue;
        }
        for (const auto& entry : fs::directory_iterator(loc, ec)) {
            fs::path p = entry.path();
            std::string stem = p.stem().string();
            if (p.extension() == ".py") {
                out.push_back({fullname + "." + stem, p.string()});
            } else if (entry.is_directory(ec) &&
                       fs::exists(p / "__init__.py", ec)) {
                out.push_back({fullname + "." + p.filename().string(), p.string()});
            }
        }
    }
    return out;
}

std::map<std::string, PluginClass> PluginSystem::get_regular_classes(
    const std::vector<PluginClass>& classes, const std::string& module_name,
    const std::string& suffix) {
    std::map<std::string, PluginClass> out;
    for (const auto& cls : classes) {
        if (cls.name.size() < suffix.size() ||
            cls.name.compare(cls.name.size() - suffix.size(), suffix.size(), suffix) != 0) {
            continue;
        }
        if (cls.module_name.rfind(module_name, 0) != 0) continue;
        if (!cls.name.empty() && cls.name[0] == '_') continue;
        if (!cls.all.empty() &&
            std::find(cls.all.begin(), cls.all.end(), cls.name) == cls.all.end()) {
            continue;
        }
        if (cls.plugin_name.has_value()) continue;
        out[cls.name] = cls;
    }
    return out;
}

std::map<std::string, PluginClass> PluginSystem::load_plugins(const std::string& module_name) {
    auto spec_it = specs_.find(module_name);
    if (spec_it == specs_.end()) return {};
    PluginSpec& spec = spec_it->second;
    std::map<std::string, PluginClass> regular;
    const char* no_plugins = std::getenv("YTDLP_NO_PLUGINS");
    if ((no_plugins && *no_plugins) || plugin_dirs.empty()) return regular;

    for (const auto& mod : iter_modules(module_name)) {
        std::vector<std::string> parts = split_dots(mod.module_name);
        bool underscore = false;
        for (const auto& part : parts) {
            if (!part.empty() && part[0] == '_') underscore = true;
        }
        if (underscore) continue;
        try {
            if (!loader_) continue;
            std::vector<PluginClass> classes = loader_(mod.module_name, mod.path);
            for (const auto& [name, cls] :
                 get_regular_classes(classes, mod.module_name, spec.suffix)) {
                regular[name] = cls;
            }
        } catch (const std::exception& e) {
            std::cerr << "Error while importing module '" << mod.module_name << "'\n"
                      << e.what() << "\n";
            continue;
        }
    }

    // Compat: old plugin system using __init__.py next to the executable.
    if (std::find(plugin_dirs.begin(), plugin_dirs.end(), "default") != plugin_dirs.end()) {
        fs::path compat =
            fs::path(executable_path_) / kCompatPluginPackageName / module_name / "__init__.py";
        std::error_code ec;
        if (loader_ && fs::exists(compat, ec)) {
            try {
                std::string mod_name = std::string(kCompatPluginPackageName) + "." + module_name;
                std::vector<PluginClass> classes = loader_(mod_name, compat.string());
                for (const auto& [name, cls] :
                     get_regular_classes(classes, mod_name, spec.suffix)) {
                    regular[name] = cls;
                }
            } catch (const std::exception& e) {
                std::cerr << "Error while importing module '" << module_name << "'\n"
                          << e.what() << "\n";
            }
        }
    }

    spec.plugin_destination = regular;
    // Prepend to the main lookup (merge_dicts: regular wins).
    for (const auto& [k, v] : spec.destination) {
        if (regular.find(k) == regular.end()) regular[k] = v;
    }
    spec.destination = regular;
    return regular;
}

void PluginSystem::load_all_plugins() {
    for (const auto& [name, spec] : specs_) {
        (void)spec;
        load_plugins(name);
    }
    all_plugins_loaded = true;
}

}  // namespace ytdlp
