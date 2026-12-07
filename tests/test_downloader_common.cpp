// Tests for downloader_common (port of yt_dlp/downloader/common.py).
// Pure-helper vectors were captured from the Python originals first.
// No test touches a real network: real_download is a FakeFD stub.
#include "test_common.hpp"
#include "../src/downloader_common.hpp"

#include <filesystem>
#include <fstream>
#include <limits>
#include <map>
#include <string>
#include <vector>

using namespace ytdlp;
namespace fs = std::filesystem;

static Value obj(std::initializer_list<std::pair<std::string, Value>> items) {
    return Value::object(items);
}

class FakeFD : public FileDownloader {
public:
    using FileDownloader::FileDownloader;
    std::string fd_name() const override { return fd_name_from_class_name("FakeFD"); }
    bool real_download(const std::string&, const Value&) override {
        ++real_download_calls;
        return true;
    }
    int real_download_calls = 0;
};

static void test_statics() {
    using FD = FileDownloader;
    CHECK_EQ(FD::format_seconds(std::nullopt), " Unknown");
    CHECK_EQ(FD::format_seconds(0.0), "00:00:00");
    CHECK_EQ(FD::format_seconds(3661.0), "01:01:01");
    CHECK_EQ(FD::format_seconds(359999.0), "99:59:59");
    CHECK_EQ(FD::format_seconds(360000.0), "--:--:--");
    CHECK_EQ(FD::format_eta(std::nullopt), " Unknown");
    CHECK_EQ(FD::format_eta(61.0), "   01:01");
    CHECK_EQ(FD::format_eta(3661.0), "01:01:01");
    CHECK_EQ(FD::calc_percent(50, 200.0).value_or(-1), 25.0);
    CHECK(!FD::calc_percent(1, std::nullopt).has_value());
    CHECK_EQ(FD::format_percent(std::nullopt), "  N/A%");
    CHECK_EQ(FD::format_percent(33.333), " 33.3%");
    CHECK_EQ(FD::format_percent(100.0), "100.0%");
    CHECK_EQ(FD::calc_eta(100, 500).value_or(-1), 5LL);
    CHECK_THROWS(FD::calc_eta(0, 0));
    CHECK_EQ(FD::calc_eta(0, 10.0, 1000.0, 100).value_or(-1), 90LL);
    CHECK(!FD::calc_eta(0, 10.0, std::nullopt, 100).has_value());
    CHECK(!FD::calc_eta(0, 10.0, 1000.0, 0).has_value());
    CHECK_EQ(FD::calc_speed(0, 10, 1000).value_or(-1), 100.0);
    CHECK(!FD::calc_speed(0, 0, 1000).has_value());
    CHECK(!FD::calc_speed(0, 10, 0).has_value());
    CHECK_EQ(FD::format_speed(std::nullopt), " Unknown B/s");
    CHECK_EQ(FD::format_speed(1500.0), "   1.46KiB/s");
    CHECK_EQ(FD::format_speed(0.0), "     0.00B/s");
    CHECK_EQ(FD::format_retries(std::numeric_limits<double>::infinity()), "inf");
    CHECK_EQ(FD::format_retries(3), "3");
    CHECK_EQ(FD::best_block_size(0, 100), 200);
    CHECK_EQ(FD::best_block_size(1, 100000), 100000);
    CHECK_EQ(FD::best_block_size(10, 1000), 500);
    CHECK_EQ(FD::parse_bytes("1K").value_or(-1), 1024LL);
    CHECK_EQ(FD::filesize_or_none("/nonexistent-xyz"), 0LL);
    CHECK_EQ(FD::fd_name_from_class_name("FileDownloader"), "file_download");
    CHECK_EQ(FD::fd_name_from_class_name("HttpFD"), "http");
    CHECK_EQ(FD::fd_name_from_class_name("HlsFD"), "hls");
    CHECK_EQ(FD::ytdl_filename("a.mp4"), "a.mp4.ytdl");
    CHECK_EQ(FD::slow_down_seconds(100.0, 0, 10.0, 2000), 10.0);
    CHECK_EQ(FD::slow_down_seconds(100.0, 0, 10.0, 500), 0.0);
    CHECK_EQ(FD::slow_down_seconds(std::nullopt, 0, 10.0, 2000), 0.0);
    CHECK_EQ(FD::slow_down_seconds(100.0, 0, 0.0, 2000), 0.0);
}

