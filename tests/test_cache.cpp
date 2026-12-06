// Tests for cache (port of yt_dlp/cache.py).
// Python has no dedicated test_cache.py, so expected values were
// captured by running the Python Cache with a fake YDL first
// (see /tmp/ytport/probe3.py), then pinned here.
#include "test_common.hpp"
#include "../src/cache.hpp"

#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

using namespace ytdlp;

static bool contains(const std::string& s, const std::string& sub) {
    return s.find(sub) != std::string::npos;
}

static std::string read_file(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

static bool write_file(const std::string& path, const std::string& content) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) return false;
    out << content;
    return static_cast<bool>(out);
}

static bool file_exists(const std::string& path) {
    struct stat st {};
    return ::stat(path.c_str(), &st) == 0;
}

static std::string mk_tmpdir(const std::string& prefix) {
    std::string tmpl = "/tmp/" + prefix + "_XXXXXX";
    std::vector<char> buf(tmpl.begin(), tmpl.end());
    buf.push_back('\0');
    char* dir = ::mkdtemp(buf.data());
    return dir ? std::string(dir) : std::string();
}

struct TestCb {
    CacheCallbacks cb;
    std::vector<std::string> debugs, warns, screens;
    TestCb() {
        cb.write_debug = [this](const std::string& m) { debugs.push_back(m); };
        cb.report_warning = [this](const std::string& m) { warns.push_back(m); };
        cb.to_screen = [this](const std::string& m) { screens.push_back(m); };
    }
};

