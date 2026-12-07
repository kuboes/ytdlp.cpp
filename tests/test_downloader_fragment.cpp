// Tests for FragmentFD (downloader/fragment.py) with a fake transport.
#include <atomic>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>
#include <string>
#include <unistd.h>
#include <vector>

#include "aes.hpp"
#include "downloader_fragment.hpp"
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
                 ("ytdlp_frag_test_" + std::to_string((long long)::getpid()) + "_" +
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

struct FakeTransport {
    std::map<std::string, std::string> bodies;
    std::map<std::string, int> fail_404;  // url -> times to 404
    std::atomic<int> calls{0};
    std::atomic<int> key_calls{0};
    std::vector<std::string> ranges_seen;
    std::mutex mu;

    std::shared_ptr<Response> operator()(const Request& req) {
        ++calls;
        std::string url = req.url();
        if (url.find("/key") != std::string::npos) ++key_calls;
        {
            std::lock_guard<std::mutex> lock(mu);
            auto range = req.headers().get("Range");
            if (range) ranges_seen.push_back(*range);
        }
        auto it404 = fail_404.find(url);
        if (it404 != fail_404.end() && it404->second > 0) {
            --it404->second;
            auto r = std::make_shared<Response>(
                std::vector<uint8_t>{}, url,
                std::vector<std::pair<std::string, std::string>>{}, 404, std::string("Not Found"));
            throw HTTPError(r);
        }
        auto it = bodies.find(url);
        if (it == bodies.end()) {
            auto r = std::make_shared<Response>(
                std::vector<uint8_t>{}, url,
                std::vector<std::pair<std::string, std::string>>{}, 404, std::string("Not Found"));
            throw HTTPError(r);
        }
        // Honour Range for byte-range fragments.
        std::string body = it->second;
        auto range = parse_http_range(req.headers().get("Range").value_or(""));
        long long start = std::get<0>(range).value_or(0);
        long long end = std::get<1>(range).value_or((long long)body.size() - 1);
        if (end >= (long long)body.size()) end = (long long)body.size() - 1;
        std::string slice = body.substr((size_t)start, (size_t)(end - start + 1));
        std::vector<std::pair<std::string, std::string>> hdrs;
        hdrs.push_back({"Content-length", std::to_string(slice.size())});
        if (std::get<0>(range))
            hdrs.push_back({"Content-Range", "bytes " + std::to_string(start) + "-" +
                                                 std::to_string(end) + "/" +
                                                 std::to_string(body.size())});
        return std::make_shared<Response>(bytes_of(slice), url, hdrs, 200, std::string("OK"));
    }
};

static Fragment frag(long long idx, const std::string& url, Value decrypt_info = Value()) {
    Fragment f;
    f.frag_index = idx;
    f.url = url;
    f.decrypt_info = std::move(decrypt_info);
    f.media_sequence = idx - 1;
    return f;
}

static std::shared_ptr<FakeTransport> transport_with_frags(int n, const std::string& prefix = "frag") {
    auto ft = std::make_shared<FakeTransport>();
    for (int i = 1; i <= n; ++i) {
        ft->bodies["http://example.com/" + prefix + std::to_string(i)] =
            "F" + std::to_string(i) + "-data;";
    }
    return ft;
}

int main() {
    // 1. Sequential download of 3 fragments, .ytdl file cleaned up.
    {
        std::string dir = tmpdir();
        std::string fn = dir + "/out.bin";
        auto ft = transport_with_frags(3);
        FragmentFD fd(YdlHooks{}, Value::object({}),
                      [ft](const Request& r) { return (*ft)(r); });
        FragCtx ctx;
        ctx.filename = fn;
        ctx.total_frags = 3;
        fd.prepare_and_start_frag_download(ctx, Value::object({}));
        std::vector<Fragment> frags = {frag(1, "http://example.com/frag1"),
                                       frag(2, "http://example.com/frag2"),
                                       frag(3, "http://example.com/frag3")};
        bool ok = fd.download_and_append_fragments(ctx, frags, Value::object({}));
        CHECK(ok);
        CHECK_EQ(read_file(fn), "F1-data;F2-data;F3-data;");
        CHECK(!fs::exists(fn + ".ytdl"));
        CHECK_EQ(ctx.fragment_index, 3);
    }
    // 2. Resume via .ytdl file: fragment 1 skipped, 2+3 appended.
    {
        std::string dir = tmpdir();
        std::string fn = dir + "/out.bin";
        write_file(fn + ".part", "F1-data;");
        write_file(fn + ".ytdl",
                   "{\"downloader\": {\"current_fragment\": {\"index\": 1}}}");
        auto ft = transport_with_frags(3);
        FragmentFD fd(YdlHooks{}, Value::object({}),
                      [ft](const Request& r) { return (*ft)(r); });
        FragCtx ctx;
        ctx.filename = fn;
        ctx.total_frags = 3;
        fd.prepare_and_start_frag_download(ctx, Value::object({}));
        CHECK_EQ(ctx.fragment_index, 1);
        std::vector<Fragment> frags = {frag(2, "http://example.com/frag2"),
                                       frag(3, "http://example.com/frag3")};
        bool ok = fd.download_and_append_fragments(ctx, frags, Value::object({}));
        CHECK(ok);
        CHECK_EQ(read_file(fn), "F1-data;F2-data;F3-data;");
        CHECK_EQ(ft->calls.load(), 2);
    }
    // 3. Corrupt .ytdl file: restart from the beginning.
    {
        std::string dir = tmpdir();
        std::string fn = dir + "/out.bin";
        write_file(fn + ".part", "STALE;");
        write_file(fn + ".ytdl", "this is not json");
        std::vector<std::string> warns;
        YdlHooks hooks;
        hooks.report_warning = [&](const std::string& s) { warns.push_back(s); };
        auto ft = transport_with_frags(2);
        FragmentFD fd(hooks, Value::object({}), [ft](const Request& r) { return (*ft)(r); });
        FragCtx ctx;
        ctx.filename = fn;
        ctx.total_frags = 2;
        fd.prepare_and_start_frag_download(ctx, Value::object({}));
        CHECK_EQ(ctx.fragment_index, 0);
        CHECK(!warns.empty());
        std::vector<Fragment> frags = {frag(1, "http://example.com/frag1"),
                                       frag(2, "http://example.com/frag2")};
        bool ok = fd.download_and_append_fragments(ctx, frags, Value::object({}));
        CHECK(ok);
        // Python keeps open_mode 'ab' on the corrupt path, so the stale
        // bytes stay and fragments append after them.
        CHECK_EQ(read_file(fn), "STALE;F1-data;F2-data;");
    }
    // 4. Unavailable fragment skipped (default skip_unavailable_fragments).
    {
        std::string dir = tmpdir();
        std::string fn = dir + "/out.bin";
        auto ft = transport_with_frags(3);
        ft->fail_404["http://example.com/frag2"] = 100;  // always 404
        std::vector<std::string> screens;
        YdlHooks hooks;
        hooks.to_screen = [&](const std::string& s) { screens.push_back(s); };
        FragmentFD fd(hooks, Value::object({}),
                      [ft](const Request& r) { return (*ft)(r); });
        FragCtx ctx;
        ctx.filename = fn;
        ctx.total_frags = 3;
        fd.prepare_and_start_frag_download(ctx, Value::object({}));
        std::vector<Fragment> frags = {frag(1, "http://example.com/frag1"),
                                       frag(2, "http://example.com/frag2"),
                                       frag(3, "http://example.com/frag3")};
        bool ok = fd.download_and_append_fragments(ctx, frags, Value::object({}));
        CHECK(ok);
        CHECK_EQ(read_file(fn), "F1-data;F3-data;");
        bool saw_skip = false;
        for (const auto& s : screens) if (s.find("Skipping fragment 2") != std::string::npos) saw_skip = true;
        CHECK(saw_skip);
    }
    // 5. skip_unavailable_fragments=false: unavailable fragment fails.
    {
        std::string dir = tmpdir();
        std::string fn = dir + "/out.bin";
        auto ft = transport_with_frags(3);
        ft->fail_404["http://example.com/frag2"] = 100;
        FragmentFD fd(YdlHooks{}, Value::object({{"skip_unavailable_fragments", Value(false)}}),
                      [ft](const Request& r) { return (*ft)(r); });
        FragCtx ctx;
        ctx.filename = fn;
        ctx.total_frags = 3;
        fd.prepare_and_start_frag_download(ctx, Value::object({}));
        std::vector<Fragment> frags = {frag(1, "http://example.com/frag1"),
                                       frag(2, "http://example.com/frag2"),
                                       frag(3, "http://example.com/frag3")};
        bool ok = fd.download_and_append_fragments(ctx, frags, Value::object({}));
        CHECK(!ok);
    }
    // 6. AES-128 decryption, key fetched once for two fragments.
    {
        std::string dir = tmpdir();
        std::string fn = dir + "/out.bin";
        std::vector<uint8_t> key = bytes_of("0123456789abcdef");
        std::vector<uint8_t> iv = bytes_of("fedcba9876543210");
        std::string plain = "Hello, AES World! Hello, AES World! ";
        std::vector<uint8_t> padded = bytes_of(plain);
        size_t pad = 16 - (padded.size() % 16);
        for (size_t i = 0; i < pad; ++i) padded.push_back((uint8_t)pad);
        auto ft = std::make_shared<FakeTransport>();
        ft->bodies["http://example.com/key"] = std::string(key.begin(), key.end());
        auto enc = aes_cbc_encrypt_bytes(padded, key, iv);
        ft->bodies["http://example.com/frag1"] = std::string(enc.begin(), enc.end());
        ft->bodies["http://example.com/frag2"] = std::string(enc.begin(), enc.end());
        Value decrypt_info = Value::object({
            {"METHOD", Value("AES-128")},
            {"URI", Value("http://example.com/key")},
            {"IV", Value(std::string(iv.begin(), iv.end()))},
        });
        FragmentFD fd(YdlHooks{}, Value::object({}),
                      [ft](const Request& r) { return (*ft)(r); });
        FragCtx ctx;
        ctx.filename = fn;
        ctx.total_frags = 2;
        fd.prepare_and_start_frag_download(ctx, Value::object({}));
        std::vector<Fragment> frags = {frag(1, "http://example.com/frag1", decrypt_info),
                                       frag(2, "http://example.com/frag2", decrypt_info)};
        bool ok = fd.download_and_append_fragments(ctx, frags, Value::object({}));
        CHECK(ok);
        CHECK_EQ(read_file(fn), plain + plain);
        CHECK_EQ(ft->key_calls.load(), 1);
    }
    // 7. Concurrent fragment downloads keep order.
    {
        std::string dir = tmpdir();
        std::string fn = dir + "/out.bin";
        auto ft = transport_with_frags(4);
        FragmentFD fd(YdlHooks{},
                      Value::object({{"concurrent_fragment_downloads", Value(2)}}),
                      [ft](const Request& r) { return (*ft)(r); });
        FragCtx ctx;
        ctx.filename = fn;
        ctx.total_frags = 4;
        fd.prepare_and_start_frag_download(ctx, Value::object({}));
        std::vector<Fragment> frags;
        for (int i = 1; i <= 4; ++i) frags.push_back(frag(i, "http://example.com/frag" + std::to_string(i)));
        bool ok = fd.download_and_append_fragments(ctx, frags, Value::object({}));
        CHECK(ok);
        CHECK_EQ(read_file(fn), "F1-data;F2-data;F3-data;F4-data;");
    }
    // 8. Multiple ctxs in parallel.
    {
        std::string dir = tmpdir();
        auto ft = transport_with_frags(2);
        ft->bodies["http://example.com/other1"] = "O1;";
        ft->bodies["http://example.com/other2"] = "O2;";
        FragmentFD fd(YdlHooks{}, Value::object({}),
                      [ft](const Request& r) { return (*ft)(r); });
        FragCtx ctx1, ctx2;
        ctx1.filename = dir + "/a.bin";
        ctx1.total_frags = 2;
        ctx2.filename = dir + "/b.bin";
        ctx2.total_frags = 2;
        fd.prepare_and_start_frag_download(ctx1, Value::object({}));
        fd.prepare_and_start_frag_download(ctx2, Value::object({}));
        std::vector<Fragment> f1 = {frag(1, "http://example.com/frag1"),
                                    frag(2, "http://example.com/frag2")};
        std::vector<Fragment> f2 = {frag(1, "http://example.com/other1"),
                                    frag(2, "http://example.com/other2")};
        bool ok = fd.download_and_append_fragments_multiple(
            {{&ctx1, f1, Value::object({})}, {&ctx2, f2, Value::object({})}});
        CHECK(ok);
        CHECK_EQ(read_file(dir + "/a.bin"), "F1-data;F2-data;");
        CHECK_EQ(read_file(dir + "/b.bin"), "O1;O2;");
    }
    // 9. pack_func transforms fragments; finish_func appends a tail.
    {
        std::string dir = tmpdir();
        std::string fn = dir + "/out.bin";
        auto ft = transport_with_frags(2);
        FragmentFD fd(YdlHooks{}, Value::object({}),
                      [ft](const Request& r) { return (*ft)(r); });
        FragCtx ctx;
        ctx.filename = fn;
        ctx.total_frags = 2;
        fd.prepare_and_start_frag_download(ctx, Value::object({}));
        std::vector<Fragment> frags = {frag(1, "http://example.com/frag1"),
                                       frag(2, "http://example.com/frag2")};
        FragDownloadOptions opts;
        opts.pack_func = [](const std::vector<uint8_t>& c, long long) {
            return std::vector<uint8_t>(c.rbegin(), c.rend());
        };
        opts.finish_func = [] { return bytes_of("TAIL"); };
        bool ok = fd.download_and_append_fragments(ctx, frags, Value::object({}), opts);
        CHECK(ok);
        CHECK_EQ(read_file(fn), ";atad-1F;atad-2FTAIL");
    }
    // 10. Byte-range fragment sends a Range header.
    {
        std::string dir = tmpdir();
        std::string fn = dir + "/out.bin";
        auto ft = std::make_shared<FakeTransport>();
        ft->bodies["http://example.com/big"] = "0123456789ABCDEF";
        FragmentFD fd(YdlHooks{}, Value::object({}),
                      [ft](const Request& r) { return (*ft)(r); });
        FragCtx ctx;
        ctx.filename = fn;
        ctx.total_frags = 1;
        fd.prepare_and_start_frag_download(ctx, Value::object({}));
        Fragment f = frag(1, "http://example.com/big");
        f.byte_range = std::make_pair(4LL, 8LL);
        bool ok = fd.download_and_append_fragments(ctx, {f}, Value::object({}));
        CHECK(ok);
        CHECK_EQ(read_file(fn), "4567");
        CHECK_EQ(ft->ranges_seen.size(), 1u);
        CHECK_EQ(ft->ranges_seen[0], "bytes=4-7");
    }
    // 11. ytdl file round-trip.
    {
        std::string dir = tmpdir();
        FragmentFD fd(YdlHooks{}, Value::object({}), nullptr);
        FragCtx ctx;
        ctx.filename = dir + "/out.bin";
        ctx.tmpfilename = dir + "/out.bin.part";
        ctx.fragment_index = 5;
        ctx.fragment_count = 9;
        fd.write_ytdl_file(ctx);
        FragCtx ctx2;
        ctx2.filename = dir + "/out.bin";
        ctx2.tmpfilename = dir + "/out.bin.part";
        fd.read_ytdl_file(ctx2);
        CHECK_EQ(ctx2.fragment_index, 5);
        CHECK(!ctx2.ytdl_corrupt);
    }
    // 12. report_retry_fragment / report_skip_fragment smoke test.
    {
        std::vector<std::string> warns;
        YdlHooks hooks;
        hooks.deprecation_warning = [&](const std::string& s) { warns.push_back(s); };
        FragmentFD fd(hooks, Value::object({}), nullptr);
        fd.report_retry_fragment("boom", 3, 1, 2);
        CHECK(!warns.empty());
        fd.report_skip_fragment(7, "gone");
    }
    return test_finish("downloader_fragment");
}