static void test_instance_helpers() {
    FakeFD fd;
    CHECK_EQ(fd.fd_name(), "fake");
    CHECK_EQ(fd.temp_name("/tmp/x.mp4"), "/tmp/x.mp4.part");
    CHECK_EQ(fd.temp_name("-"), "-");
    CHECK_EQ(fd.undo_temp_name("a.mp4.part"), "a.mp4");
    CHECK_EQ(fd.undo_temp_name("a.mp4"), "a.mp4");
    YdlHooks hooks;
    Value nopart = obj({{"nopart", Value(true)}});
    FakeFD fd2(hooks, nopart);
    CHECK_EQ(fd2.temp_name("/tmp/x.mp4"), "/tmp/x.mp4");
    // Existing directory (not a file) is not given a .part suffix.
    fs::path base = fs::temp_directory_path() / "ytdlp_fd_test";
    fs::remove_all(base);
    fs::create_directories(base / "dir");
    CHECK_EQ(fd.temp_name((base / "dir").string()), (base / "dir").string());
    // try_remove / try_rename / try_utime / filesize.
    std::string f1 = (base / "f1.txt").string();
    {
        std::ofstream o(f1);
        o << "hello";
    }
    CHECK_EQ(FileDownloader::filesize_or_none(f1), 5LL);
    std::string f2 = (base / "f2.txt").string();
    fd.try_rename(f1, f2);
    CHECK(!fs::exists(f1));
    CHECK(fs::exists(f2));
    fd.try_rename(f2, f2);  // same name: no-op
    CHECK(fs::exists(f2));
    // Last-Modified header: RFC 2822 date.
    auto ft = fd.try_utime(f2, std::string("Wed, 01 Jan 2025 00:00:00 GMT"));
    CHECK(ft.has_value());
    CHECK_EQ(*ft, 1735689600LL);
    auto ft2 = fd.try_utime(f2, std::string("Wed, 01 Jan 2025 05:00:00 +0500"));
    CHECK(ft2.has_value());
    CHECK_EQ(*ft2, 1735689600LL);
    auto ft3 = fd.try_utime(f2, std::string("Tue, 31 Dec 2024 16:00:00 -0800"));
    CHECK(ft3.has_value());
    CHECK_EQ(*ft3, 1735689600LL);
    CHECK(!fd.try_utime(f2, std::nullopt).has_value());
    CHECK(!fd.try_utime(f2, std::string("not a date")).has_value());
    CHECK(!fd.try_utime((base / "missing").string(),
                        std::string("Wed, 01 Jan 2025 00:00:00 GMT")).has_value());
    fd.try_remove(f2);
    CHECK(!fs::exists(f2));
    fd.try_remove(f2);  // missing: no-op
    // sanitize_open round-trip with locking.
    std::string f3 = (base / "f3.txt").string();
    {
        OpenedFile opened = fd.sanitize_open(f3, "w");
        CHECK(opened.file.has_value());
        CHECK(!opened.is_stdout);
        CHECK(!opened.unlocked);
        CHECK_EQ(opened.filename, f3);
        opened.file->write("data");
    }
    {
        OpenedFile opened = fd.sanitize_open(f3, "r");
        auto data = opened.file->read_all();
        CHECK_EQ(std::string(data.begin(), data.end()), "data");
    }
    {
        OpenedFile opened = fd.sanitize_open("-", "w");
        CHECK(opened.is_stdout);
        CHECK(!opened.file.has_value());
    }
    fs::remove_all(base);
}

static void test_report_and_hooks() {
    std::vector<std::string> screen;
    YdlHooks hooks;
    hooks.to_screen = [&](const std::string& m) { screen.push_back(m); };
    hooks.report_error = [&](const std::string& m) { screen.push_back("ERROR:" + m); };
    hooks.report_warning = [&](const std::string& m) { screen.push_back("WARN:" + m); };
    FakeFD fd(hooks);
    fd.report_destination("/tmp/out.mp4");
    CHECK_EQ(screen.back(), "[download] Destination: /tmp/out.mp4");
    fd.report_resuming_byte(1234);
    CHECK_EQ(screen.back(), "[download] Resuming download at byte 1234");
    fd.report_unable_to_resume();
    CHECK_EQ(screen.back(), "[download] Unable to resume");
    // report_retry: count 0 warns, count<=retries warns with retrying,
    // count>retries reports the error (fatal) / swallows (not fatal).
    screen.clear();
    fd.report_retry("boom", 0, 3);
    CHECK_EQ(screen.back(), "[download] Got error: boom");
    fd.report_retry("boom", 1, 3);
    CHECK(screen.back().find("Retrying (1/3)") != std::string::npos);
    fd.report_retry("boom", 4, 3);
    CHECK(screen.back().find("Giving up after 3 retries") != std::string::npos);
    screen.clear();
    fd.report_retry("boom", 4, 3, std::nullopt, false);
    CHECK(screen.empty());  // IDENTITY: swallowed silently
    // Fragment retry suffix.
    fd.report_retry("boom", 1, 3, 7LL);
    CHECK(screen.back().find("fragment 7 (1/3)") != std::string::npos);
    // debug_cmd only when verbose.
    std::vector<std::string> debug;
    hooks.write_debug = [&](const std::string& m, bool) { debug.push_back(m); };
    FakeFD quiet(hooks);
    quiet.debug_cmd({"ffmpeg", "-i", "x"});
    CHECK(debug.empty());
    Value verbose = obj({{"verbose", Value(true)}});
    FakeFD loud(hooks, verbose);
    loud.debug_cmd({"ffmpeg", "-i", "x"});
    CHECK_EQ(debug.size(), size_t(1));
    CHECK(debug[0].find("ffmpeg command line:") != std::string::npos);
    // get_impersonate_target: none when the info dict has none.
    CHECK(!fd.get_impersonate_target(obj({})).has_value());
    // With an injected parser: available target wins, else warning.
    YdlHooks hooks2;
    hooks2.report_warning = [&](const std::string& m) { screen.push_back("WARN:" + m); };
    hooks2.parse_impersonate_targets = [](const Value&) {
        return std::pair<std::optional<ImpersonateTarget>, std::vector<ImpersonateTarget>>{
            ImpersonateTarget("chrome", "131", "macos", "14"), {}};
    };
    FakeFD fd3(hooks2);
    auto t = fd3.get_impersonate_target(obj({{"impersonate", Value("chrome")}}));
    CHECK(t.has_value());
    CHECK_EQ(t->str(), "chrome-131:macos-14");
    hooks2.parse_impersonate_targets = [](const Value&) {
        return std::pair<std::optional<ImpersonateTarget>, std::vector<ImpersonateTarget>>{
            std::nullopt, {ImpersonateTarget("safari", "18.0", "macos", "15")}};
    };
    hooks2.unavailable_targets_message = [](const std::vector<ImpersonateTarget>& ts) {
        return "no target " + ts[0].str();
    };
    FakeFD fd4(hooks2);
    screen.clear();
    CHECK(!fd4.get_impersonate_target(obj({{"impersonate", Value("safari")}})).has_value());
    CHECK_EQ(screen.back(), "WARN:no target safari-18.0:macos-15");
}

