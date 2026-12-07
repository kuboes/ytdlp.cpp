// Tests for plugins.py.
// Python oracle: test/test_plugins.py. The real Python testdata tree
// (test/testdata/yt_dlp_plugins) is reused for directory discovery;
// the loader is a fake that returns the same classes the .py files
// define (C++ cannot import Python modules).
#include "test_common.hpp"

#include <cstdlib>
#include <filesystem>
#include <fstream>

#include "options.hpp"
#include "plugins.hpp"

namespace fs = std::filesystem;
using namespace ytdlp;

namespace {

fs::path testdata_dir() {
    fs::path p = fs::absolute(__FILE__).parent_path() / ".." / ".." / "yt-dlp-src" / "test" /
                 "testdata";
    return p.lexically_normal();
}

// Fake loader: the classes the testdata .py files define.
std::vector<PluginClass> fake_loader(const std::string& module_name, const std::string&) {
    auto cls = [&](const std::string& name, std::optional<std::string> plugin_name = std::nullopt,
                   std::vector<std::string> all = {}) {
        return PluginClass{name, module_name, plugin_name, all};
    };
    if (module_name == "yt_dlp_plugins.extractor.normal") {
        return {cls("NormalPluginIE"), cls("_IgnoreUnderscorePluginIE")};
    }
    if (module_name == "yt_dlp_plugins.extractor._ignore") {
        return {cls("IgnorePluginIE")};
    }
    if (module_name == "yt_dlp_plugins.extractor.ignore") {
        return {cls("IgnoreNotInAllPluginIE", std::nullopt, {"InAllPluginIE"}),
                cls("InAllPluginIE", std::nullopt, {"InAllPluginIE"})};
    }
    if (module_name == "yt_dlp_plugins.extractor.override") {
        return {cls("OverrideGenericIE", "override")};
    }
    if (module_name == "yt_dlp_plugins.extractor.overridetwo") {
        return {cls("_UnderscoreOverrideGenericIE", "underscore-override")};
    }
    if (module_name == "yt_dlp_plugins.postprocessor.normal") {
        return {cls("NormalPluginPP")};
    }
    if (module_name == "yt_dlp_plugins.extractor.zipped") {
        return {cls("ZippedPluginIE")};
    }
    if (module_name == "yt_dlp_plugins.postprocessor.zipped") {
        return {cls("ZippedPluginPP")};
    }
    if (module_name == "yt_dlp_plugins.extractor.package") {
        return {cls("PackagePluginIE")};
    }
    return {};
}

uint32_t crc32_of(const std::string& data) {
    static uint32_t table[256];
    static bool ready = false;
    if (!ready) {
        for (uint32_t i = 0; i < 256; ++i) {
            uint32_t c = i;
            for (int k = 0; k < 8; ++k) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            table[i] = c;
        }
        ready = true;
    }
    uint32_t crc = 0xFFFFFFFFu;
    for (unsigned char c : data) crc = table[(crc ^ c) & 0xFF] ^ (crc >> 8);
    return crc ^ 0xFFFFFFFFu;
}

void put_u16(std::string& s, uint16_t v) {
    s += static_cast<char>(v & 0xFF);
    s += static_cast<char>((v >> 8) & 0xFF);
}
void put_u32(std::string& s, uint32_t v) {
    s += static_cast<char>(v & 0xFF);
    s += static_cast<char>((v >> 8) & 0xFF);
    s += static_cast<char>((v >> 16) & 0xFF);
    s += static_cast<char>((v >> 24) & 0xFF);
}

// Minimal stored (method 0) zip writer for the test.
void write_zip(const std::string& path, const std::vector<std::string>& names) {
    std::string local, central;
    std::vector<uint32_t> offsets;
    for (const auto& name : names) {
        offsets.push_back(static_cast<uint32_t>(local.size()));
        std::string content = "# plugin\n";
        local += "PK\x03\x04";
        put_u16(local, 20);
        put_u16(local, 0);
        put_u16(local, 0);
        put_u16(local, 0);
        put_u16(local, 0);
        put_u32(local, crc32_of(content));
        put_u32(local, static_cast<uint32_t>(content.size()));
        put_u32(local, static_cast<uint32_t>(content.size()));
        put_u16(local, static_cast<uint16_t>(name.size()));
        put_u16(local, 0);
        local += name;
        local += content;
    }
    for (size_t i = 0; i < names.size(); ++i) {
        central += "PK\x01\x02";
        put_u16(central, 20);
        put_u16(central, 20);
        put_u16(central, 0);
        put_u16(central, 0);
        put_u16(central, 0);
        put_u16(central, 0);
        put_u32(central, 0);
        put_u32(central, 0);
        put_u32(central, 0);
        put_u16(central, static_cast<uint16_t>(names[i].size()));
        put_u16(central, 0);
        put_u16(central, 0);
        put_u16(central, 0);
        put_u16(central, 0);
        put_u32(central, 0);
        put_u32(central, offsets[i]);
        central += names[i];
    }
    std::string eocd = "PK\x05\x06";
    put_u16(eocd, 0);
    put_u16(eocd, 0);
    put_u16(eocd, static_cast<uint16_t>(names.size()));
    put_u16(eocd, static_cast<uint16_t>(names.size()));
    put_u32(eocd, static_cast<uint32_t>(central.size()));
    put_u32(eocd, static_cast<uint32_t>(local.size()));
    put_u16(eocd, 0);
    std::ofstream out(path, std::ios::binary);
    out << local << central << eocd;
}

PluginSystem make_system() {
    PluginSystem sys(fake_loader);
    sys.set_sys_path({testdata_dir().string()});
    sys.register_plugin_spec(PluginSpec{"extractor", "IE", {}, {}});
    sys.register_plugin_spec(PluginSpec{"postprocessor", "PP", {}, {}});
    return sys;
}

}  // namespace

