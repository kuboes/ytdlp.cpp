// Port of yt_dlp/plugins.py (247 lines).
// Python's import machinery cannot exist in C++: a plugin here is a
// loadable module file, and the actual loading is injected through
// ModuleLoader (a host may dlopen a .so or embed an interpreter; the
// default loader loads nothing). Everything else — directory discovery,
// zip inspection, module enumeration, class filtering, registry merging
// — is ported. Differences from Python (deliberate):
//  - PluginSpec.destination / plugin_destination are registries owned
//    by PluginSystem (no globals module); register/load are methods.
//  - load_plugins() calls the injected ModuleLoader per module file
//    instead of importlib; loader exceptions are reported and skipped.
//  - dirs_in_zip() reads only the zip central directory (no extraction).
//  - get_regular_classes() works on PluginClass descriptors returned by
//    the loader (name / module / PLUGIN_NAME / __all__).
#pragma once

#include <functional>
#include <map>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

namespace ytdlp {

inline constexpr const char* kPluginPackageName = "yt_dlp_plugins";
inline constexpr const char* kCompatPluginPackageName = "ytdlp_plugins";

class ModuleNotFoundError : public std::runtime_error {
public:
    explicit ModuleNotFoundError(const std::string& msg) : std::runtime_error(msg) {}
};

// One class found in a plugin module.
struct PluginClass {
    std::string name;        // class name, e.g. 'NormalPluginIE'
    std::string module_name; // module it was defined in
    // PLUGIN_NAME: set for override plugins (excluded from regular).
    std::optional<std::string> plugin_name;
    // The module's __all__ when defined; empty = no __all__.
    std::vector<std::string> all;
};

// Loads one module file, returns its classes. Throws on load failure.
using ModuleLoader =
    std::function<std::vector<PluginClass>(const std::string& module_name,
                                           const std::string& path)>;

struct PluginSpec {
    std::string module_name;  // e.g. 'extractor'
    std::string suffix;       // e.g. 'IE'
    // Registries (destination / plugin_destination in Python).
    std::map<std::string, PluginClass> destination;
    std::map<std::string, PluginClass> plugin_destination;
};

// Config dir helpers live in options.hpp (get_user_config_dirs /
// get_system_config_dirs / get_executable_path, utils/_utils.py ports).
class PluginSystem {
public:
    PluginSystem();
    explicit PluginSystem(ModuleLoader loader) : loader_(std::move(loader)) {}

    // plugin_dirs (globals.plugin_dirs): default {'default'}.
    std::vector<std::string> plugin_dirs = {"default"};
    bool all_plugins_loaded = false;

    void set_loader(ModuleLoader loader) { loader_ = std::move(loader); }
    void set_sys_path(std::vector<std::string> paths) { sys_path_ = std::move(paths); }
    void set_executable_path(const std::string& p) { executable_path_ = p; }

    void register_plugin_spec(PluginSpec spec);
    const std::map<std::string, PluginSpec>& plugin_specs() const { return specs_; }

    // default_plugin_paths(): config dirs + exe dir + sys.path,
    // with the base package path filtered out.
    std::vector<std::string> default_plugin_paths() const;
    // candidate_plugin_paths(candidate): iterdir; throws invalid_argument
    // when the candidate is not a directory.
    static std::vector<std::string> candidate_plugin_paths(const std::string& candidate);

    // PluginFinder.search_locations(fullname): candidate locations for a
    // dotted package name, deduped in order.
    std::vector<std::string> search_locations(const std::string& fullname) const;
    // find_spec(fullname): search locations, or ModuleNotFoundError.
    std::vector<std::string> find_spec(const std::string& fullname) const;
    void invalidate_caches();

    // directories(): search locations of the yt_dlp_plugins package.
    std::vector<std::string> directories() const;

    struct ModuleRef {
        std::string module_name;  // e.g. 'yt_dlp_plugins.extractor.normal'
        std::string path;         // file path, or 'zip_path!inner' for zips
    };
    // iter_modules(subpackage): modules under the namespace subpackage.
    std::vector<ModuleRef> iter_modules(const std::string& subpackage) const;

    // get_regular_classes(): suffix / module / underscore / __all__ /
    // PLUGIN_NAME filtering.
    static std::map<std::string, PluginClass> get_regular_classes(
        const std::vector<PluginClass>& classes, const std::string& module_name,
        const std::string& suffix);

    // load_plugins(spec): returns the regular classes found.
    std::map<std::string, PluginClass> load_plugins(const std::string& module_name);
    void load_all_plugins();

private:
    ModuleLoader loader_;
    std::map<std::string, PluginSpec> specs_;
    std::vector<std::string> sys_path_;
    std::string executable_path_;
    std::string base_package_path_;
};

// dirs_in_zip(archive): parent dirs of every entry in the zip, as
// POSIX-style paths (central directory only). Empty on missing file.
std::set<std::string> dirs_in_zip(const std::string& archive);
// zip_namelist(archive): entry names in order (central directory only).
std::vector<std::string> zip_namelist(const std::string& archive);

}  // namespace ytdlp