static void test_download_and_progress() {
    std::vector<std::string> screen;
    std::vector<std::string> already;
    YdlHooks hooks;
    hooks.to_screen = [&](const std::string& m) { screen.push_back(m); };
    hooks.report_file_already_downloaded = [&](const std::string& f) { already.push_back(f); };
    fs::path base = fs::temp_directory_path() / "ytdlp_fd_dl";
    fs::remove_all(base);
    fs::create_directories(base);
    std::string f1 = (base / "v.mp4").string();
    {
        std::ofstream o(f1);
        o << "1234567890";
    }
    // No overwrites + existing file: already-downloaded path.
    Value noover = obj({{"overwrites", Value(false)}});
    FakeFD fd(hooks, noover);
    auto [ret, downloaded] = fd.download(f1, obj({{"id", Value("v1")}}));
    CHECK(ret);
    CHECK(!downloaded);
    CHECK_EQ(already.size(), size_t(1));
    CHECK_EQ(fd.real_download_calls, 0);
    // Normal download goes through real_download.
    FakeFD fd2(hooks);
    auto [ret2, downloaded2] = fd2.download((base / "new.mp4").string(), obj({{"id", Value("v1")}}));
    CHECK(ret2);
    CHECK(downloaded2);
    CHECK_EQ(fd2.real_download_calls, 1);
    // Progress: finished status renders the default template.
    screen.clear();
    Value status = obj({{"status", Value("finished")},
                        {"total_bytes", Value(2048)},
                        {"elapsed", Value(2.0)}});
    fd2.report_progress(status);
    CHECK(!screen.empty());
    CHECK(screen.back().find("100%") != std::string::npos);
    CHECK(screen.back().find("2.00KiB") != std::string::npos);
    CHECK(screen.back().find("in 00:00:02") != std::string::npos);
    // Progress: downloading status with total_bytes.
    screen.clear();
    Value dl = obj({{"status", Value("downloading")},
                    {"downloaded_bytes", Value(512)},
                    {"total_bytes", Value(2048)},
                    {"speed", Value(256.0)},
                    {"eta", Value(6.0)},
                    {"elapsed", Value(2.0)}});
    fd2.report_progress(dl);
    CHECK(!screen.empty());
    CHECK(screen.back().find("25.0%") != std::string::npos);
    CHECK(screen.back().find("ETA") != std::string::npos);
    // Progress hooks run via hook_progress.
    int hook_calls = 0;
    fd2.add_progress_hook([&](Value&) { ++hook_calls; });
    Value st = obj({{"status", Value("downloading")}, {"downloaded_bytes", Value(0)}});
    fd2.hook_progress(st, obj({{"id", Value("v1")}}));
    CHECK(hook_calls == 1);
    CHECK(st.contains("info_dict"));
    // supports_manifest base returns false (Python returns None).
    CHECK(!fd2.supports_manifest(obj({})));
    fs::remove_all(base);
}

int main() {
    test_statics();
    test_instance_helpers();
    test_report_and_hooks();
    test_download_and_progress();
    return test_finish("downloader_common");
}
