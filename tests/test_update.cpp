// Tests for update (port of yt_dlp/update.py).
// Python has no dedicated test_update.py, so expected values were
// captured by running the Python pure functions and query_update() with
// a fake urlopen first (see the task notes), then pinned here.
#include "test_common.hpp"
#include "../src/update.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fstream>
#include <map>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

using namespace ytdlp;

static bool contains(const std::string& s, const std::string& sub) {
    return s.find(sub) != std::string::npos;
}

static std::vector<uint8_t> bytes_of(const std::string& s) {
    return std::vector<uint8_t>(s.begin(), s.end());
}

static std::string today_version() {
    std::time_t now = std::time(nullptr);
    std::tm utc{};
    ::gmtime_r(&now, &utc);
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%04d.%02d.%02d", utc.tm_year + 1900, utc.tm_mon + 1,
                  utc.tm_mday);
    return buf;
}

// Fake Downloader: canned routes, canned HTTP errors, records requests.
struct FakeDl {
    std::map<std::string, std::vector<uint8_t>> routes;
    std::map<std::string, int> errors;  // url -> HTTP status
    std::vector<std::string> seen_urls;
    std::vector<std::map<std::string, std::string>> seen_headers;

    std::vector<uint8_t> operator()(const std::string& url,
                                    const std::map<std::string, std::string>& headers) {
        seen_urls.push_back(url);
        seen_headers.push_back(headers);
        auto eit = errors.find(url);
        if (eit != errors.end()) throw HttpError(eit->second);
        auto it = routes.find(url);
        if (it != routes.end()) return it->second;
        throw HttpError(404);
    }
};

struct TestYdl {
    Ydl ydl;
    int retcode = 0;
    std::vector<std::string> warns;
    std::vector<std::string> errs;
    std::vector<std::string> screens;
    std::vector<std::string> debugs;

    TestYdl() {
        ydl.report_warning = [this](const std::string& m) { warns.push_back(m); };
        ydl.report_error = [this](const std::string& m, bool) { errs.push_back(m); };
        ydl.to_screen = [this](const std::string& m) { screens.push_back(m); };
        ydl.write_debug = [this](const std::string& m) { debugs.push_back(m); };
        ydl.download_retcode = &retcode;
    }
};

static const std::string kApiLatest =
    "https://api.github.com/repos/yt-dlp/yt-dlp/releases/latest";
static const std::string kGh = "https://github.com/yt-dlp/yt-dlp/releases";
static const std::string kSpecLatest = kGh + "/latest/download/_update_spec";
static const std::string kSpecTag = kGh + "/download/2026.12.06/_update_spec";
static const std::string kSums = kGh + "/download/2026.12.06/SHA2-256SUMS";
static const std::string kBin = kGh + "/download/2026.12.06/yt-dlp_linux";
static const std::string kCommitA(40, 'a');
static const std::string kNewBinSha =
    "baa0a0df0ce30aa10ed09ff6c2d26d76ae6de8bd29ddc73a524eedced2695d16";  // sha256("NEWBIN")

static std::string api_json(const std::string& tag = "2026.12.06",
                            const std::string& commit = kCommitA,
                            const std::string& name = "yt-dlp 2026.12.06",
                            const std::string& body = "") {
    return "{\"tag_name\":\"" + tag + "\",\"target_commitish\":\"" + commit +
           "\",\"name\":\"" + name + "\",\"body\":\"" + body + "\"}";
}

static UpdaterConfig linux_exe_cfg(const std::string& version = "2026.12.05") {
    UpdaterConfig cfg;
    cfg.version.version = version;
    cfg.variant_override = "linux_exe";
    return cfg;
}

static FakeDl standard_routes() {
    FakeDl fake;
    fake.routes[kApiLatest] = bytes_of(api_json());
    fake.routes[kSpecLatest] = bytes_of("lockV2 yt-dlp/yt-dlp 2026.12.06 .*\n");
    fake.routes[kSums] = bytes_of(kNewBinSha + "  yt-dlp_linux\n");
    fake.routes[kBin] = bytes_of("NEWBIN");
    return fake;
}

static bool write_file(const std::string& path, const std::string& content) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) return false;
    out << content;
    return static_cast<bool>(out);
}

