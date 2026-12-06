// Port of yt_dlp/socks.py (HEAD 2dac3f3).
// Python socket.socket subclass -> POSIX socket wrapper. Wire formats,
// error codes/messages and version checks mirror Python exactly.
#pragma once
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace ytdlp {

constexpr int SOCKS4_VERSION = 4;
constexpr int SOCKS4_REPLY_VERSION = 0x00;
constexpr int SOCKS5_VERSION = 5;
constexpr int SOCKS5_USER_AUTH_VERSION = 0x01;
constexpr int SOCKS5_USER_AUTH_SUCCESS = 0x00;

struct Socks4Command { static constexpr int CMD_CONNECT = 0x01; static constexpr int CMD_BIND = 0x02; };
struct Socks5Command : Socks4Command { static constexpr int CMD_UDP_ASSOCIATE = 0x03; };
struct Socks5Auth {
    static constexpr int AUTH_NONE = 0x00, AUTH_GSSAPI = 0x01, AUTH_USER_PASS = 0x02,
                         AUTH_NO_ACCEPTABLE = 0xFF;
};
struct Socks5AddressType {
    static constexpr int ATYP_IPV4 = 0x01, ATYP_DOMAINNAME = 0x03, ATYP_IPV6 = 0x04;
};
enum class ProxyType { SOCKS4 = 0, SOCKS4A = 1, SOCKS5 = 2 };

struct ProxyError : std::runtime_error {
    int code;
    ProxyError(int c, const std::string& msg) : std::runtime_error(msg), code(c) {}
};
struct InvalidVersionError : ProxyError {
    InvalidVersionError(int expected, int got);
};
struct Socks4Error : ProxyError {
    static constexpr int ERR_SUCCESS = 90;
    static const char* code_message(int code);
    explicit Socks4Error(int code);
};
struct Socks5Error : ProxyError {
    static constexpr int ERR_SUCCESS = 0x00;
    static constexpr int ERR_GENERAL_FAILURE = 0x01;
    static const char* code_message(int code);
    explicit Socks5Error(int code);
};
struct EofError : std::runtime_error { explicit EofError(const std::string& m) : std::runtime_error(m) {} };
struct TimeoutError : std::runtime_error { explicit TimeoutError(const std::string& m) : std::runtime_error(m) {} };

struct Proxy {
    ProxyType type; std::string host; int port;
    std::optional<std::string> username, password;
    bool remote_dns = true;
};

class SocksSocket {
public:
    SocksSocket();
    ~SocksSocket();
    SocksSocket(const SocksSocket&) = delete;
    SocksSocket& operator=(const SocksSocket&) = delete;
    void setproxy(ProxyType type, const std::string& addr, int port, bool rdns = true,
                  std::optional<std::string> username = std::nullopt,
                  std::optional<std::string> password = std::nullopt);
    void settimeout(double seconds); // std::nullopt-ish: <=0 means no timeout
    // address: host (domain / IPv4 / IPv6 without brackets), port
    void connect(const std::string& host, int port);
    int connect_ex(const std::string& host, int port);
    void close();
    bool is_open() const { return fd_ >= 0; }
    int fd() const { return fd_; }
    std::vector<uint8_t> recvall(size_t cnt);
    std::vector<uint8_t> recv_some(size_t cnt); // one recv, empty on EOF
    void sendall(const std::vector<uint8_t>& data);
    void sendall(const std::string& data);
private:
    struct Resolved { int family = 0; std::vector<uint8_t> ip; bool has_ip = false; };
    Resolved resolve_address(const std::string& dest,
                             const std::optional<std::vector<uint8_t>>& def,
                             bool use_remote_dns, int family_hint = 0);
    void check_response_version(int expected, int got);
    std::pair<uint32_t, int> setup_socks4(const std::string& host, int port, bool is_4a);
    void socks5_auth();
    std::pair<std::vector<uint8_t>, int> setup_socks5(const std::string& host, int port);
    int raw_connect(const std::string& host, int port); // 0 ok, else errno
    void apply_timeout();
    int fd_ = -1;
    std::optional<Proxy> proxy_;
    std::optional<double> timeout_;
};

} // namespace ytdlp