int main() {
    // ---- expand_path ----
    {
        ::setenv("HOME", "/tmp/fakehome", 1);
        ::unsetenv("UNDEFINED_VAR_xyz");
        CHECK_EQ(expand_path("~/x"), "/tmp/fakehome/x");
        CHECK_EQ(expand_path("~"), "/tmp/fakehome");
        CHECK_EQ(expand_path("$HOME/x"), "/tmp/fakehome/x");
        CHECK_EQ(expand_path("${HOME}/x"), "/tmp/fakehome/x");
        CHECK_EQ(expand_path("$UNDEFINED_VAR_xyz/x"), "$UNDEFINED_VAR_xyz/x");
        CHECK_EQ(expand_path("~root/x"), "/root/x");
        CHECK_EQ(expand_path("plain/path"), "plain/path");
        CHECK_EQ(expand_path("$HOME"), "/tmp/fakehome");
    }

    std::string tmp = mk_tmpdir("test_cache");
    CHECK(!tmp.empty());
    std::string root = tmp + "/yt-dlp-cache";

    // ---- cache_filename quoting (urllib.parse.quote + '%' -> ',') ----
    {
        TestCb t;
        Cache c(CacheConfig{root, true}, t.cb);
        CHECK_EQ(c.cache_filename("sec", "a/b c"), root + "/sec/a,2Fb,20c.json");
        CHECK_EQ(c.cache_filename("sec", "\xE6\x97\xA5\xE6\x9C\xAC\xE8\xAA\x9E\xE3\x82\xAD\xE3\x83\xBC"),
                 root + "/sec/,E6,97,A5,E6,9C,AC,E8,AA,9E,E3,82,AD,E3,83,BC.json");
        CHECK_EQ(c.cache_filename("sec", "100%key"), root + "/sec/100,25key.json");
        CHECK_EQ(c.cache_filename("sec", ".hidden"), root + "/sec/.hidden.json");
        CHECK_THROWS(c.cache_filename("bad/sec", "k"));
        CHECK_THROWS(c.cache_filename("bad sec", "k"));
        CHECK_THROWS(c.cache_filename("bad:sec", "k"));
        CHECK_THROWS(c.cache_filename("", "k"));
    }

    // ---- store / load round-trip ----
    {
        TestCb t;
        Cache c(CacheConfig{root, true}, t.cb);
        CHECK(c.enabled());
        c.store("sec", "my key", "{\"a\": [1, 2, {\"b\": \"x\"}], \"n\": null, \"f\": 1.5, \"s\": \"h\xC3\xA9llo\"}");
        CHECK_EQ(t.debugs.size(), size_t(1));
        CHECK_EQ(t.debugs[0], "Saving sec.my key to cache");
        CHECK(t.warns.empty());
        // On-disk wrapper shape.
        CHECK_EQ(read_file(c.cache_filename("sec", "my key")),
                 "{\"yt-dlp_version\": \"2026.12.06\", \"data\": {\"a\": [1, 2, {\"b\": \"x\"}], "
                 "\"n\": null, \"f\": 1.5, \"s\": \"h\xC3\xA9llo\"}}");
        auto v = c.load("sec", "my key");
        CHECK(v.has_value());
        CHECK_EQ(*v, "{\"a\": [1, 2, {\"b\": \"x\"}], \"n\": null, \"f\": 1.5, \"s\": \"h\xC3\xA9llo\"}");
        CHECK(!c.load("sec", "nope").has_value());
        // min_ver: old enough passes, newer discards with a debug line.
        CHECK(c.load("sec", "my key", "json", "2020.01.01").has_value());
        CHECK(!c.load("sec", "my key", "json", "2999.01.01").has_value());
        CHECK_EQ(t.debugs.back(), "Discarding old cache from version 2026.12.06 (needs 2999.01.01)");
        // Scalar / empty data round-trips.
        c.store("sec", "num", "42");
        CHECK_EQ(c.load("sec", "num").value_or(""), "42");
        c.store("sec", "str", "\"hi\"");
        CHECK_EQ(c.load("sec", "str").value_or(""), "\"hi\"");
        c.store("sec", "empty", "{}");
        CHECK_EQ(c.load("sec", "empty").value_or(""), "{}");
        // Bad dtype / bad data.
        CHECK_THROWS(c.store("sec", "k", "{}", "yaml"));
        CHECK_THROWS(c.load("sec", "k", "yaml"));
        size_t warns_before = t.warns.size();
        c.store("sec", "baddata", "{not json");
        CHECK_EQ(t.warns.size(), warns_before + 1);
        CHECK(contains(t.warns.back(), "Writing cache to"));
        CHECK(!file_exists(c.cache_filename("sec", "baddata")));
    }

    // ---- legacy file without the version wrapper ----
    {
        TestCb t;
        Cache c(CacheConfig{root, true}, t.cb);
        std::string fn = c.cache_filename("sec", "legacy");
        CHECK(write_file(fn, "{\"x\": 1}"));
        CHECK_EQ(c.load("sec", "legacy").value_or(""), "{\"x\": 1}");
        CHECK(c.load("sec", "legacy", "json", "2020.01.01").has_value());
        CHECK(!c.load("sec", "legacy", "json", "2999.01.01").has_value());
        CHECK_EQ(t.debugs.back(), "Discarding old cache from version 2022.08.19 (needs 2999.01.01)");
        // Non-object legacy file.
        std::string fn2 = c.cache_filename("sec", "legacy2");
        CHECK(write_file(fn2, "[1, 2]"));
        CHECK_EQ(c.load("sec", "legacy2").value_or(""), "[1, 2]");
    }

    // ---- corrupt file: warning with the file size, then default ----
    {
        TestCb t;
        Cache c(CacheConfig{root, true}, t.cb);
        std::string fn = c.cache_filename("sec", "bad");
        CHECK(write_file(fn, "{not json"));
        CHECK(!c.load("sec", "bad").has_value());
        CHECK_EQ(t.warns.size(), size_t(1));
        CHECK(contains(t.warns[0], "Cache retrieval from " + fn + " failed (9)"));
        // Version present but no 'data' key: same warning path.
        std::string fn3 = c.cache_filename("sec", "nodata");
        CHECK(write_file(fn3, "{\"yt-dlp_version\": \"2026.12.06\"}"));
        CHECK(!c.load("sec", "nodata").has_value());
        CHECK_EQ(t.warns.size(), size_t(2));
        // Bad version string with a min_ver: ValueError in Python -> warning path.
        // (Without min_ver Python short-circuits and never parses the version.)
        std::string fn4 = c.cache_filename("sec", "badver");
        CHECK(write_file(fn4, "{\"yt-dlp_version\": \"abc\", \"data\": 1}"));
        CHECK(!c.load("sec", "badver", "json", "2020.01.01").has_value());
        CHECK_EQ(t.warns.size(), size_t(3));
        CHECK_EQ(c.load("sec", "badver").value_or(""), "1");  // no min_ver: returned as-is
        // Missing file: silent, no warning.
        CHECK(!c.load("sec", "never-existed").has_value());
        CHECK_EQ(t.warns.size(), size_t(3));
    }

    // ---- default root (XDG_CACHE_HOME / ~/.cache) ----
    {
        ::setenv("HOME", "/tmp/fakehome", 1);
        ::unsetenv("XDG_CACHE_HOME");
        Cache c1(CacheConfig{std::nullopt, true});
        CHECK_EQ(c1.root_dir(), "/tmp/fakehome/.cache/yt-dlp");
        ::setenv("XDG_CACHE_HOME", "/tmp/xdgtest", 1);
        Cache c2(CacheConfig{std::nullopt, true});
        CHECK_EQ(c2.root_dir(), "/tmp/xdgtest/yt-dlp");
        ::unsetenv("XDG_CACHE_HOME");
    }

    // ---- disabled cache ----
    {
        TestCb t;
        Cache c(CacheConfig{root, false}, t.cb);
        CHECK(!c.enabled());
        c.store("s", "k", "{}");
        CHECK(!file_exists(c.cache_filename("s", "k")));
        CHECK(!c.load("s", "k").has_value());
        CHECK(t.debugs.empty() && t.warns.empty());
        c.remove();
        CHECK_EQ(t.screens.size(), size_t(1));
        CHECK_EQ(t.screens[0],
                 "Cache is disabled (Did you combine --no-cache-dir and --rm-cache-dir?)");
    }

    // ---- store failure warns (unwritable root) ----
    {
        TestCb t;
        Cache c(CacheConfig{"/proc/nope/cache", true}, t.cb);
        c.store("s", "k", "{}");
        CHECK_EQ(t.warns.size(), size_t(1));
        CHECK(contains(t.warns[0], "Writing cache to"));
    }

    // ---- remove() ----
    {
        TestCb t;
        Cache c(CacheConfig{root, true}, t.cb);
        CHECK(file_exists(root));
        c.remove();
        CHECK(!file_exists(root));
        CHECK_EQ(t.screens.size(), size_t(3));
        CHECK_EQ(t.screens[0], "Removing cache dir " + root + " .");
        CHECK_EQ(t.screens[1], ".");
        CHECK_EQ(t.screens[2], ".");
        // Removing a missing dir: only the first and last screens.
        TestCb t2;
        Cache c2(CacheConfig{root, true}, t2.cb);
        c2.remove();
        CHECK_EQ(t2.screens.size(), size_t(2));
        CHECK_EQ(t2.screens[0], "Removing cache dir " + root + " .");
        CHECK_EQ(t2.screens[1], ".");
    }
    {
        // Refuses a dir that does not look like a cache dir.
        TestCb t;
        Cache c(CacheConfig{"/var/plain_xyz", true}, t.cb);
        CHECK_THROWS(c.remove());
    }

    int rc = ::system(("rm -rf " + tmp).c_str());
    (void)rc;
    return test_finish("test_cache");
}