static std::string read_file(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

static bool file_exists(const std::string& path) {
    struct stat st {};
    return ::stat(path.c_str(), &st) == 0;
}

int main() {
    // ---- version constants (version.py, verbatim) ----
    {
        VersionInfo v = default_version_info();
        CHECK_EQ(v.version, "2026.12.06");
        CHECK_EQ(v.release_git_head, "7912b5ffb83f2ec6781f7945c295edd493522224");
        CHECK(!v.variant.has_value());
        CHECK(!v.update_hint.has_value());
        CHECK_EQ(v.channel, "stable");
        CHECK_EQ(v.origin, "yt-dlp/yt-dlp");
        CHECK_EQ(update_sources().at("stable"), "yt-dlp/yt-dlp");
        CHECK_EQ(update_sources().at("nightly"), "yt-dlp/yt-dlp-nightly-builds");
        CHECK_EQ(update_sources().at("master"), "yt-dlp/yt-dlp-master-builds");
        CHECK_EQ(repository(), "yt-dlp/yt-dlp");
        CHECK(!get_system_deprecation().has_value());  // Python-version only
    }

    // ---- is_version_string / version_tuple / version_compare ----
    CHECK(is_version_string("2026.12.06"));
    CHECK(is_version_string("2026"));
    CHECK(is_version_string("2026.12.06.123456"));
    CHECK(!is_version_string("abc"));
    CHECK(!is_version_string("1.2."));
    CHECK(!is_version_string(""));
    CHECK(!is_version_string("1..2"));
    CHECK(!is_version_string("2026.12.06-1"));  // '-' is not in _VERSION_RE
    CHECK_EQ(version_tuple("2026.12.06"), std::vector<long long>({2026, 12, 6}));
    CHECK_EQ(version_tuple("1.2-3"), std::vector<long long>({1, 2, 3}));
    CHECK_THROWS(version_tuple("1.x"));
    // _version_compare, as probed in Python
    {
        TestYdl ty;
        Updater u(ty.ydl, [](const std::string&, const std::map<std::string, std::string>&) -> std::vector<uint8_t> {
            throw NetworkError("no net");
        });
        CHECK(u.version_compare("2026.12.06", "2026.12.05"));
        CHECK(u.version_compare("2026.12.06", "2026.12.06"));
        CHECK(!u.version_compare("2026.12.05", "2026.12.06"));
        CHECK(u.version_compare("abc", "abc"));
        CHECK(!u.version_compare("abc", "def"));
        CHECK(!u.version_compare("1.2", "abc"));
        CHECK(!u.version_compare("2026.12", "2026.12.06"));  // shorter tuple is smaller
        CHECK(u.version_compare("2026.12.06", "2026.12"));
    }

    // ---- _make_label, as probed in Python ----
    CHECK_EQ(make_label("yt-dlp/yt-dlp", "2026.12.06", std::string("2026.12.06")),
             "stable@2026.12.06 from yt-dlp/yt-dlp");
    CHECK_EQ(make_label("yt-dlp/yt-dlp", "latest", std::string("2026.12.06")),
             "yt-dlp/yt-dlp@latest build 2026.12.06");
    CHECK_EQ(make_label("yt-dlp/yt-dlp", "latest", std::nullopt), "yt-dlp/yt-dlp@latest");
    CHECK_EQ(make_label("foo/bar", "v1", std::string("v1")), "foo/bar@v1");
    CHECK_EQ(make_label("yt-dlp/yt-dlp-nightly-builds", "2026.12.06.123456",
                        std::string("2026.12.06.123456")),
             "nightly@2026.12.06.123456 from yt-dlp/yt-dlp-nightly-builds");
    CHECK_EQ(make_label("yt-dlp/yt-dlp", "2026.12.06", std::nullopt),
             "yt-dlp/yt-dlp@2026.12.06");

    // ---- _sha256_file ----
    {
        char tmpl[] = "/tmp/test_update_sha_XXXXXX";
        int fd = ::mkstemp(tmpl);
        CHECK(fd >= 0);
        std::string path = tmpl;
        CHECK(write_file(path, "abc"));
        ::close(fd);
        CHECK_EQ(sha256_file(path),
                 "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
        CHECK(write_file(path, ""));
        CHECK_EQ(sha256_file(path),
                 "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
        CHECK_EQ(sha256_hex(bytes_of("NEWBIN")), kNewBinSha);
        CHECK_THROWS(sha256_file("/tmp/test_update_sha_no_such_file_xyz"));
        ::unlink(path.c_str());
    }

    // ---- system_identifier / native_exe_variant / detect_variant ----
    {
        std::string ident = system_identifier();
        CHECK(contains(ident, "x86_64"));
        CHECK(contains(ident, "64bit"));
        CHECK(contains(ident, "OpenSSL"));
        CHECK_EQ(native_exe_variant(), "linux_exe");  // glibc x86_64 Linux
        TestYdl ty;
        UpdaterConfig cfg;
        cfg.variant_override = "source";
        Updater u(ty.ydl, [](const std::string&, const std::map<std::string, std::string>&) -> std::vector<uint8_t> {
            throw NetworkError("no net");
        }, std::nullopt, cfg);
        CHECK_EQ(u.detect_variant(), "source");
        CHECK(contains(u.identifier(), "source "));
        UpdaterConfig cfg2;  // no override, VARIANT nullopt -> unknown
        Updater u2(ty.ydl, [](const std::string&, const std::map<std::string, std::string>&) -> std::vector<uint8_t> {
            throw NetworkError("no net");
        }, std::nullopt, cfg2);
        CHECK_EQ(u2.detect_variant(), "unknown");
        UpdaterConfig cfg3;
        cfg3.version.variant = "linux_exe";  // VARIANT wins over override
        cfg3.variant_override = "source";
        Updater u3(ty.ydl, [](const std::string&, const std::map<std::string, std::string>&) -> std::vector<uint8_t> {
            throw NetworkError("no net");
        }, std::nullopt, cfg3);
        CHECK_EQ(u3.detect_variant(), "linux_exe");
    }

    // ---- is_non_updateable / _get_binary_name ----
    {
        CHECK(!non_updateable_reason("linux_exe").has_value());
        CHECK(!non_updateable_reason("win_exe").has_value());
        CHECK(!non_updateable_reason("zip").has_value());
        CHECK(!non_updateable_reason("darwin_exe").has_value());
        CHECK_EQ(binary_name_for_variant("linux_exe").value_or(""), "yt-dlp_linux");
        CHECK_EQ(binary_name_for_variant("win_exe").value_or(""), "yt-dlp.exe");
        CHECK_EQ(binary_name_for_variant("win_x86_exe").value_or(""), "yt-dlp_x86.exe");
        CHECK_EQ(binary_name_for_variant("win_arm64_exe").value_or(""), "yt-dlp_arm64.exe");
        CHECK_EQ(binary_name_for_variant("darwin_exe").value_or(""), "yt-dlp_macos");
        CHECK_EQ(binary_name_for_variant("linux_aarch64_exe").value_or(""),
                 "yt-dlp_linux_aarch64");
        CHECK_EQ(binary_name_for_variant("musllinux_exe").value_or(""), "yt-dlp_musllinux");
        CHECK_EQ(binary_name_for_variant("musllinux_aarch64_exe").value_or(""),
                 "yt-dlp_musllinux_aarch64");
        CHECK_EQ(binary_name_for_variant("zip").value_or(""), "yt-dlp");
        CHECK(!binary_name_for_variant("source").has_value());
        CHECK(!binary_name_for_variant("unknown").has_value());
        CHECK_EQ(non_updateable_reason("source").value_or(""),
                 "You cannot update when running from source code; Use git to pull the latest changes");
        CHECK_EQ(non_updateable_reason("unknown").value_or(""),
                 "You installed yt-dlp from a manual build or with a package manager; Use that to update");
        CHECK_EQ(non_updateable_reason("py2exe").value_or(""),
                 "py2exe is no longer supported by yt-dlp; This executable cannot be updated");
        CHECK_EQ(non_updateable_reason("linux_dir").value_or(""),
                 "Auto-update is not supported for unpackaged executables; Re-download the latest release");
        CHECK_EQ(non_updateable_reason("linux_armv7l_dir").value_or(""),
                 "Auto-update is not supported for unpackaged executables; Re-download the latest release");
        // Unknown variant: 'other' unless VARIANT was explicitly set.
        CHECK_EQ(non_updateable_reason("foo").value_or(""),
                 "You are using an unofficial build of yt-dlp; Build the executable again");
        CHECK_EQ(non_updateable_reason("foo", std::nullopt, true).value_or(""),
                 "You installed yt-dlp from a manual build or with a package manager; Use that to update");
        // UPDATE_HINT wins over everything.
        CHECK_EQ(non_updateable_reason("linux_exe", std::string("custom hint")).value_or(""),
                 "custom hint");
        // Updater methods delegate to the same logic.
        TestYdl ty;
        Updater u(ty.ydl, [](const std::string&, const std::map<std::string, std::string>&) -> std::vector<uint8_t> {
            throw NetworkError("no net");
        }, std::nullopt, linux_exe_cfg());
        CHECK(!u.is_non_updateable().has_value());
        CHECK_EQ(u.binary_name().value_or(""), "yt-dlp_linux");
    }

    // ---- _get_outdated_warning (90-day rule) ----
    {
        VersionInfo old;
        old.version = "2020.01.01";
        auto w = outdated_warning(old, non_updateable_reason("unknown"));
        CHECK(w.has_value());
        CHECK(contains(*w, "Your yt-dlp version (2020.01.01) is older than 90 days!"));
        CHECK(contains(*w, "You installed yt-dlp from a manual build or with a package manager; Use that to update."));
        CHECK(contains(*w, "To suppress this warning, add --no-update to your command/config."));
        // Updateable variant: the Run "yt-dlp --update" line instead.
        auto w2 = outdated_warning(old, std::nullopt);
        CHECK(w2.has_value());
        CHECK(contains(*w2, "Run \"yt-dlp --update\" or \"yt-dlp -U\" to update."));
        VersionInfo today;
        today.version = today_version();
        CHECK(!outdated_warning(today, std::nullopt).has_value());
        VersionInfo other_origin = old;
        other_origin.origin = "foo/bar";
        CHECK(!outdated_warning(other_origin, std::nullopt).has_value());
        VersionInfo bad = old;
        bad.version = "not-a-date";
        CHECK(!outdated_warning(bad, std::nullopt).has_value());
        VersionInfo bad_month = old;
        bad_month.version = "2026.13.01";
        CHECK(!outdated_warning(bad_month, std::nullopt).has_value());
        // Updater method.
        TestYdl ty;
        UpdaterConfig cfg = linux_exe_cfg("2020.01.01");
        Updater u(ty.ydl, [](const std::string&, const std::map<std::string, std::string>&) -> std::vector<uint8_t> {
            throw NetworkError("no net");
        }, std::nullopt, cfg);
        CHECK(u.outdated_warning().has_value());
        CHECK(contains(*u.outdated_warning(), "Run \"yt-dlp --update\""));
    }

    // ---- _process_update_spec (lockV2 / lock, exact / non-exact) ----
    {
        TestYdl ty;
        auto no_net = [](const std::string&, const std::map<std::string, std::string>&) -> std::vector<uint8_t> {
            throw NetworkError("no net");
        };
        Updater u(ty.ydl, no_net, std::nullopt, linux_exe_cfg());
        std::string spec_v2 =
            "lockV2 yt-dlp/yt-dlp 2026.12.06 .*\nlockV2 yt-dlp/yt-dlp 2026.12.05 .*\n";
        CHECK_EQ(u.process_update_spec(spec_v2, "2026.12.07").value_or(""), "2026.12.06");
        std::string spec_v1 = "lock 2026.12.06 .*\nlock 2026.12.05 .*\n";
        CHECK_EQ(u.process_update_spec(spec_v1, "2026.12.07").value_or(""), "2026.12.06");
        // Non-matching identifier pattern falls through to the next line.
        std::string spec_nomatch = "lockV2 yt-dlp/yt-dlp 2026.12.06 ^nomatch$\n";
        CHECK_EQ(u.process_update_spec(spec_nomatch, "2026.12.07").value_or(""), "2026.12.07");
        // Pattern anchored to this identifier matches; a win-only line does not.
        std::string spec_win =
            "lockV2 yt-dlp/yt-dlp 2026.12.06 ^win_exe .*\nlockV2 yt-dlp/yt-dlp 2026.12.05 .*\n";
        CHECK_EQ(u.process_update_spec(spec_win, "2026.12.07").value_or(""), "2026.12.05");
        std::string spec_linux =
            "lockV2 yt-dlp/yt-dlp 2026.12.06 linux_exe .*\nlockV2 yt-dlp/yt-dlp 2026.12.05 .*\n";
        CHECK_EQ(u.process_update_spec(spec_linux, "2026.12.07").value_or(""), "2026.12.06");
        // Non-version tag != resolved: continue to the next line.
        std::string spec_nonver =
            "lockV2 yt-dlp/yt-dlp " + std::string(40, 'a') +
            " .*\nlockV2 yt-dlp/yt-dlp 2026.12.06 .*\n";
        CHECK_EQ(u.process_update_spec(spec_nonver, "2026.12.07").value_or(""), "2026.12.06");
        // Non-version tag == resolved: blocked.
        TestYdl ty2;
        Updater u2(ty2.ydl, no_net, std::nullopt, linux_exe_cfg());
        std::string spec_nonver_eq =
            "lockV2 yt-dlp/yt-dlp " + std::string(40, 'a') + " .*\n";
        CHECK(!u2.process_update_spec(spec_nonver_eq, std::string(40, 'a')).has_value());
        CHECK_EQ(ty2.retcode, 100);
        CHECK(!ty2.errs.empty());
        CHECK(contains(ty2.errs[0], "cannot be updated to"));
        // Wrong repo lines are skipped; empty spec returns resolved_tag.
        std::string spec_other_repo = "lockV2 other/repo 2026.12.06 .*\n";
        CHECK_EQ(u.process_update_spec(spec_other_repo, "2026.12.07").value_or(""),
                 "2026.12.07");
        CHECK_EQ(u.process_update_spec("", "2026.12.07").value_or(""), "2026.12.07");
        // Exact: tag == resolved returns resolved; older tag blocks.
        TestYdl ty3;
        Updater uexact(ty3.ydl, no_net, std::string("stable@2026.12.07"),
                       linux_exe_cfg());
        CHECK(uexact.exact());
        CHECK_EQ(uexact.process_update_spec(spec_v2, "2026.12.06").value_or(""), "2026.12.06");
        TestYdl ty4;
        Updater uexact2(ty4.ydl, no_net, std::string("stable@2026.12.07"),
                        linux_exe_cfg());
        CHECK(!uexact2.process_update_spec(spec_v2, "2026.12.07").has_value());
        CHECK_EQ(ty4.retcode, 100);
        CHECK(contains(ty4.errs[0], "cannot be updated to 2026.12.07"));
        TestYdl ty5;
        Updater uexact3(ty5.ydl, no_net, std::string("stable@2026.12.06"),
                        linux_exe_cfg());
        CHECK_EQ(uexact3.process_update_spec(spec_v1, "2026.12.06").value_or(""), "2026.12.06");
    }

    // ---- target parsing (Updater.__init__), as probed in Python ----
    {
        struct Case {
            const char* target;  // nullptr = no target
            const char* channel;
            const char* tag;
            const char* repo;  // "" = nullopt
            bool exact;
            bool unofficial_warn;
            bool blocked;
            int retcode;
        };
        const Case cases[] = {
            {nullptr, "stable", "latest", "yt-dlp/yt-dlp", false, false, false, 0},
            {"stable", "stable", "latest", "yt-dlp/yt-dlp", false, false, false, 0},
            {"nightly", "nightly", "latest", "yt-dlp/yt-dlp-nightly-builds", false, false, false, 0},
            {"master", "master", "latest", "yt-dlp/yt-dlp-master-builds", false, false, false, 0},
            {"stable@2026.12.06", "stable", "2026.12.06", "yt-dlp/yt-dlp", true, false, false, 0},
            {"nightly@latest", "nightly", "latest", "yt-dlp/yt-dlp-nightly-builds", true, false, false, 0},
            {"yt-dlp/yt-dlp-nightly-builds", "yt-dlp/yt-dlp-nightly-builds", "latest",
             "yt-dlp/yt-dlp-nightly-builds", false, false, false, 0},
            {"yt-dlp/yt-dlp-nightly-builds@2026.12.06", "yt-dlp/yt-dlp-nightly-builds",
             "2026.12.06", "yt-dlp/yt-dlp-nightly-builds", true, false, false, 0},
            {"foo/bar", "foo/bar", "latest", "foo/bar", false, true, true, 0},
            {"foo/bar@2026.01.01", "foo/bar", "2026.01.01", "foo/bar", true, true, true, 0},
            // Quirk: bare unknown word is NOT an error; it becomes the tag
            // of the default channel, with exact=true.
            {"badchannel", "stable", "badchannel", "yt-dlp/yt-dlp", true, false, false, 0},
            {"badchannel@2026.01.01", "badchannel", "2026.01.01", "", true, false, false, 100},
            {"stable@", "stable", "latest", "yt-dlp/yt-dlp", false, false, false, 0},
            {"@2026.12.06", "stable", "2026.12.06", "yt-dlp/yt-dlp", true, false, false, 0},
            {"yt-dlp/yt-dlp@2026.12.06", "yt-dlp/yt-dlp", "2026.12.06", "yt-dlp/yt-dlp", true,
             false, false, 0},
        };
        for (const auto& c : cases) {
            TestYdl ty;
            auto no_net = [](const std::string&, const std::map<std::string, std::string>&) -> std::vector<uint8_t> {
                throw NetworkError("no net");
            };
            std::optional<std::string> target;
            if (c.target) target = c.target;
            Updater u(ty.ydl, no_net, target, linux_exe_cfg());
            CHECK_EQ(u.requested_channel(), c.channel);
            CHECK_EQ(u.requested_tag(), c.tag);
            CHECK_EQ(u.requested_repo().value_or(""), c.repo);
            CHECK_EQ(u.exact(), c.exact);
            CHECK_EQ(u.restart_blocked(), c.blocked);
            CHECK_EQ(ty.retcode, c.retcode);
            if (c.unofficial_warn) {
                CHECK_EQ(ty.warns.size(), size_t(1));
                CHECK(contains(ty.warns[0], "unofficial executable from"));
            } else {
                CHECK(ty.warns.empty());
            }
            if (std::string(c.target ? c.target : "") == "badchannel@2026.01.01") {
                CHECK_EQ(ty.errs.size(), size_t(1));
                CHECK(contains(ty.errs[0], "Invalid update channel 'badchannel'"));
                CHECK(contains(ty.errs[0], "Valid channels are stable, nightly, master"));
                // No repo could be determined: query_update fails fast.
                CHECK(!u.query_update().has_value());
                CHECK(contains(ty.errs.back(), "No target repository could be determined"));
            }
        }
    }

    // ---- _get_version_info JSON parsing (fake Downloader) ----
    {
        // Version-like tag: no API call at all.
        TestYdl ty;
        FakeDl fake;
        Updater u(ty.ydl, [&](const std::string& url, const std::map<std::string, std::string>& h) {
            return fake(url, h);
        }, std::nullopt, linux_exe_cfg());
        auto v = u.get_version_info("2026.12.06");
        CHECK_EQ(v.first.value_or(""), "2026.12.06");
        CHECK(!v.second.has_value());
        CHECK(fake.seen_urls.empty());

        // latest: tag_name + 40-hex target_commitish; headers pinned.
        TestYdl ty2;
        FakeDl fake2;
        fake2.routes[kApiLatest] = bytes_of(api_json());
        Updater u2(ty2.ydl, [&](const std::string& url, const std::map<std::string, std::string>& h) {
            return fake2(url, h);
        }, std::nullopt, linux_exe_cfg());
        auto v2 = u2.get_version_info("latest");
        CHECK_EQ(v2.first.value_or(""), "2026.12.06");
        CHECK_EQ(v2.second.value_or(""), kCommitA);
        CHECK_EQ(fake2.seen_urls.size(), size_t(1));
        CHECK_EQ(fake2.seen_urls[0], kApiLatest);
        CHECK_EQ(fake2.seen_headers[0].at("Accept"), "application/vnd.github+json");
        CHECK_EQ(fake2.seen_headers[0].at("User-Agent"), "yt-dlp");
        CHECK_EQ(fake2.seen_headers[0].at("X-GitHub-Api-Version"), "2026-03-10");

        // Non-version tag: version from name tail, commit from body.
        TestYdl ty3;
        FakeDl fake3;
        std::string nightly_api =
            "https://api.github.com/repos/yt-dlp/yt-dlp-nightly-builds/releases/tags/nightly";
        fake3.routes[nightly_api] = bytes_of(api_json(
            "2026.12.06.123456", "master", "yt-dlp nightly 2026.12.06.123456",
            "Generated from: https://github.com/yt-dlp/yt-dlp/commit/" + std::string(40, 'b')));
        Updater u3(ty3.ydl, [&](const std::string& url, const std::map<std::string, std::string>& h) {
            return fake3(url, h);
        }, std::string("nightly@nightly"), linux_exe_cfg());
        auto v3 = u3.get_version_info("nightly");
        CHECK_EQ(v3.first.value_or(""), "2026.12.06.123456");
        CHECK_EQ(v3.second.value_or(""), std::string(40, 'b'));
        CHECK_EQ(fake3.seen_urls[0], nightly_api);

        // Name with no version + hex target_commitish.
        TestYdl ty4;
        FakeDl fake4;
        fake4.routes[kApiLatest] = bytes_of(api_json("whatever", std::string(40, 'c'),
                                                     "no version here", ""));
        Updater u4(ty4.ydl, [&](const std::string& url, const std::map<std::string, std::string>& h) {
            return fake4(url, h);
        }, std::nullopt, linux_exe_cfg());
        auto v4 = u4.get_version_info("latest");
        CHECK_EQ(v4.first.value_or(""), "whatever");
        CHECK_EQ(v4.second.value_or(""), std::string(40, 'c'));

        // Neither version nor commit: error, (None, None), retcode 100.
        // (tag_name must be absent from the JSON, not just non-numeric:
        // for 'latest', requested_version is api_info['tag_name'] as-is.)
        TestYdl ty5;
        FakeDl fake5;
        fake5.routes[kApiLatest] = bytes_of(
            "{\"target_commitish\":\"master\",\"name\":\"no version\",\"body\":\"nothing here\"}");
        Updater u5(ty5.ydl, [&](const std::string& url, const std::map<std::string, std::string>& h) {
            return fake5(url, h);
        }, std::nullopt, linux_exe_cfg());
        auto v5 = u5.get_version_info("latest");
        CHECK(!v5.first.has_value());
        CHECK(!v5.second.has_value());
        CHECK_EQ(ty5.retcode, 100);
        CHECK(!ty5.errs.empty());
        CHECK(contains(ty5.errs[0], "One of either version or commit hash must be available"));

        // Name ending in a space: no trailing version (regex $ anchor).
        TestYdl ty6;
        FakeDl fake6;
        fake6.routes["https://api.github.com/repos/yt-dlp/yt-dlp/releases/tags/some-branch"] =
            bytes_of(api_json("t", std::string(40, 'd'), "yt-dlp 2026.12.06 ", ""));
        Updater u6(ty6.ydl, [&](const std::string& url, const std::map<std::string, std::string>& h) {
            return fake6(url, h);
        }, std::nullopt, linux_exe_cfg());
        auto v6 = u6.get_version_info("some-branch");
        CHECK(!v6.first.has_value());
        CHECK_EQ(v6.second.value_or(""), std::string(40, 'd'));
    }

    // ---- extract_json_string_field (escapes, nesting, non-strings) ----
    CHECK_EQ(extract_json_string_field("{\"a\":\"x\\ny\",\"b\":\"A\"}", "a").value_or(""),
             "x\ny");
    CHECK_EQ(extract_json_string_field("{\"b\":\"\\u0041\"}", "b").value_or(""), "A");
    CHECK_EQ(extract_json_string_field("{\"o\":{\"tag_name\":\"inner\"},\"tag_name\":\"outer\"}",
                                       "tag_name")
                 .value_or(""),
             "outer");
    CHECK(!extract_json_string_field("{\"tag_name\":123}", "tag_name").has_value());
    CHECK(!extract_json_string_field("{\"a\":\"1\"}", "missing").has_value());
    CHECK(!extract_json_string_field("not json", "a").has_value());

    // ---- _download_asset: HTML error page -> _GitHubError; 404 propagates ----
    {
        TestYdl ty;
        FakeDl fake;
        fake.routes[kBin] = bytes_of("<!DOCTYPE html><html>error</html>");
        Updater u(ty.ydl, [&](const std::string& url, const std::map<std::string, std::string>& h) {
            return fake(url, h);
        }, std::nullopt, linux_exe_cfg());
        CHECK_THROWS(u.download_asset("yt-dlp_linux", "2026.12.06"));
        try {
            u.download_asset("yt-dlp_linux", "2026.12.06");
            CHECK(false);
        } catch (const GitHubError& e) {
            CHECK_EQ(std::string(e.what()), "got error webpage instead of release asset");
        }
        FakeDl fake2;  // no route -> 404
        Updater u2(ty.ydl, [&](const std::string& url, const std::map<std::string, std::string>& h) {
            return fake2(url, h);
        }, std::nullopt, linux_exe_cfg());
        try {
            u2.download_asset("yt-dlp_linux", "2026.12.06");
            CHECK(false);
        } catch (const HttpError& e) {
            CHECK_EQ(e.status(), 404);
        }
    }

    // ---- query_update (fake Downloader) ----
    {
        // Update available -> UpdateInfo(tag/version/checksum).
        TestYdl ty;
        FakeDl fake = standard_routes();
        Updater u(ty.ydl, [&](const std::string& url, const std::map<std::string, std::string>& h) {
            return fake(url, h);
        }, std::nullopt, linux_exe_cfg("2026.12.05"));
        auto info = u.query_update();
        CHECK(info.has_value());
        CHECK_EQ(info->tag, "2026.12.06");
        CHECK_EQ(info->version.value_or(""), "2026.12.06");
        CHECK_EQ(info->requested_version.value_or(""), "2026.12.06");
        CHECK_EQ(info->commit.value_or(""), kCommitA);
        CHECK_EQ(info->binary_name.value_or(""), "yt-dlp_linux");
        CHECK_EQ(info->checksum.value_or(""), kNewBinSha);
        CHECK(ty.errs.empty());

        // Up to date -> None; with _output the screen message matches Python.
        TestYdl ty2;
        FakeDl fake2 = standard_routes();
        Updater u2(ty2.ydl, [&](const std::string& url, const std::map<std::string, std::string>& h) {
            return fake2(url, h);
        }, std::nullopt, linux_exe_cfg("2026.12.06"));
        CHECK(!u2.query_update(true).has_value());
        CHECK_EQ(ty2.screens.size(), size_t(1));
        CHECK(contains(ty2.screens[0], "Latest version: stable@2026.12.06 from yt-dlp/yt-dlp"));
        CHECK(contains(ty2.screens[0], "yt-dlp is up to date (stable@2026.12.06 from yt-dlp/yt-dlp)"));

        // Exact tag: _update_spec 404 on 'latest' is skipped to the tag.
        TestYdl ty3;
        FakeDl fake3 = standard_routes();
        fake3.errors[kSpecLatest] = 404;
        fake3.routes[kSpecTag] = bytes_of("lockV2 yt-dlp/yt-dlp 2026.12.06 .*\n");
        Updater u3(ty3.ydl, [&](const std::string& url, const std::map<std::string, std::string>& h) {
            return fake3(url, h);
        }, std::string("stable@2026.12.06"), linux_exe_cfg("2026.12.05"));
        auto info3 = u3.query_update();
        CHECK(info3.has_value());
        CHECK_EQ(info3->tag, "2026.12.06");
        CHECK(ty3.errs.empty());

        // Requested 'latest': both spec candidates are the same URL, so a
        // 404 ends in the "requested tag does not exist" error (Python does
        // the same: the two candidates collapse).
        TestYdl ty4;
        FakeDl fake4 = standard_routes();
        fake4.errors[kSpecLatest] = 404;
        Updater u4(ty4.ydl, [&](const std::string& url, const std::map<std::string, std::string>& h) {
            return fake4(url, h);
        }, std::nullopt, linux_exe_cfg("2026.12.05"));
        CHECK(!u4.query_update().has_value());
        CHECK(!ty4.errs.empty());
        CHECK(contains(ty4.errs[0], "The requested tag latest does not exist for yt-dlp/yt-dlp"));

        // Checksum 404 -> warning, info with checksum None.
        TestYdl ty5;
        FakeDl fake5 = standard_routes();
        fake5.errors[kSums] = 404;
        Updater u5(ty5.ydl, [&](const std::string& url, const std::map<std::string, std::string>& h) {
            return fake5(url, h);
        }, std::nullopt, linux_exe_cfg("2026.12.05"));
        auto info5 = u5.query_update();
        CHECK(info5.has_value());
        CHECK(!info5->checksum.has_value());
        CHECK_EQ(ty5.warns.size(), size_t(1));
        CHECK(contains(ty5.warns[0], "No hash information found for the release"));

        // Checksum file without our binary -> warning, checksum None.
        TestYdl ty6;
        FakeDl fake6 = standard_routes();
        fake6.routes[kSums] = bytes_of("deadbeef  yt-dlp_macos\n");
        Updater u6(ty6.ydl, [&](const std::string& url, const std::map<std::string, std::string>& h) {
            return fake6(url, h);
        }, std::nullopt, linux_exe_cfg("2026.12.05"));
        auto info6 = u6.query_update();
        CHECK(info6.has_value());
        CHECK(!info6->checksum.has_value());
        CHECK_EQ(ty6.warns.size(), size_t(1));
        CHECK(contains(ty6.warns[0], "The hash could not be found in the checksum file"));

        // Non-updateable variant: no checksum fetch at all.
        TestYdl ty7;
        FakeDl fake7 = standard_routes();
        UpdaterConfig cfg7 = linux_exe_cfg("2026.12.05");
        cfg7.variant_override = "source";
        Updater u7(ty7.ydl, [&](const std::string& url, const std::map<std::string, std::string>& h) {
            return fake7(url, h);
        }, std::nullopt, cfg7);
        auto info7 = u7.query_update();
        CHECK(info7.has_value());
        CHECK(!info7->checksum.has_value());
        CHECK(!info7->binary_name.has_value());
        for (const auto& url : fake7.seen_urls) CHECK(url != kSums);

        // _update_spec is an HTML error page -> network error, no info.
        TestYdl ty8;
        FakeDl fake8 = standard_routes();
        fake8.routes[kSpecLatest] = bytes_of("<!DOCTYPE html><html>nope</html>");
        Updater u8(ty8.ydl, [&](const std::string& url, const std::map<std::string, std::string>& h) {
            return fake8(url, h);
        }, std::nullopt, linux_exe_cfg("2026.12.05"));
        CHECK(!u8.query_update().has_value());
        CHECK(!ty8.errs.empty());
        CHECK(contains(ty8.errs[0], "Unable to fetch update spec:"));

        // Network failure in _get_version_info -> network error, no info.
        TestYdl ty9;
        FakeDl fake9;
        fake9.errors[kApiLatest] = 500;
        Updater u9(ty9.ydl, [&](const std::string& url, const std::map<std::string, std::string>& h) {
            return fake9(url, h);
        }, std::nullopt, linux_exe_cfg("2026.12.05"));
        CHECK(!u9.query_update().has_value());
        CHECK(!ty9.errs.empty());
        CHECK(contains(ty9.errs[0], "Unable to obtain version info"));
        CHECK(contains(ty9.errs[0], "Please try again later or visit"));
    }

    // ---- update() (fake Downloader, tmp dummy executable) ----
    {
        // Happy path: replace tmp file, .old removed, mode preserved.
        char tmpl[] = "/tmp/test_update_bin_XXXXXX";
        int fd = ::mkstemp(tmpl);
        CHECK(fd >= 0);
        std::string path = tmpl;
        CHECK(write_file(path, "OLDBIN"));
        ::close(fd);
        CHECK(::chmod(path.c_str(), 0755) == 0);
        TestYdl ty;
        FakeDl fake = standard_routes();
        UpdaterConfig cfg = linux_exe_cfg("2026.12.05");
        cfg.executable_path = path;
        Updater u(ty.ydl, [&](const std::string& url, const std::map<std::string, std::string>& h) {
            return fake(url, h);
        }, std::nullopt, cfg);
        auto info = u.query_update();
        CHECK(info.has_value());
        CHECK(u.update(info));
        CHECK_EQ(read_file(path), "NEWBIN");
        CHECK(!file_exists(path + ".old"));
        CHECK(!file_exists(path + ".new"));
        struct stat st {};
        CHECK(::stat(path.c_str(), &st) == 0);
        CHECK_EQ(st.st_mode & 0777, 0755);
        CHECK(!ty.screens.empty());
        CHECK(contains(ty.screens.back(), "Updated yt-dlp to stable@2026.12.06 from yt-dlp/yt-dlp"));
        CHECK(contains(ty.screens[0], "Current Build Hash: "));
        CHECK(contains(ty.screens[0],
                      "b86e09428cf772586cb8adfa19b37561fc4a72b629adc638d5e177e824fcc20d"));  // sha256(OLDBIN)
        ::unlink(path.c_str());

        // Checksum mismatch -> false, file untouched.
        char tmpl2[] = "/tmp/test_update_bin_XXXXXX";
        fd = ::mkstemp(tmpl2);
        CHECK(fd >= 0);
        std::string path2 = tmpl2;
        CHECK(write_file(path2, "OLDBIN"));
        ::close(fd);
        TestYdl ty2;
        FakeDl fake2 = standard_routes();
        fake2.routes[kBin] = bytes_of("EVILBIN");
        UpdaterConfig cfg2 = linux_exe_cfg("2026.12.05");
        cfg2.executable_path = path2;
        Updater u2(ty2.ydl, [&](const std::string& url, const std::map<std::string, std::string>& h) {
            return fake2(url, h);
        }, std::nullopt, cfg2);
        auto info2 = u2.query_update();
        CHECK(info2.has_value());
        CHECK(!u2.update(info2));
        CHECK_EQ(read_file(path2), "OLDBIN");
        CHECK(!ty2.errs.empty());
        CHECK(contains(ty2.errs[0], "Unable to verify the new executable"));
        ::unlink(path2.c_str());

        // No checksum (404): update still succeeds but restart is blocked.
        char tmpl3[] = "/tmp/test_update_bin_XXXXXX";
        fd = ::mkstemp(tmpl3);
        CHECK(fd >= 0);
        std::string path3 = tmpl3;
        CHECK(write_file(path3, "OLDBIN"));
        ::close(fd);
        TestYdl ty3;
        FakeDl fake3 = standard_routes();
        fake3.errors[kSums] = 404;
        UpdaterConfig cfg3 = linux_exe_cfg("2026.12.05");
        cfg3.executable_path = path3;
        Updater u3(ty3.ydl, [&](const std::string& url, const std::map<std::string, std::string>& h) {
            return fake3(url, h);
        }, std::nullopt, cfg3);
        auto info3 = u3.query_update();
        CHECK(info3.has_value());
        CHECK(!info3->checksum.has_value());
        CHECK(u3.update(info3));
        CHECK_EQ(read_file(path3), "NEWBIN");
        CHECK(u3.restart_blocked());
        CHECK_EQ(u3.restart(), 100);  // blocked: reports error, returns retcode
        CHECK(!ty3.errs.empty());
        CHECK(contains(ty3.errs.back(), "Automatically restarting into unverified builds"));
        ::unlink(path3.c_str());

        // Non-updateable variant -> false with the source message.
        char tmpl4[] = "/tmp/test_update_bin_XXXXXX";
        fd = ::mkstemp(tmpl4);
        CHECK(fd >= 0);
        std::string path4 = tmpl4;
        CHECK(write_file(path4, "OLDBIN"));
        ::close(fd);
        TestYdl ty4;
        FakeDl fake4 = standard_routes();
        UpdaterConfig cfg4 = linux_exe_cfg("2026.12.05");
        cfg4.variant_override = "source";
        cfg4.executable_path = path4;
        Updater u4(ty4.ydl, [&](const std::string& url, const std::map<std::string, std::string>& h) {
            return fake4(url, h);
        }, std::nullopt, cfg4);
        auto info4 = u4.query_update();
        CHECK(info4.has_value());
        CHECK(!u4.update(info4));
        CHECK_EQ(read_file(path4), "OLDBIN");
        CHECK(!ty4.errs.empty());
        CHECK(contains(ty4.errs[0], "You cannot update when running from source code"));
        ::unlink(path4.c_str());

        // update(None) -> false; update() with no update available -> false.
        TestYdl ty5;
        FakeDl fake5 = standard_routes();
        Updater u5(ty5.ydl, [&](const std::string& url, const std::map<std::string, std::string>& h) {
            return fake5(url, h);
        }, std::nullopt, linux_exe_cfg("2026.12.06"));
        CHECK(!u5.update(std::nullopt));
        CHECK(!u5.update());  // queries: up to date -> no info -> false

        // Missing executable -> permission error, false (root-proof: the
        // file cannot even be hashed).
        TestYdl ty6;
        FakeDl fake6 = standard_routes();
        UpdaterConfig cfg6 = linux_exe_cfg("2026.12.05");
        cfg6.executable_path = "/tmp/test_update_no_such_dir_xyz/yt-dlp";
        Updater u6(ty6.ydl, [&](const std::string& url, const std::map<std::string, std::string>& h) {
            return fake6(url, h);
        }, std::nullopt, cfg6);
        auto info6 = u6.query_update();
        CHECK(info6.has_value());
        CHECK(!u6.update(info6));
        CHECK(!ty6.errs.empty());
        CHECK(contains(ty6.errs[0], "Insufficient permissions to write to"));

        // zip variant: replaced in-place, no .old file (no-arg update()).
        char tmpl7[] = "/tmp/test_update_bin_XXXXXX";
        fd = ::mkstemp(tmpl7);
        CHECK(fd >= 0);
        std::string path7 = tmpl7;
        CHECK(write_file(path7, "OLDBIN"));
        ::close(fd);
        TestYdl ty7;
        FakeDl fake7;
        fake7.routes[kApiLatest] = bytes_of(api_json());
        fake7.routes[kSpecLatest] = bytes_of("lockV2 yt-dlp/yt-dlp 2026.12.06 .*\n");
        fake7.routes[kGh + "/download/2026.12.06/SHA2-256SUMS"] =
            bytes_of(kNewBinSha + "  yt-dlp\n");
        fake7.routes[kGh + "/download/2026.12.06/yt-dlp"] = bytes_of("NEWBIN");
        UpdaterConfig cfg7 = linux_exe_cfg("2026.12.05");
        cfg7.variant_override = "zip";
        cfg7.executable_path = path7;
        Updater u7(ty7.ydl, [&](const std::string& url, const std::map<std::string, std::string>& h) {
            return fake7(url, h);
        }, std::nullopt, cfg7);
        CHECK(u7.update());  // no-arg: queries first
        CHECK_EQ(read_file(path7), "NEWBIN");
        CHECK(!file_exists(path7 + ".old"));
        ::unlink(path7.c_str());
    }

    // ---- restart() ----
    {
        TestYdl ty;
        UpdaterConfig cfg = linux_exe_cfg();
        cfg.argv = {"/bin/true"};
        Updater u(ty.ydl, [](const std::string&, const std::map<std::string, std::string>&) -> std::vector<uint8_t> {
            throw NetworkError("no net");
        }, std::nullopt, cfg);
        CHECK_EQ(u.restart(), 0);
        CHECK(contains(ty.debugs.back(), "Restarting: /bin/true"));

        TestYdl ty2;
        UpdaterConfig cfg2 = linux_exe_cfg();
        cfg2.argv = {"/bin/false"};
        Updater u2(ty2.ydl, [](const std::string&, const std::map<std::string, std::string>&) -> std::vector<uint8_t> {
            throw NetworkError("no net");
        }, std::nullopt, cfg2);
        CHECK_EQ(u2.restart(), 1);

        // argv with a space is shell-quoted, not split.
        TestYdl ty3;
        UpdaterConfig cfg3 = linux_exe_cfg();
        cfg3.argv = {"/bin/echo", "hello world"};
        Updater u3(ty3.ydl, [](const std::string&, const std::map<std::string, std::string>&) -> std::vector<uint8_t> {
            throw NetworkError("no net");
        }, std::nullopt, cfg3);
        CHECK_EQ(u3.restart(), 0);
        CHECK(contains(ty3.debugs.back(), "Restarting: /bin/echo 'hello world'"));

        // No argv: Python asserts; here it throws.
        TestYdl ty4;
        Updater u4(ty4.ydl, [](const std::string&, const std::map<std::string, std::string>&) -> std::vector<uint8_t> {
            throw NetworkError("no net");
        }, std::nullopt, linux_exe_cfg());
        CHECK_THROWS(u4.restart());

        // Blocked by an unofficial target: error + retcode, no execution.
        TestYdl ty5;
        UpdaterConfig cfg5 = linux_exe_cfg();
        cfg5.argv = {"/bin/true"};
        Updater u5(ty5.ydl, [](const std::string&, const std::map<std::string, std::string>&) -> std::vector<uint8_t> {
            throw NetworkError("no net");
        }, std::string("foo/bar"), cfg5);
        CHECK(u5.restart_blocked());
        CHECK_EQ(u5.restart(), 100);
        CHECK(!ty5.errs.empty());
        CHECK(contains(ty5.errs[0], "Automatically restarting into custom builds is disabled"));
        CHECK(contains(ty5.errs[0], "Restart yt-dlp to use the updated version"));
    }

    // ---- current_git_head ----
    {
        // Non-source variant: always nullopt.
        TestYdl ty;
        Updater u(ty.ydl, [](const std::string&, const std::map<std::string, std::string>&) -> std::vector<uint8_t> {
            throw NetworkError("no net");
        }, std::nullopt, linux_exe_cfg());
        CHECK(!u.current_git_head().has_value());

        // Source variant outside any git repo: nullopt (git fails).
        TestYdl ty2;
        UpdaterConfig cfg2;
        cfg2.variant_override = "source";
        cfg2.executable_path = "/tmp/test_update_no_such_dir_xyz/yt-dlp";
        Updater u2(ty2.ydl, [](const std::string&, const std::map<std::string, std::string>&) -> std::vector<uint8_t> {
            throw NetworkError("no net");
        }, std::nullopt, cfg2);
        CHECK(!u2.current_git_head().has_value());

        // Source variant inside a real (temporary) git repo: the short HEAD.
        char dir_tmpl[] = "/tmp/test_update_git_XXXXXX";
        char* dir = ::mkdtemp(dir_tmpl);
        CHECK(dir != nullptr);
        std::string repo_dir = dir;
        std::string setup =
            "git init -q " + repo_dir + " && git -C " + repo_dir +
            " config user.email t@t && git -C " + repo_dir + " config user.name t";
        CHECK_EQ(std::system(setup.c_str()), 0);
        CHECK(write_file(repo_dir + "/f.txt", "x"));
        std::string commit =
            "git -C " + repo_dir + " add f.txt && git -C " + repo_dir + " commit -qm x";
        CHECK_EQ(std::system(commit.c_str()), 0);
        std::string expected;
        {
            std::string cmdline = "git -C " + repo_dir + " rev-parse --short HEAD";
            FILE* p = ::popen(cmdline.c_str(), "r");
            CHECK(p != nullptr);
            char buf[64];
            if (p && std::fgets(buf, sizeof(buf), p)) expected = buf;
            if (p) ::pclose(p);
            while (!expected.empty() &&
                   (expected.back() == '\n' || expected.back() == '\r'))
                expected.pop_back();
        }
        CHECK(!expected.empty());
        TestYdl ty3;
        UpdaterConfig cfg3;
        cfg3.variant_override = "source";
        cfg3.executable_path = repo_dir + "/yt-dlp";
        Updater u3(ty3.ydl, [](const std::string&, const std::map<std::string, std::string>&) -> std::vector<uint8_t> {
            throw NetworkError("no net");
        }, std::nullopt, cfg3);
        CHECK_EQ(u3.current_git_head().value_or(""), expected);
        int cleanup_rc = std::system(("rm -rf " + repo_dir).c_str());
        (void)cleanup_rc;
    }

    return test_finish("test_update");
}
