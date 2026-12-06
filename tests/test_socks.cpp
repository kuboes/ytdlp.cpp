// Tests for socks, mirroring yt_dlp test/test_socks.py (HTTP context only).
// A fake SOCKS4/5 server runs on 127.0.0.1 (or ::1) in-process; the client
// connects through it and then does a plain HTTP GET /socks_info, exactly
// like the Python test's HTTP handler.
#include "test_common.hpp"
#include "../src/socks.hpp"
#include <arpa/inet.h>
#include <cstring>
#include <netdb.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <csignal>
#include <thread>
#include <unistd.h>
using namespace ytdlp;

struct Opts {
    std::optional<std::pair<std::string,std::string>> auth;
    std::string user_id; // socks4 expected user ("" = none)
    int reply = 0;       // socks5 status / socks4 cd (0 = success/90)
    double sleep_s = 0;
    bool bad_version = false;
};
struct Server {
    int listen_fd = -1; int port = 0; std::thread th;
    Server() = default;
    Server(const Server&) = delete; Server& operator=(const Server&) = delete;
    Server(Server&& o) noexcept : listen_fd(o.listen_fd), port(o.port), th(std::move(o.th)) { o.listen_fd = -1; }
    Server& operator=(Server&& o) noexcept { if (this != &o) { listen_fd = o.listen_fd; port = o.port; th = std::move(o.th); o.listen_fd = -1; } return *this; }
    ~Server() { if (listen_fd >= 0) { ::shutdown(listen_fd, SHUT_RDWR); ::close(listen_fd); } if (th.joinable()) th.join(); }
};
// buffered reader over a fd
struct Reader {
    int fd; std::string buf;
    bool fill() { char b[4096]; ssize_t n = ::recv(fd, b, sizeof(b), 0); if (n <= 0) return false; buf.append(b, (size_t)n); return true; }
    std::vector<uint8_t> exact(size_t n) {
        std::vector<uint8_t> out;
        while (out.size() < n) {
            if (buf.empty() && !fill()) throw EofError("server eof");
            size_t take = std::min(n - out.size(), buf.size());
            out.insert(out.end(), buf.begin(), buf.begin() + (long)take); buf.erase(0, take);
        } return out;
    }
    uint8_t byte() { auto v = exact(1); return v[0]; }
    std::string until_null() {
        std::string s; while (true) { if (buf.empty() && !fill()) break; char c = buf[0]; buf.erase(0,1); if (c == 0) break; s += c; } return s;
    }
    std::string until_double_crlf() {
        std::string s;
        while (s.find("\r\n\r\n") == std::string::npos) {
            if (buf.empty() && !fill()) break;
            s += buf; buf.clear();
        } return s;
    }
};
static std::string json_escape_s(const std::string& s) {
    std::string o; for (char c : s) { if (c == '"') o += "\\\""; else if (c == '\\') o += "\\\\"; else o += c; } return o;
}
static std::string peer_ip(int fd) {
    sockaddr_storage a{}; socklen_t n = sizeof(a);
    if (getpeername(fd, (sockaddr*)&a, &n) != 0) return "";
    char b[64]; if (a.ss_family == AF_INET) inet_ntop(AF_INET, &((sockaddr_in*)&a)->sin_addr, b, sizeof(b));
    else inet_ntop(AF_INET6, &((sockaddr_in6*)&a)->sin6_addr, b, sizeof(b));
    return b;
}
static void send_all_fd(int fd, const std::vector<uint8_t>& d) {
    size_t off = 0; while (off < d.size()) { ssize_t n = ::send(fd, d.data()+off, d.size()-off, MSG_NOSIGNAL); if (n <= 0) return; off += (size_t)n; }
}
static std::vector<uint8_t> pack8(std::initializer_list<int> xs) { std::vector<uint8_t> v; for (int x: xs) v.push_back((uint8_t)x); return v; }

