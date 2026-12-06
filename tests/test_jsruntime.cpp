// Tests for jsruntime (port of yt_dlp/utils/_jsruntime.py).
// Expected values were captured by running the Python runtimes against
// fake executables first (see /tmp/ytport/probe4.py), then pinned here.
// The real provider is tested against shell scripts created in a temp
// dir (this VM has no node/deno/bun/qjs installed).
#include "test_common.hpp"
#include "../src/jsruntime.hpp"

#include <cstdio>
#include <cstdlib>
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

static std::string mk_tmpdir(const std::string& prefix) {
    std::string tmpl = "/tmp/" + prefix + "_XXXXXX";
    std::vector<char> buf(tmpl.begin(), tmpl.end());
    buf.push_back('\0');
    char* dir = ::mkdtemp(buf.data());
    return dir ? std::string(dir) : std::string();
}

static bool write_script(const std::string& path, const std::string& body) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) return false;
    out << body;
    out.close();
    return ::chmod(path.c_str(), 0755) == 0;
}

// Fake provider: canned outputs per executable path.
struct FakeProvider {
    std::map<std::string, std::optional<std::string>> outputs;
    std::map<std::string, int> calls;
    std::optional<std::string> operator()(const std::string& exe,
                                           const std::vector<std::string>& args,
                                           bool ignore_rc) {
        (void)args;
        (void)ignore_rc;
        calls[exe]++;
        auto it = outputs.find(exe);
        if (it == outputs.end()) return std::nullopt;
        return it->second;
    }
};

