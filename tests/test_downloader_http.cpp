// Tests for HttpFD (downloader/http.py) with a fake in-memory transport.
#include <filesystem>
#include <fstream>
#include <string>
#include <unistd.h>
#include <vector>

#include "downloader_http.hpp"
#include "test_common.hpp"

using namespace ytdlp;
namespace fs = std::filesystem;

static std::vector<uint8_t> bytes_of(const std::string& s) {
    return std::vector<uint8_t>(s.begin(), s.end());
}
static std::string str_of(const std::vector<uint8_t>& v) {
    return std::string(v.begin(), v.end());
}

static std::string tmpdir() {
    static int n = 0;
    fs::path d = fs::temp_directory_path() /
                 ("ytdlp_http_test_" + std::to_string((long long)::getpid()) + "_" +
                  std::to_string(++n));
    fs::create_directories(d);
    return d.string();
}
static std::string read_file(const std::string& p) {
    std::ifstream f(p, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
}
static void write_file(const std::string& p, const std::string& s) {
    std::ofstream f(p, std::ios::binary);
    f << s;
}

// Fake transport: serves `body` honouring Range, with scripted failures.
struct FakeTransport {
    std::string body = "hello world";
    int fail_500 = 0;        // fail this many times with HTTP 500
    int fail_transport = 0;  // fail this many times with TransportError
    bool omit_content_range = false;
    bool omit_content_length = false;
    int calls = 0;
    std::vector<std::string> ranges_seen;

    std::shared_ptr<Response> operator()(const Request& req) {
        ++calls;
        if (fail_transport > 0) {
            --fail_transport;
            throw TransportError("fake transport down");
        }
        if (fail_500 > 0) {
            --fail_500;
            auto r = std::make_shared<Response>(
                std::vector<uint8_t>{}, req.url(),
                std::vector<std::pair<std::string, std::string>>{}, 500,
                std::string("Internal Server Error"));
            throw HTTPError(r);
        }
        auto range = parse_http_range(req.headers().get("Range").value_or(""));
        long long start = std::get<0>(range).value_or(0);
        long long end = std::get<1>(range).value_or((long long)body.size() - 1);
        if (std::get<0>(range)) ranges_seen.push_back(req.headers().get("Range").value_or(""));
        if (omit_content_range) {
            // Server ignores Range: serves the whole file, no Content-Range.
            start = 0;
            end = (long long)body.size() - 1;
        }
        if (start >= (long long)body.size()) {
            auto r = std::make_shared<Response>(
                std::vector<uint8_t>{}, req.url(),
                std::vector<std::pair<std::string, std::string>>{}, 416,
                std::string("Range Not Satisfiable"));
            throw HTTPError(r);
        }
        if (end >= (long long)body.size()) end = (long long)body.size() - 1;
        std::string slice = body.substr((size_t)start, (size_t)(end - start + 1));
        std::vector<std::pair<std::string, std::string>> hdrs;
        if (!omit_content_length)
            hdrs.push_back({"Content-length", std::to_string(slice.size())});
        if (std::get<0>(range) && !omit_content_range)
            hdrs.push_back({"Content-Range", "bytes " + std::to_string(start) + "-" +
                                                 std::to_string(end) + "/" +
                                                 std::to_string(body.size())});
        return std::make_shared<Response>(bytes_of(slice), req.url(), hdrs, 200,
                                          std::string("OK"));
    }
};

struct HookCapture {
    YdlHooks hooks;
    std::vector<std::string> screens;
    std::vector<std::string> errors;
    std::vector<Value> progress;
    HookCapture() {
        hooks.to_screen = [&](const std::string& s) { screens.push_back(s); };
        hooks.report_error = [&](const std::string& s) { errors.push_back(s); };
    }
};

int main() {
    // 1. Plain download.
    {
        std::string dir = tmpdir();
        std::string fn = dir + "/out.bin";
        auto ft = std::make_shared<FakeTransport>();
        HookCapture hc;
        HttpFD fd(hc.hooks, Value::object({}), [ft](const Request& r) { return (*ft)(r); });
        fd.add_progress_hook([&](Value& s) { hc.progress.push_back(s); });
        auto ret = fd.download(fn, Value::object({{"url", Value("http://example.com/f.bin")}}));
        CHECK(ret.first);
        CHECK_EQ(read_file(fn), "hello world");
        CHECK(!hc.progress.empty());
        CHECK_EQ(hc.progress.back().get_string("status"), "finished");
        CHECK_EQ((long long)hc.progress.back().get_number("downloaded_bytes"), 11);
        CHECK_EQ(ft->calls, 1);
    }
    // 2. Resume: existing .part with 5 bytes, server honours Range.
    {
        std::string dir = tmpdir();
        std::string fn = dir + "/out.bin";
        write_file(fn + ".part", "hello");
        auto ft = std::make_shared<FakeTransport>();
        HookCapture hc;
        HttpFD fd(hc.hooks, Value::object({}), [ft](const Request& r) { return (*ft)(r); });
        auto ret = fd.download(fn, Value::object({{"url", Value("http://example.com/f.bin")}}));
        CHECK(ret.first);
        CHECK_EQ(read_file(fn), "hello world");
        CHECK_EQ(ft->ranges_seen.size(), 1u);
        CHECK_EQ(ft->ranges_seen[0], "bytes=5-");
    }
    // 3. Resume refused (no Content-Range): whole file rewritten.
    {
        std::string dir = tmpdir();
        std::string fn = dir + "/out.bin";
        write_file(fn + ".part", "hello");
        auto ft = std::make_shared<FakeTransport>();
        ft->omit_content_range = true;
        HookCapture hc;
        HttpFD fd(hc.hooks, Value::object({}), [ft](const Request& r) { return (*ft)(r); });
        auto ret = fd.download(fn, Value::object({{"url", Value("http://example.com/f.bin")}}));
        CHECK(ret.first);
        CHECK_EQ(read_file(fn), "hello world");
    }
    // 4. 416 with matching length: already downloaded.
    {
        std::string dir = tmpdir();
        std::string fn = dir + "/out.bin";
        write_file(fn + ".part", "hello world!");  // 12 bytes, server has 11
        auto ft = std::make_shared<FakeTransport>();
        HookCapture hc;
        HttpFD fd(hc.hooks, Value::object({}), [ft](const Request& r) { return (*ft)(r); });
        // Range 12-10 is conflicting... force resume_len=12 via .part;
        // establish_connection requests bytes=12- ; fake throws 416.
        // Second open (no Range) returns full body; Content-Length 11
        // is within 100 of 12 -> already downloaded.
        auto ret = fd.download(fn, Value::object({{"url", Value("http://example.com/f.bin")}}));
        CHECK(ret.first);
        CHECK_EQ(read_file(fn), "hello world!");
    }
    // 5. HTTP 500 retries then success (retries=2).
    {
        std::string dir = tmpdir();
        std::string fn = dir + "/out.bin";
        auto ft = std::make_shared<FakeTransport>();
        ft->fail_500 = 2;
        HookCapture hc;
        HttpFD fd(hc.hooks, Value::object({{"retries", Value(2)}}),
                  [ft](const Request& r) { return (*ft)(r); });
        auto ret = fd.download(fn, Value::object({{"url", Value("http://example.com/f.bin")}}));
        CHECK(ret.first);
        CHECK_EQ(read_file(fn), "hello world");
        CHECK_EQ(ft->calls, 3);
    }
    // 6. HTTP 500 with retries=0: fails.
    {
        std::string dir = tmpdir();
        std::string fn = dir + "/out.bin";
        auto ft = std::make_shared<FakeTransport>();
        ft->fail_500 = 1;
        HookCapture hc;
        HttpFD fd(hc.hooks, Value::object({{"retries", Value(0)}}),
                  [ft](const Request& r) { return (*ft)(r); });
        auto ret = fd.download(fn, Value::object({{"url", Value("http://example.com/f.bin")}}));
        CHECK(!ret.first);
    }
    // 7. TransportError retries then success.
    {
        std::string dir = tmpdir();
        std::string fn = dir + "/out.bin";
        auto ft = std::make_shared<FakeTransport>();
        ft->fail_transport = 1;
        HookCapture hc;
        HttpFD fd(hc.hooks, Value::object({{"retries", Value(3)}}),
                  [ft](const Request& r) { return (*ft)(r); });
        auto ret = fd.download(fn, Value::object({{"url", Value("http://example.com/f.bin")}}));
        CHECK(ret.first);
        CHECK_EQ(read_file(fn), "hello world");
    }
    // 8. Chunked download (http_chunk_size=4).
    {
        std::string dir = tmpdir();
        std::string fn = dir + "/out.bin";
        auto ft = std::make_shared<FakeTransport>();
        HookCapture hc;
        HttpFD fd(hc.hooks, Value::object({{"http_chunk_size", Value(4)}, {"retries", Value(3)}}),
                  [ft](const Request& r) { return (*ft)(r); });
        auto ret = fd.download(fn, Value::object({{"url", Value("http://example.com/f.bin")}}));
        CHECK(ret.first);
        CHECK_EQ(read_file(fn), "hello world");
        // Chunk size is randomised in [0.95*chunk_size, chunk_size] like
        // Python, so only check the shape, not the exact ranges.
        CHECK(ft->calls >= 3);
        CHECK(!ft->ranges_seen.empty());
        CHECK(ft->ranges_seen[0].rfind("bytes=0-", 0) == 0);
        for (const auto& r : ft->ranges_seen) CHECK(r.rfind("bytes=", 0) == 0);
    }
    // 9. Test mode downloads only _TEST_FILE_SIZE bytes.
    {
        std::string dir = tmpdir();
        std::string fn = dir + "/out.bin";
        auto ft = std::make_shared<FakeTransport>();
        ft->body = std::string(20000, 'x');
        HookCapture hc;
        HttpFD fd(hc.hooks, Value::object({{"test", Value(true)}}),
                  [ft](const Request& r) { return (*ft)(r); });
        auto ret = fd.download(fn, Value::object({{"url", Value("http://example.com/f.bin")}}));
        CHECK(ret.first);
        CHECK_EQ((long long)read_file(fn).size(), 10241);
    }
    // 10. min/max filesize aborts.
    {
        std::string dir = tmpdir();
        auto ft = std::make_shared<FakeTransport>();
        HookCapture hc;
        HttpFD fd(hc.hooks, Value::object({{"min_filesize", Value(100)}}),
                  [ft](const Request& r) { return (*ft)(r); });
        auto ret = fd.download(dir + "/a.bin",
                               Value::object({{"url", Value("http://example.com/f.bin")}}));
        CHECK(!ret.first);
        HttpFD fd2(hc.hooks, Value::object({{"max_filesize", Value(5)}}),
                   [ft](const Request& r) { return (*ft)(r); });
        auto ret2 = fd2.download(dir + "/b.bin",
                                 Value::object({{"url", Value("http://example.com/f.bin")}}));
        CHECK(!ret2.first);
    }
    // 11. No opener injected: DownloadError.
    {
        HookCapture hc;
        HttpFD fd(hc.hooks, Value::object({}));
        CHECK_THROWS(fd.download("/tmp/nope.bin",
                                 Value::object({{"url", Value("http://example.com/f.bin")}})));
    }
    // 12. Range request header from info_dict is honoured.
    {
        std::string dir = tmpdir();
        std::string fn = dir + "/out.bin";
        auto ft = std::make_shared<FakeTransport>();
        HookCapture hc;
        HttpFD fd(hc.hooks, Value::object({}),
                  [ft](const Request& r) { return (*ft)(r); });
        Value info = Value::object({
            {"url", Value("http://example.com/f.bin")},
            {"http_headers", Value::object({{"Range", Value("bytes=6-10")}})},
        });
        auto ret = fd.download(fn, info);
        CHECK(ret.first);
        CHECK_EQ(read_file(fn), "world");
        CHECK_EQ(ft->ranges_seen[0], "bytes=6-10");
    }
    // 13. Missing Content-Length is tolerated (unknown total).
    {
        std::string dir = tmpdir();
        std::string fn = dir + "/out.bin";
        auto ft = std::make_shared<FakeTransport>();
        ft->omit_content_length = true;
        HookCapture hc;
        HttpFD fd(hc.hooks, Value::object({}), [ft](const Request& r) { return (*ft)(r); });
        auto ret = fd.download(fn, Value::object({{"url", Value("http://example.com/f.bin")}}));
        CHECK(ret.first);
        CHECK_EQ(read_file(fn), "hello world");
    }
    return test_finish("downloader_http");
}