static void handle5(int fd, Opts o) {
    Reader r{fd, ""};
    if (o.sleep_s > 0) { std::this_thread::sleep_for(std::chrono::duration<double>(o.sleep_s)); }
    try {
        auto h = r.exact(2); int ver = h[0], nmethods = h[1];
        (void)ver;
        auto methods = r.exact((size_t)nmethods);
        std::string auth_methods = "[";
        for (size_t i = 0; i < methods.size(); ++i) { if (i) auth_methods += ","; auth_methods += std::to_string(methods[i]); }
        auth_methods += "]";
        bool has_up = false, has_none = false;
        for (auto m : methods) { if (m == 2) has_up = true; if (m == 0) has_none = true; }
        int reply = o.reply ? o.reply : 0;
        if (o.auth && !has_up) { send_all_fd(fd, pack8({5, 0xFF})); return; }
        if (has_up) {
            send_all_fd(fd, pack8({o.bad_version ? 4 : 5, 2}));
            auto a = r.exact(2); int ulen = a[1];
            std::string user((char*)r.exact((size_t)ulen).data(), (size_t)ulen);
            int plen = r.byte();
            auto pwv = r.exact((size_t)plen); std::string pass(pwv.begin(), pwv.end());
            if (o.auth && user == o.auth->first && pass == o.auth->second) send_all_fd(fd, pack8({1, 0}));
            else { send_all_fd(fd, pack8({1, 1})); return; }
        } else if (has_none) {
            send_all_fd(fd, pack8({o.bad_version ? 4 : 5, 0}));
        } else { send_all_fd(fd, pack8({5, 0xFF})); return; }
        auto req = r.exact(4); int cmd = req[1], atype = req[3];
        std::string ipv4, domain, ipv6;
        if (atype == 1) { auto v = r.exact(4); char b[32]; inet_ntop(AF_INET, v.data(), b, sizeof(b)); ipv4 = b; }
        else if (atype == 3) { int l = r.byte(); auto v = r.exact((size_t)l); domain.assign(v.begin(), v.end()); }
        else if (atype == 4) { auto v = r.exact(16); char b[64]; inet_ntop(AF_INET6, v.data(), b, sizeof(b)); ipv6 = b; }
        auto pb = r.exact(2); int port = (pb[0] << 8) | pb[1];
        std::vector<uint8_t> resp = pack8({5, reply, 0, 1});
        resp.insert(resp.end(), {127, 0, 0, 1}); resp.push_back(40000 >> 8); resp.push_back(40000 & 0xff);
        send_all_fd(fd, resp);
        if (reply != 0) return;
        (void)r.until_double_crlf();
        std::string peer = peer_ip(fd);
        std::string body = "{\"version\":5,\"auth_methods\":" + auth_methods + ",\"command\":" + std::to_string(cmd) +
            ",\"ipv4_address\":" + (ipv4.empty() ? "null" : "\"" + ipv4 + "\"") +
            ",\"domain_address\":" + (domain.empty() ? "null" : "\"" + json_escape_s(domain) + "\"") +
            ",\"ipv6_address\":" + (ipv6.empty() ? "null" : "\"" + ipv6 + "\"") +
            ",\"port\":" + std::to_string(port) + ",\"client_address\":[\"" + peer + "\",0]}";
        std::string http = "HTTP/1.0 200 OK\r\nContent-Type: application/json\r\nContent-Length: " + std::to_string(body.size()) + "\r\n\r\n" + body;
        send_all_fd(fd, std::vector<uint8_t>(http.begin(), http.end()));
    } catch (...) { /* client went away */ }
}
static void handle4(int fd, Opts o) {
    Reader r{fd, ""};
    if (o.sleep_s > 0) { std::this_thread::sleep_for(std::chrono::duration<double>(o.sleep_s)); }
    try {
        auto h = r.exact(8); int ver = h[0], cmd = h[1];
        int port = (h[2] << 8) | h[3];
        uint32_t ip = ((uint32_t)h[4] << 24) | ((uint32_t)h[5] << 16) | ((uint32_t)h[6] << 8) | h[7];
        if (ver != 4) return;
        bool use_dns = ip > 0 && ip <= 0xFF;
        std::string ipv4, domain;
        if (!use_dns) { char b[32]; uint32_t be = htonl(ip); inet_ntop(AF_INET, &be, b, sizeof(b)); ipv4 = b; }
        std::string user = r.until_null();
        if (user != o.user_id) { send_all_fd(fd, pack8({0, 93, 0, 0, 0, 0, 0, 0})); return; }
        if (use_dns) domain = r.until_null();
        int cd = o.reply ? o.reply : 90;
        std::vector<uint8_t> resp = pack8({0, cd, (port >> 8) & 0xff, port & 0xff, 127, 0, 0, 1});
        // Python test server sends port 40000, not the dest port, in the reply
        resp[2] = 40000 >> 8; resp[3] = 40000 & 0xff;
        if (o.bad_version) resp[0] = 1;
        send_all_fd(fd, resp);
        if (cd != 90) return;
        (void)r.until_double_crlf();
        std::string peer = peer_ip(fd);
        std::string body = "{\"version\":4,\"command\":" + std::to_string(cmd) +
            ",\"ipv4_address\":" + (ipv4.empty() ? "null" : "\"" + ipv4 + "\"") +
            ",\"domain_address\":" + (domain.empty() ? "null" : "\"" + json_escape_s(domain) + "\"") +
            ",\"port\":" + std::to_string(port) + ",\"client_address\":[\"" + peer + "\",0]}";
        std::string http = "HTTP/1.0 200 OK\r\nContent-Type: application/json\r\nContent-Length: " + std::to_string(body.size()) + "\r\n\r\n" + body;
        send_all_fd(fd, std::vector<uint8_t>(http.begin(), http.end()));
    } catch (...) {}
}