int main() {
    fs::path td = testdata_dir();
    CHECK(fs::is_directory(td / "yt_dlp_plugins" / "extractor"));

    // ---- directories() ----
    {
        PluginSystem sys = make_system();
        auto dirs = sys.directories();
        bool found = false;
        for (const auto& d : dirs) {
            if (d == (td / "yt_dlp_plugins").string()) found = true;
        }
        CHECK(found);
    }

    // ---- extractor classes (Python test_extractor_classes) ----
    {
        PluginSystem sys = make_system();
        auto plugins = sys.load_plugins("extractor");
        CHECK(plugins.count("NormalPluginIE"));
        CHECK(!plugins.count("IgnorePluginIE"));            // underscore module
        CHECK(!plugins.count("_IgnoreUnderscorePluginIE")); // underscore class
        CHECK(!plugins.count("IgnoreNotInAllPluginIE"));    // not in __all__
        CHECK(plugins.count("InAllPluginIE"));
        CHECK(!plugins.count("OverrideGenericIE"));          // PLUGIN_NAME set
        CHECK(!plugins.count("_UnderscoreOverrideGenericIE"));
        const auto& specs = sys.plugin_specs();
        CHECK(specs.at("extractor").plugin_destination.count("NormalPluginIE"));
        CHECK(specs.at("extractor").destination.count("NormalPluginIE"));
    }

    // ---- postprocessor classes ----
    {
        PluginSystem sys = make_system();
        auto plugins = sys.load_plugins("postprocessor");
        CHECK(plugins.count("NormalPluginPP"));
        CHECK_EQ(plugins.size(), 1u);
    }

    // ---- load_all_plugins ----
    {
        PluginSystem sys = make_system();
        sys.load_all_plugins();
        CHECK(sys.all_plugins_loaded);
        CHECK(sys.plugin_specs().at("extractor").destination.count("NormalPluginIE"));
        CHECK(sys.plugin_specs().at("postprocessor").destination.count("NormalPluginPP"));
    }

    // ---- no plugin dirs ----
    {
        PluginSystem sys = make_system();
        sys.plugin_dirs = {};
        sys.load_all_plugins();
        CHECK(sys.plugin_specs().at("extractor").destination.empty());
    }

    // ---- invalid plugin dir ----
    {
        PluginSystem sys = make_system();
        sys.plugin_dirs = {"invalid_dir_xyz"};
        CHECK_THROWS(sys.load_plugins("extractor"));
    }

    // ---- set plugin dirs (package module) ----
    {
        fs::path pkgdir = fs::temp_directory_path() / "ytdlp_plugin_packages";
        std::error_code ec;
        fs::remove_all(pkgdir, ec);
        fs::path pkg = pkgdir / "testpackage" / "yt_dlp_plugins" / "extractor" / "package";
        fs::create_directories(pkg);
        std::ofstream(pkg / "__init__.py") << "# package plugin\n";
        PluginSystem sys(fake_loader);
        sys.plugin_dirs = {pkgdir.string()};
        sys.register_plugin_spec(PluginSpec{"extractor", "IE", {}, {}});
        auto plugins = sys.load_plugins("extractor");
        CHECK(plugins.count("PackagePluginIE"));
        fs::remove_all(pkgdir, ec);
    }

    // ---- zipped modules ----
    {
        fs::path zipdir = fs::temp_directory_path() / "ytdlp_zipped_plugins";
        std::error_code ec;
        fs::remove_all(zipdir, ec);
        fs::create_directories(zipdir);
        std::string zip = (zipdir / "zipped_plugins.zip").string();
        write_zip(zip, {"yt_dlp_plugins/extractor/zipped.py",
                        "yt_dlp_plugins/postprocessor/zipped.py"});
        auto parents = dirs_in_zip(zip);
        CHECK(parents.count("yt_dlp_plugins/extractor"));
        CHECK(parents.count("yt_dlp_plugins/postprocessor"));
        CHECK(parents.count("yt_dlp_plugins"));
        CHECK(dirs_in_zip("/nonexistent.zip").empty());

        PluginSystem sys(fake_loader);
        sys.set_sys_path({zip});
        sys.register_plugin_spec(PluginSpec{"extractor", "IE", {}, {}});
        sys.register_plugin_spec(PluginSpec{"postprocessor", "PP", {}, {}});
        auto ie = sys.load_plugins("extractor");
        CHECK(ie.count("ZippedPluginIE"));
        auto pp = sys.load_plugins("postprocessor");
        CHECK(pp.count("ZippedPluginPP"));
        fs::remove_all(zipdir, ec);
    }

    // ---- register_plugin_spec is idempotent ----
    {
        PluginSystem sys(fake_loader);
        sys.register_plugin_spec(PluginSpec{"extractor", "IE", {}, {}});
        sys.register_plugin_spec(PluginSpec{"extractor", "IE", {}, {}});
        CHECK_EQ(sys.plugin_specs().size(), 1u);
    }

    // ---- config dir helpers ----
    {
        ::setenv("XDG_CONFIG_HOME", "/tmp/xdgconf", 1);
        auto dirs = get_user_config_dirs("yt-dlp", Env::from_real_environ());
        CHECK_EQ(dirs[0], "/tmp/xdgconf/yt-dlp");
        CHECK_EQ(get_system_config_dirs("yt-dlp")[0], "/etc/yt-dlp");
        ::unsetenv("XDG_CONFIG_HOME");
    }

    // ---- get_regular_classes directly ----
    {
        auto classes = PluginSystem::get_regular_classes(
            {PluginClass{"GoodIE", "m", std::nullopt, {}},
             PluginClass{"BadIE", "other", std::nullopt, {}},
             PluginClass{"_HiddenIE", "m", std::nullopt, {}},
             PluginClass{"OverrideIE", "m", "x", {}}},
            "m", "IE");
        CHECK_EQ(classes.size(), 1u);
        CHECK(classes.count("GoodIE"));
    }

    // ---- YTDLP_NO_PLUGINS skips loading ----
    {
        ::setenv("YTDLP_NO_PLUGINS", "1", 1);
        PluginSystem sys = make_system();
        CHECK(sys.load_plugins("extractor").empty());
        ::unsetenv("YTDLP_NO_PLUGINS");
    }

    return test_finish("plugins");
}