int main() {
    // ---- version_tuple_lenient / version_tuple_compare ----
    {
        CHECK_EQ(version_tuple_lenient("2026.12.06"), std::vector<long long>({2026, 12, 6}));
        CHECK_EQ(version_tuple_lenient("1.2-3"), std::vector<long long>({1, 2, 3}));
        CHECK_EQ(version_tuple_lenient("22.0.0"), std::vector<long long>({22, 0, 0}));
        CHECK_EQ(version_tuple_lenient("1.x"), std::vector<long long>({1, -1}));
        CHECK_EQ(version_tuple_lenient(""), std::vector<long long>({-1}));
        CHECK_EQ(version_tuple_lenient("2023.12.09"), std::vector<long long>({2023, 12, 9}));
        CHECK_EQ(version_tuple_lenient("2024-01-13"), std::vector<long long>({2024, 1, 13}));
        CHECK(version_tuple_compare({2, 3, 0}, {2, 3, 0}) == 0);
        CHECK(version_tuple_compare({2, 3, 0}, {2, 2, 9}) > 0);
        CHECK(version_tuple_compare({1, 40, 0}, {2, 3, 0}) < 0);
        CHECK(version_tuple_compare({2026, 12}, {2026, 12, 6}) < 0);  // shorter is smaller
        CHECK(version_tuple_compare({0, 9, 0}, {0}) > 0);             // quickjs-ng rule
        CHECK(version_tuple_compare({0}, {0}) == 0);
    }

    // ---- detect_exe_version ----
    {
        CHECK_EQ(detect_exe_version("deno 2.3.0 (stable)", R"(^deno (\S+))", "unknown"), "2.3.0");
        CHECK_EQ(detect_exe_version("v22.14.0", R"(^v(\S+))", "unknown"), "22.14.0");
        CHECK_EQ(detect_exe_version("QuickJS version 2024-01-13",
                                    R"(^QuickJS(?:-ng)?\s+version\s+(\S+))", "unknown"),
                 "2024-01-13");
        CHECK_EQ(detect_exe_version("QuickJS-ng version 0.9.0",
                                    R"(^QuickJS(?:-ng)?\s+version\s+(\S+))", "unknown"),
                 "0.9.0");
        CHECK_EQ(detect_exe_version("1.2.11", R"(^(\S+))", "unknown"), "1.2.11");
        CHECK_EQ(detect_exe_version("garbage", R"(^deno (\S+))", "unknown"), "unknown");
        // ^ anchors at the start only (no MULTILINE), like re.search.
        CHECK_EQ(detect_exe_version("xx\ndeno 2.0.0", R"(^deno (\S+))", "unknown"), "unknown");
    }

    // ---- runtimes with a fake provider ----
    {
        FakeProvider fake;
        fake.outputs["/bin/deno"] = "deno 2.3.0 (stable, release, x86_64-unknown-linux-gnu)\n";
        fake.outputs["/bin/deno-old"] = "deno 1.40.0\n";
        fake.outputs["/bin/bun"] = "1.2.11\n";
        fake.outputs["/bin/bun-old"] = "1.2.10\n";
        fake.outputs["/bin/node"] = "v22.14.0\n";
        fake.outputs["/bin/node-old"] = "v20.0.0\n";
        fake.outputs["/bin/qjs"] = "QuickJS version 2024-01-13\n";
        fake.outputs["/bin/qjs-old"] = "QuickJS version 2020-01-01\n";
        fake.outputs["/bin/qjsng"] = "QuickJS-ng version 0.9.0\n";
        fake.outputs["/bin/garbage"] = "garbage output\n";
        fake.outputs["/bin/empty"] = "";
        auto provider = [&](const std::string& e, const std::vector<std::string>& a, bool r) {
            return fake(e, a, r);
        };

        auto deno = DenoJsRuntime("/bin/deno", provider).info();
        CHECK(deno.has_value());
        CHECK_EQ(deno->name, "deno");
        CHECK_EQ(deno->path, "/bin/deno");
        CHECK_EQ(deno->version, "2.3.0");
        CHECK_EQ(deno->version_tuple, std::vector<long long>({2, 3, 0}));
        CHECK(deno->supported);
        auto deno_old = DenoJsRuntime("/bin/deno-old", provider).info();
        CHECK(deno_old.has_value());
        CHECK_EQ(deno_old->version, "1.40.0");
        CHECK(!deno_old->supported);

        auto bun = BunJsRuntime("/bin/bun", provider).info();
        CHECK(bun.has_value());
        CHECK_EQ(bun->name, "bun");
        CHECK_EQ(bun->version, "1.2.11");
        CHECK(bun->supported);
        CHECK(!BunJsRuntime("/bin/bun-old", provider).info()->supported);

        auto node = NodeJsRuntime("/bin/node", provider).info();
        CHECK(node.has_value());
        CHECK_EQ(node->name, "node");
        CHECK_EQ(node->version, "22.14.0");
        CHECK_EQ(node->version_tuple, std::vector<long long>({22, 14, 0}));
        CHECK(node->supported);
        auto node_old = NodeJsRuntime("/bin/node-old", provider).info();
        CHECK(node_old.has_value());
        CHECK(!node_old->supported);

        auto qjs = QuickJsRuntime("/bin/qjs", provider).info();
        CHECK(qjs.has_value());
        CHECK_EQ(qjs->name, "quickjs");
        CHECK_EQ(qjs->version, "2024-01-13");
        CHECK_EQ(qjs->version_tuple, std::vector<long long>({2024, 1, 13}));
        CHECK(qjs->supported);
        CHECK(!QuickJsRuntime("/bin/qjs-old", provider).info()->supported);
        auto qjsng = QuickJsRuntime("/bin/qjsng", provider).info();
        CHECK(qjsng.has_value());
        CHECK_EQ(qjsng->name, "quickjs-ng");
        CHECK_EQ(qjsng->version, "0.9.0");
        CHECK(qjsng->supported);  // vt (0,9,0) > (0,)

        // Garbage output: version 'unknown', unsupported.
        auto g = NodeJsRuntime("/bin/garbage", provider).info();
        CHECK(g.has_value());
        CHECK_EQ(g->version, "unknown");
        CHECK_EQ(g->version_tuple, std::vector<long long>({-1}));
        CHECK(!g->supported);
        // Empty output / missing exe: None.
        CHECK(!NodeJsRuntime("/bin/empty", provider).info().has_value());
        CHECK(!NodeJsRuntime("/bin/definitely-missing", provider).info().has_value());

        // Directory path: basename is appended (needs a real dir: isdir check).
        std::string rt_dir = mk_tmpdir("test_jsruntime_dir");
        CHECK(!rt_dir.empty());
        FakeProvider fake2;
        fake2.outputs[rt_dir + "/node"] = "v22.0.0\n";
        auto provider2 = [&](const std::string& e, const std::vector<std::string>& a, bool r) {
            return fake2(e, a, r);
        };
        auto from_dir = NodeJsRuntime(rt_dir, provider2).info();
        CHECK(from_dir.has_value());
        CHECK_EQ(from_dir->path, rt_dir + "/node");
        {
            int rc = ::system(("rm -rf " + rt_dir).c_str());
            (void)rc;
        }
        // No path: the basename itself is used.
        FakeProvider fake3;
        fake3.outputs["node"] = "v22.0.0\n";
        auto provider3 = [&](const std::string& e, const std::vector<std::string>& a, bool r) {
            return fake3(e, a, r);
        };
        auto bare = NodeJsRuntime(std::nullopt, provider3).info();
        CHECK(bare.has_value());
        CHECK_EQ(bare->path, "node");

        // info() is cached: the provider runs once.
        FakeProvider fake4;
        fake4.outputs["/bin/node"] = "v22.14.0\n";
        auto provider4 = [&](const std::string& e, const std::vector<std::string>& a, bool r) {
            return fake4(e, a, r);
        };
        NodeJsRuntime rt("/bin/node", provider4);
        CHECK(rt.info().has_value());
        CHECK(rt.info().has_value());
        CHECK_EQ(fake4.calls["/bin/node"], 1);
    }

    // ---- real provider against temp shell scripts ----
    {
        std::string dir = mk_tmpdir("test_jsruntime");
        CHECK(!dir.empty());
        CHECK(write_script(dir + "/deno",
                           "#!/bin/sh\necho \"deno 2.3.0 (stable, release, x86_64-unknown-linux-gnu)\"\n"));
        CHECK(write_script(dir + "/bun", "#!/bin/sh\necho \"1.2.11\"\n"));
        CHECK(write_script(dir + "/node", "#!/bin/sh\necho \"v22.14.0\"\n"));
        CHECK(write_script(dir + "/nodeold", "#!/bin/sh\necho \"v20.0.0\"\n"));
        CHECK(write_script(dir + "/qjs", "#!/bin/sh\necho \"QuickJS version 2024-01-13\"\nexit 1\n"));
        CHECK(write_script(dir + "/qjsng", "#!/bin/sh\necho \"QuickJS-ng version 0.9.0\"\nexit 1\n"));
        CHECK(write_script(dir + "/failer", "#!/bin/sh\necho oops\nexit 3\n"));

        auto deno = DenoJsRuntime(dir + "/deno").info();
        CHECK(deno.has_value());
        CHECK_EQ(deno->version, "2.3.0");
        CHECK(deno->supported);
        auto bun = BunJsRuntime(dir + "/bun").info();
        CHECK(bun.has_value());
        CHECK_EQ(bun->version, "1.2.11");
        CHECK(bun->supported);
        auto node = NodeJsRuntime(dir + "/node").info();
        CHECK(node.has_value());
        CHECK_EQ(node->version, "22.14.0");
        CHECK(node->supported);
        CHECK(!NodeJsRuntime(dir + "/nodeold").info()->supported);
        // qjs --help exits 1, but the return code is ignored.
        auto qjs = QuickJsRuntime(dir + "/qjs").info();
        CHECK(qjs.has_value());
        CHECK_EQ(qjs->name, "quickjs");
        CHECK_EQ(qjs->version, "2024-01-13");
        CHECK(qjs->supported);
        auto qjsng = QuickJsRuntime(dir + "/qjsng").info();
        CHECK(qjsng.has_value());
        CHECK_EQ(qjsng->name, "quickjs-ng");
        CHECK(qjsng->supported);
        // Non-zero exit without ignore_return_code: None.
        CHECK(!NodeJsRuntime(dir + "/failer").info().has_value());
        // Missing executable: None.
        CHECK(!NodeJsRuntime(dir + "/nope").info().has_value());
        CHECK(!NodeJsRuntime("definitely-not-a-real-binary-xyz").info().has_value());
        // run_exe_version_output directly.
        auto out = run_exe_version_output(dir + "/node", {"--version"}, false);
        CHECK(out.has_value());
        CHECK_EQ(*out, "v22.14.0\n");
        CHECK(!run_exe_version_output(dir + "/failer", {}, false).has_value());
        CHECK(run_exe_version_output(dir + "/failer", {}, true).has_value());
        CHECK(!run_exe_version_output(dir + "/nope", {}, false).has_value());

        int rc = ::system(("rm -rf " + dir).c_str());
        (void)rc;
    }

    return test_finish("test_jsruntime");
}