static Server start_server(bool v5, Opts o, const std::string& bind_ip = "127.0.0.1") {
    Server s;
    int fam = bind_ip.find(':') != std::string::npos ? AF_INET6 : AF_INET;
    s.listen_fd = ::socket(fam, SOCK_STREAM, 0);
    int one = 1; setsockopt(s.listen_fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
    if (fam == AF_INET) {
        sockaddr_in a{}; a.sin_family = AF_INET; a.sin_port = 0; inet_pton(AF_INET, bind_ip.c_str(), &a.sin_addr);
        bind(s.listen_fd, (sockaddr*)&a, sizeof(a));
    } else {
        sockaddr_in6 a{}; a.sin6_family = AF_INET6; a.sin6_port = 0; inet_pton(AF_INET6, bind_ip.c_str(), &a.sin6_addr);
        bind(s.listen_fd, (sockaddr*)&a, sizeof(a));
    }
    listen(s.listen_fd, 4);
    sockaddr_storage a{}; socklen_t n = sizeof(a); getsockname(s.listen_fd, (sockaddr*)&a, &n);
    s.port = fam == AF_INET ? ntohs(((sockaddr_in*)&a)->sin_port) : ntohs(((sockaddr_in6*)&a)->sin6_port);
    int lfd = s.listen_fd;
    s.th = std::thread([lfd, v5, o]() {
        int fd = accept(lfd, nullptr, nullptr);
        if (fd < 0) return;
        if (v5) handle5(fd, o); else handle4(fd, o);
        ::close(fd);
    });
    return s;
}
static std::string proxy_addr(const Server& s, const std::string& ip = "127.0.0.1") {
    return ip + ":" + std::to_string(s.port);
}
static std::string do_http(ProxyType type, const std::string& proxy_host, int proxy_port,
                           const std::string& target, int tport = 40000, bool rdns = true,
                           std::optional<std::string> user = std::nullopt,
                           std::optional<std::string> pass = std::nullopt,
                           std::optional<double> timeout = std::nullopt) {
    SocksSocket s; s.setproxy(type, proxy_host, proxy_port, rdns, user, pass);
    if (timeout) s.settimeout(*timeout);
    s.connect(target, tport);
    s.sendall("GET /socks_info HTTP/1.0\r\nHost: x\r\n\r\n");
    std::string all;
    while (true) { auto chunk = s.recv_some(4096); if (chunk.empty()) break; all.append(chunk.begin(), chunk.end()); }
    auto p = all.find("\r\n\r\n"); return p == std::string::npos ? all : all.substr(p + 4);
}
static bool contains(const std::string& s, const std::string& sub) { return s.find(sub) != std::string::npos; }

int main() { std::signal(SIGPIPE, SIG_IGN);
    // error message tables
    CHECK_EQ(std::string(Socks4Error(91).what()), "request rejected or failed");
    CHECK_EQ(std::string(Socks4Error(93).what()), "request rejected because the client program and identd report different user-ids");
    CHECK_EQ(std::string(Socks5Error(0x05).what()), "Connection refused");
    CHECK_EQ(std::string(Socks5Error(0xFF).what()), "all offered authentication methods were rejected");
    CHECK_EQ(Socks4Error(91).code, 91);
    CHECK_EQ(InvalidVersionError(5, 4).code, 0);
    CHECK(contains(InvalidVersionError(5, 4).what(), "05"));

    { auto sv = start_server(false, {}); auto b = do_http(ProxyType::SOCKS4, "127.0.0.1", sv.port, "127.0.0.1");
      CHECK(contains(b, "\"version\":4")); }
    { auto sv = start_server(false, {.user_id = "user"});
      bool threw = false; try { do_http(ProxyType::SOCKS4, "127.0.0.1", sv.port, "127.0.0.1"); } catch (ProxyError&) { threw = true; } CHECK(threw); }
    { auto sv = start_server(false, {.user_id = "user"}); auto b = do_http(ProxyType::SOCKS4, "127.0.0.1", sv.port, "127.0.0.1", 40000, true, "user", "");
      CHECK(contains(b, "\"version\":4")); }
    { auto sv = start_server(false, {}); auto b = do_http(ProxyType::SOCKS4A, "127.0.0.1", sv.port, "127.0.0.1");
      CHECK(contains(b, "\"ipv4_address\":\"127.0.0.1\"")); CHECK(!contains(b, "\"domain_address\":\"127.0.0.1\"")); }
    { auto sv = start_server(false, {}); auto b = do_http(ProxyType::SOCKS4A, "127.0.0.1", sv.port, "localhost");
      CHECK(contains(b, "\"ipv4_address\":null")); CHECK(contains(b, "\"domain_address\":\"localhost\"")); }
    for (int code : {91, 92, 93}) {
        auto sv = start_server(false, {.reply = code});
        bool threw = false; try { do_http(ProxyType::SOCKS4, "127.0.0.1", sv.port, "127.0.0.1"); } catch (ProxyError& e) { threw = true; CHECK_EQ(e.code, code); } CHECK(threw);
    }
    { auto sv = start_server(false, {.bad_version = true});
      bool threw = false; try { do_http(ProxyType::SOCKS4, "127.0.0.1", sv.port, "127.0.0.1"); } catch (InvalidVersionError&) { threw = true; } CHECK(threw); }
    { auto sv = start_server(false, {.sleep_s = 2});
      bool threw = false; try { do_http(ProxyType::SOCKS4, "127.0.0.1", sv.port, "127.0.0.1", 40000, true, std::nullopt, std::nullopt, 0.5); } catch (TimeoutError&) { threw = true; } catch (std::exception&) { threw = true; } CHECK(threw); }
    { auto sv = start_server(false, {}, "::1"); auto b = do_http(ProxyType::SOCKS4, "::1", sv.port, "127.0.0.1");
      CHECK(contains(b, "\"version\":4")); CHECK(contains(b, "::1")); }

    { auto sv = start_server(true, {}); auto b = do_http(ProxyType::SOCKS5, "127.0.0.1", sv.port, "127.0.0.1");
      CHECK(contains(b, "\"version\":5")); CHECK(contains(b, "\"auth_methods\":[0]")); }
    { auto sv = start_server(true, {.auth = {{"test", "testpass"}}});
      bool threw = false; try { do_http(ProxyType::SOCKS5, "127.0.0.1", sv.port, "127.0.0.1"); } catch (ProxyError&) { threw = true; } CHECK(threw); }
    { auto sv = start_server(true, {.auth = {{"test", "testpass"}}});
      auto b = do_http(ProxyType::SOCKS5, "127.0.0.1", sv.port, "127.0.0.1", 40000, true, "test", "testpass");
      CHECK(contains(b, "\"auth_methods\":[0,2]")); }
    { auto sv = start_server(true, {}); auto b = do_http(ProxyType::SOCKS5, "127.0.0.1", sv.port, "127.0.0.1");
      CHECK(contains(b, "\"ipv4_address\":\"127.0.0.1\"")); }
    { auto sv = start_server(true, {}); auto b = do_http(ProxyType::SOCKS5, "127.0.0.1", sv.port, "localhost", 40000, false);
      CHECK(contains(b, "\"version\":5")); CHECK(contains(b, "\"ipv4_address\":\"127.0.0.1\"") || contains(b, "\"ipv6_address\":\"::1\"")); }
    { auto sv = start_server(true, {}); auto b = do_http(ProxyType::SOCKS5, "127.0.0.1", sv.port, "localhost", 40000, true);
      CHECK(contains(b, "\"ipv4_address\":null")); CHECK(contains(b, "\"domain_address\":\"localhost\"")); }
    { auto sv = start_server(true, {}); auto b = do_http(ProxyType::SOCKS5, "127.0.0.1", sv.port, "127.0.0.1", 40000, true);
      CHECK(contains(b, "\"ipv4_address\":\"127.0.0.1\"")); CHECK(contains(b, "\"domain_address\":null")); }
    { auto sv = start_server(true, {}); auto b = do_http(ProxyType::SOCKS5, "127.0.0.1", sv.port, "::1");
      CHECK(contains(b, "\"ipv6_address\":\"::1\"")); }
    for (int code : {1, 2, 3, 4, 5, 6, 7, 8}) {
        auto sv = start_server(true, {.reply = code});
        bool threw = false; try { do_http(ProxyType::SOCKS5, "127.0.0.1", sv.port, "127.0.0.1"); } catch (ProxyError& e) { threw = true; CHECK_EQ(e.code, code); } CHECK(threw);
    }
    { auto sv = start_server(true, {.bad_version = true});
      bool threw = false; try { do_http(ProxyType::SOCKS5, "127.0.0.1", sv.port, "127.0.0.1"); } catch (InvalidVersionError&) { threw = true; } CHECK(threw); }
    { auto sv = start_server(true, {.sleep_s = 2});
      bool threw = false; try { do_http(ProxyType::SOCKS5, "127.0.0.1", sv.port, "127.0.0.1", 40000, true, std::nullopt, std::nullopt, 0.5); } catch (std::exception&) { threw = true; } CHECK(threw); }
    { auto sv = start_server(true, {}, "::1"); auto b = do_http(ProxyType::SOCKS5, "::1", sv.port, "127.0.0.1");
      CHECK(contains(b, "\"version\":5")); CHECK(contains(b, "::1")); }
    // no proxy at all: direct connect to a plain HTTP server is out of scope
    // here (SocksSocket without proxy just connects); smoke-test connect_ex
    { SocksSocket s; int rc = s.connect_ex("127.0.0.1", 1); CHECK(rc != 0); }
    return test_finish("socks");
}
