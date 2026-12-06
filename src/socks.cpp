// Port of yt_dlp/socks.py
#include "socks.hpp"
#include <arpa/inet.h>
#include <cerrno>
#include <cstring>
#include <netdb.h>
#include <system_error>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/types.h>
#include <unistd.h>

namespace ytdlp {

const char* Socks4Error::code_message(int code) {
    switch (code) {
        case 91: return "request rejected or failed";
        case 92: return "request rejected because SOCKS server cannot connect to identd on the client";
        case 93: return "request rejected because the client program and identd report different user-ids";
        default: return "unknown error";
    }
}
Socks4Error::Socks4Error(int code) : ProxyError(code, code_message(code)) {}
const char* Socks5Error::code_message(int code) {
    switch (code) {
        case 0x01: return "general SOCKS server failure";
        case 0x02: return "connection not allowed by ruleset";
        case 0x03: return "Network unreachable";
        case 0x04: return "Host unreachable";
        case 0x05: return "Connection refused";
        case 0x06: return "TTL expired";
        case 0x07: return "Command not supported";
        case 0x08: return "Address type not supported";
        case 0xFE: return "unknown username or invalid password";
        case 0xFF: return "all offered authentication methods were rejected";
        default: return "unknown error";
    }
}
Socks5Error::Socks5Error(int code) : ProxyError(code, code_message(code)) {}
InvalidVersionError::InvalidVersionError(int expected, int got)
    : ProxyError(0, "Invalid response version from server. Expected " +
                    [&]{ char b[8]; std::snprintf(b, sizeof(b), "%02x", expected); return std::string(b); }() +
                    " got " +
                    [&]{ char b[8]; std::snprintf(b, sizeof(b), "%02x", got); return std::string(b); }()) {}

SocksSocket::SocksSocket() = default;
SocksSocket::~SocksSocket() { close(); }
void SocksSocket::close() { if (fd_ >= 0) { ::close(fd_); fd_ = -1; } }
void SocksSocket::setproxy(ProxyType t, const std::string& addr, int port, bool rdns,
                           std::optional<std::string> u, std::optional<std::string> p) {
    proxy_ = Proxy{t, addr, port, std::move(u), std::move(p), rdns};
}
void SocksSocket::settimeout(double seconds) {
    timeout_ = seconds; apply_timeout();
}
void SocksSocket::apply_timeout() {
    if (fd_ < 0 || !timeout_) return;
    timeval tv{};
    tv.tv_sec = (time_t)*timeout_;
    tv.tv_usec = (suseconds_t)((*timeout_ - tv.tv_sec) * 1000000);
    setsockopt(fd_, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    setsockopt(fd_, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
}

static void append_u8(std::vector<uint8_t>& v, uint8_t x) { v.push_back(x); }
static void append_u16be(std::vector<uint8_t>& v, uint16_t x) { v.push_back((uint8_t)(x >> 8)); v.push_back((uint8_t)x); }
static void append_u32be(std::vector<uint8_t>& v, uint32_t x) {
    v.push_back((uint8_t)(x >> 24)); v.push_back((uint8_t)(x >> 16)); v.push_back((uint8_t)(x >> 8)); v.push_back((uint8_t)x);
}

std::vector<uint8_t> SocksSocket::recv_some(size_t cnt) {
    std::vector<uint8_t> buf(cnt);
    ssize_t n = ::recv(fd_, buf.data(), cnt, 0);
    if (n < 0) {
        if (errno == EAGAIN || errno == EWOULDBLOCK) throw TimeoutError("timed out");
        throw std::system_error(errno, std::generic_category(), "recv failed");
    }
    buf.resize((size_t)n);
    return buf;
}
std::vector<uint8_t> SocksSocket::recvall(size_t cnt) {
    std::vector<uint8_t> data;
    while (data.size() < cnt) {
        auto cur = recv_some(cnt - data.size());
        if (cur.empty())
            throw EofError(std::to_string(cnt - data.size()) + " bytes missing");
        data.insert(data.end(), cur.begin(), cur.end());
    }
    return data;
}
void SocksSocket::sendall(const std::vector<uint8_t>& data) {
    size_t off = 0;
    while (off < data.size()) {
        ssize_t n = ::send(fd_, data.data() + off, data.size() - off, MSG_NOSIGNAL);
        if (n < 0) {
            if (errno == EAGAIN || errno == EWOULDBLOCK) throw TimeoutError("timed out");
            throw std::system_error(errno, std::generic_category(), "send failed");
        }
        off += (size_t)n;
    }
}
void SocksSocket::sendall(const std::string& s) { sendall(std::vector<uint8_t>(s.begin(), s.end())); }

int SocksSocket::raw_connect(const std::string& host, int port) {
    addrinfo hints{}; hints.ai_socktype = SOCK_STREAM; hints.ai_family = AF_UNSPEC;
    addrinfo* res = nullptr;
    std::string port_s = std::to_string(port);
    if (getaddrinfo(host.c_str(), port_s.c_str(), &hints, &res) != 0 || !res) return ECONNREFUSED;
    int last_err = ECONNREFUSED;
    for (addrinfo* ai = res; ai; ai = ai->ai_next) {
        int fd = ::socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
        if (fd < 0) { last_err = errno; continue; }
        fd_ = fd; apply_timeout();
        if (::connect(fd, ai->ai_addr, ai->ai_addrlen) == 0) { freeaddrinfo(res); return 0; }
        last_err = errno; ::close(fd); fd_ = -1;
    }
    freeaddrinfo(res);
    return last_err;
}

SocksSocket::Resolved SocksSocket::resolve_address(const std::string& dest,
    const std::optional<std::vector<uint8_t>>& def, bool use_remote_dns, int family_hint) {
    int fams[2] = {family_hint ? family_hint : AF_INET, AF_INET6};
    int n = family_hint ? 1 : 2;
    for (int i = 0; i < n; ++i) {
        uint8_t buf[16]{};
        if (inet_pton(fams[i], dest.c_str(), buf) == 1) {
            size_t len = fams[i] == AF_INET ? 4 : 16;
            return {fams[i], std::vector<uint8_t>(buf, buf + len), true};
        }
    }
    if (use_remote_dns && proxy_ && proxy_->remote_dns) {
        Resolved r; r.family = 0; r.has_ip = def.has_value();
        if (def) r.ip = *def;
        return r;
    }
    addrinfo hints{}; hints.ai_socktype = SOCK_STREAM;
    hints.ai_family = family_hint ? family_hint : AF_UNSPEC;
    addrinfo* res = nullptr;
    if (getaddrinfo(dest.c_str(), nullptr, &hints, &res) != 0 || !res)
        throw std::system_error(EAI_NONAME, std::generic_category(), "getaddrinfo failed for " + dest);
    Resolved r;
    if (res->ai_family == AF_INET) {
        auto* a = (sockaddr_in*)res->ai_addr;
        r.family = AF_INET; r.ip.assign((uint8_t*)&a->sin_addr, (uint8_t*)&a->sin_addr + 4); r.has_ip = true;
    } else if (res->ai_family == AF_INET6) {
        auto* a = (sockaddr_in6*)res->ai_addr;
        r.family = AF_INET6; r.ip.assign((uint8_t*)&a->sin6_addr, (uint8_t*)&a->sin6_addr + 16); r.has_ip = true;
    }
    freeaddrinfo(res);
    if (!r.has_ip) throw std::system_error(EAI_NONAME, std::generic_category(), "no address for " + dest);
    return r;
}

void SocksSocket::check_response_version(int expected, int got) {
    if (got != expected) { close(); throw InvalidVersionError(expected, got); }
}

std::pair<uint32_t, int> SocksSocket::setup_socks4(const std::string& host, int port, bool is_4a) {
    static const std::vector<uint8_t> kDefaultDstIp = {0, 0, 0, 0xFF};
    auto res = resolve_address(host, kDefaultDstIp, is_4a, AF_INET);
    std::vector<uint8_t> packet;
    append_u8(packet, SOCKS4_VERSION); append_u8(packet, Socks4Command::CMD_CONNECT);
    append_u16be(packet, (uint16_t)port);
    packet.insert(packet.end(), res.ip.begin(), res.ip.end());
    std::string user = proxy_ && proxy_->username ? *proxy_->username : "";
    packet.insert(packet.end(), user.begin(), user.end()); packet.push_back(0);
    if (is_4a && proxy_ && proxy_->remote_dns && res.ip == kDefaultDstIp) {
        packet.insert(packet.end(), host.begin(), host.end()); packet.push_back(0);
    }
    sendall(packet);
    auto resp = recvall(8);
    int version = resp[0], code = resp[1];
    int dstport = (resp[2] << 8) | resp[3];
    uint32_t dsthost = ((uint32_t)resp[4] << 24) | ((uint32_t)resp[5] << 16) | ((uint32_t)resp[6] << 8) | resp[7];
    check_response_version(SOCKS4_REPLY_VERSION, version);
    if (code != Socks4Error::ERR_SUCCESS) { close(); throw Socks4Error(code); }
    return {dsthost, dstport};
}

void SocksSocket::socks5_auth() {
    std::vector<uint8_t> packet;
    append_u8(packet, SOCKS5_VERSION);
    std::vector<uint8_t> methods = {(uint8_t)Socks5Auth::AUTH_NONE};
    if (proxy_ && proxy_->username && proxy_->password &&
        !proxy_->username->empty() && !proxy_->password->empty())
        methods.push_back((uint8_t)Socks5Auth::AUTH_USER_PASS);
    append_u8(packet, (uint8_t)methods.size());
    packet.insert(packet.end(), methods.begin(), methods.end());
    sendall(packet);
    auto r = recvall(2);
    int version = r[0], method = r[1];
    check_response_version(SOCKS5_VERSION, version);
    bool has_creds = proxy_ && proxy_->username && proxy_->password &&
                     !proxy_->username->empty() && !proxy_->password->empty();
    if (method == Socks5Auth::AUTH_NO_ACCEPTABLE ||
        (method == Socks5Auth::AUTH_USER_PASS && !has_creds)) {
        close(); throw Socks5Error(Socks5Auth::AUTH_NO_ACCEPTABLE);
    }
    if (method == Socks5Auth::AUTH_USER_PASS) {
        std::vector<uint8_t> p2;
        append_u8(p2, SOCKS5_USER_AUTH_VERSION);
        auto add_len_data = [&](const std::string& s) {
            append_u8(p2, (uint8_t)s.size());
            p2.insert(p2.end(), s.begin(), s.end());
        };
        add_len_data(*proxy_->username); add_len_data(*proxy_->password);
        sendall(p2);
        auto r2 = recvall(2);
        check_response_version(SOCKS5_USER_AUTH_VERSION, r2[0]);
        if (r2[1] != SOCKS5_USER_AUTH_SUCCESS) { close(); throw Socks5Error(Socks5Error::ERR_GENERAL_FAILURE); }
    }
}

std::pair<std::vector<uint8_t>, int> SocksSocket::setup_socks5(const std::string& host, int port) {
    auto res = resolve_address(host, std::nullopt, true);
    socks5_auth();
    std::vector<uint8_t> packet;
    append_u8(packet, SOCKS5_VERSION); append_u8(packet, Socks5Command::CMD_CONNECT); append_u8(packet, 0);
    if (!res.has_ip) {
        append_u8(packet, Socks5AddressType::ATYP_DOMAINNAME);
        append_u8(packet, (uint8_t)host.size());
        packet.insert(packet.end(), host.begin(), host.end());
    } else if (res.family == AF_INET) {
        append_u8(packet, Socks5AddressType::ATYP_IPV4);
        packet.insert(packet.end(), res.ip.begin(), res.ip.end());
    } else if (res.family == AF_INET6) {
        append_u8(packet, Socks5AddressType::ATYP_IPV6);
        packet.insert(packet.end(), res.ip.begin(), res.ip.end());
    }
    append_u16be(packet, (uint16_t)port);
    sendall(packet);
    auto hdr = recvall(4);
    int version = hdr[0], status = hdr[1], atype = hdr[3];
    check_response_version(SOCKS5_VERSION, version);
    if (status != Socks5Error::ERR_SUCCESS) { close(); throw Socks5Error(status); }
    std::vector<uint8_t> dest;
    if (atype == Socks5AddressType::ATYP_IPV4) dest = recvall(4);
    else if (atype == Socks5AddressType::ATYP_DOMAINNAME) {
        auto l = recvall(1); dest = recvall(l[0]);
    } else if (atype == Socks5AddressType::ATYP_IPV6) dest = recvall(16);
    auto pb = recvall(2);
    int destport = (pb[0] << 8) | pb[1];
    return {dest, destport};
}

void SocksSocket::connect(const std::string& host, int port) {
    int rc = connect_ex(host, port);
    if (rc != 0) throw std::system_error(rc, std::generic_category(), "connect failed");
}
int SocksSocket::connect_ex(const std::string& host, int port) {
    if (!proxy_) return raw_connect(host, port);
    int result = raw_connect(proxy_->host, proxy_->port);
    if (result != 0) return result;
    switch (proxy_->type) {
        case ProxyType::SOCKS4: setup_socks4(host, port, false); break;
        case ProxyType::SOCKS4A: setup_socks4(host, port, true); break;
        case ProxyType::SOCKS5: setup_socks5(host, port); break;
    }
    return result;
}

} // namespace ytdlp
