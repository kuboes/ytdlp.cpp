// Port of yt_dlp/networking/ (common.py 608, exceptions.py 103,
// impersonate.py 155, websocket.py 23, _helper.py 273, plus the four
// concrete handlers _urllib.py 475, _requests.py 418, _curlcffi.py 361,
// _websockets.py 212 as capability stubs -- see below).
//
// Design notes (differences from Python, deliberate):
//  - Transport is injectable: RequestHandler::_send is virtual. Tests
//    define a FakeRH subclass; no test touches a real network.
//  - The concrete handlers (UrllibRH / RequestsRH / CurlCFFIRH /
//    WebsocketsRH) carry the exact RH_KEY, supported URL/proxy schemes,
//    features and (for curl_cffi) impersonate target map, so validate()
//    behaves like Python. Their _send() throws UnsupportedRequest:
//    this port has no libcurl / requests / websockets dependency, and
//    urllib's opener machinery (cookies, redirects, decompression) is
//    not reimplemented. README lists this as a known gap.
//  - Request.data is bytes only (Python also accepts iterables and
//    file-like objects; those are not representable here).
//  - Request.extensions is a typed map: the four base extensions
//    (cookiejar / timeout / legacy_ssl / keep_header_casing) plus
//    'impersonate' are typed values; anything else stays in `extra`
//    and is rejected by _validate, like Python's leftover-extensions
//    UnsupportedRequest.
//  - Response wraps an in-memory body (Python wraps a file-like fp).
//    read() past EOF returns empty bytes; the body is fully buffered.
//  - Python's RequestDirector.preferences is an instance set; here the
//    director starts from the global registry filled by
//    register_preference() (impersonate +1000, requests +100,
//    curl_cffi -100), which mirrors how YoutubeDL wires it up.
//  - make_ssl_context() has no SSL_CTX to build (no TLS stack is
//    linked); it returns an SslContextConfig describing the requested
//    settings, and RequestHandler::_make_sslcontext returns that.
//    ssl_load_certs / the Windows store loader have no C++ equivalent.
//  - create_connection / create_socks_proxy_socket / _socket_connect
//    are socket-level helpers of _helper.py; the port's socket layer
//    is socks.{hpp,cpp}, so they are not duplicated here.
#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include "cookies.hpp"
#include "socks.hpp"
#include "utils_errors.hpp"
#include "utils_networking.hpp"

namespace ytdlp {

inline constexpr double kDefaultTimeout = 20;

// ---- exceptions (networking/exceptions.py) ----

struct RequestError : YoutubeDLError {
    // handler: RH_KEY of the handler that raised (empty when unset,
    // Python keeps None). cause: str(cause) of the wrapped error.
    std::string handler;
    std::string cause;
    RequestError(const std::string& msg = "", const std::string& cause_ = "",
                 const std::string& handler_ = "")
        : YoutubeDLError(msg), handler(handler_), cause(cause_) {}
};

struct UnsupportedRequest : RequestError {
    using RequestError::RequestError;
};

struct TransportError : RequestError {
    using RequestError::RequestError;
};

// Forward declaration: HTTPError holds the response.
class Response;

struct HTTPError : RequestError {
    std::shared_ptr<Response> response;
    int status = 0;
    std::string reason;
    bool redirect_loop = false;
    HTTPError(std::shared_ptr<Response> response_, bool redirect_loop_ = false);
    void close();
    std::string repr() const;
};

struct NoSupportingHandlers : RequestError {
    std::vector<UnsupportedRequest> unsupported_errors;
    std::vector<std::string> unexpected_errors;  // str() of each
    NoSupportingHandlers(std::vector<UnsupportedRequest> unsupported,
                         std::vector<std::string> unexpected);
};

struct IncompleteRead : TransportError {
    int partial = 0;
    std::optional<int> expected;
    IncompleteRead(int partial_, std::optional<int> expected_ = std::nullopt,
                   const std::string& cause_ = "", const std::string& handler_ = "");
    std::string repr() const;
};

struct SSLError : TransportError {
    using TransportError::TransportError;
};
struct CertificateVerifyError : SSLError {
    using SSLError::SSLError;
};
// Named NetworkProxyError: socks.hpp already defines ProxyError
// (yt_dlp/socks.py) in this namespace.
struct NetworkProxyError : TransportError {
    using TransportError::TransportError;
};

// ---- ImpersonateTarget (networking/impersonate.py) ----

struct ImpersonateTarget {
    std::optional<std::string> client;
    std::optional<std::string> version;
    std::optional<std::string> os;
    std::optional<std::string> os_version;

    ImpersonateTarget() = default;
    ImpersonateTarget(std::optional<std::string> client_,
                      std::optional<std::string> version_ = std::nullopt,
                      std::optional<std::string> os_ = std::nullopt,
                      std::optional<std::string> os_version_ = std::nullopt);
    // Python __post_init__ validation (ValueError -> invalid_argument).
    void validate() const;
    // Python __contains__: self matches target when every set field
    // agrees (None on either side matches anything).
    bool contains(const ImpersonateTarget& target) const;
    std::string str() const;
    static ImpersonateTarget from_str(const std::string& target);
    bool operator==(const ImpersonateTarget& o) const;
    bool operator<(const ImpersonateTarget& o) const;  // None sorts as ""
};

}  // namespace ytdlp

namespace ytdlp {

// ---- Request extensions ----
// Typed values for the extensions RequestHandler understands.
// Unknown keys live in Request::extra_extensions.
using ExtensionValue = std::variant<std::monostate, bool, double, std::string,
                                     ImpersonateTarget,
                                     std::shared_ptr<YoutubeDLCookieJar>>;

struct RequestExtensions {
    std::shared_ptr<YoutubeDLCookieJar> cookiejar;  // nullopt == default jar
    std::optional<double> timeout;
    std::optional<bool> legacy_ssl;
    std::optional<bool> keep_header_casing;
    std::optional<ImpersonateTarget> impersonate;
    // Anything else: rejected by RequestHandler::_validate.
    std::map<std::string, std::string> extra;
};

// ---- Request (networking/common.py) ----

class Request {
public:
    Request(const std::string& url,
            std::optional<std::vector<uint8_t>> data = std::nullopt,
            HTTPHeaderDict headers = HTTPHeaderDict(),
            std::map<std::string, std::optional<std::string>> proxies = {},
            std::map<std::string, std::vector<std::string>> query = {},
            std::optional<std::string> method = std::nullopt,
            RequestExtensions extensions = {});

    const std::string& url() const { return url_; }
    void set_url(const std::string& url);  // normalizes; '//x' -> 'http://x'
    // Effective method: explicit, else POST when data is present, else GET.
    std::string method() const;
    void set_method(std::optional<std::string> method);
    const std::optional<std::vector<uint8_t>>& data() const { return data_; }
    // Mirrors the data setter: Content-Type defaults to
    // application/x-www-form-urlencoded when data appears, and
    // Content-Length / Content-Type are dropped when data is removed.
    void set_data(std::optional<std::vector<uint8_t>> data);
    HTTPHeaderDict& headers() { return headers_; }
    const HTTPHeaderDict& headers() const { return headers_; }
    void set_headers(HTTPHeaderDict h) { headers_ = std::move(h); }
    std::map<std::string, std::optional<std::string>>& proxies() { return proxies_; }
    const std::map<std::string, std::optional<std::string>>& proxies() const { return proxies_; }
    RequestExtensions& extensions() { return extensions_; }
    const RequestExtensions& extensions() const { return extensions_; }

    void update(const std::optional<std::string>& url = std::nullopt,
                const std::optional<std::vector<uint8_t>>& data = std::nullopt,
                const HTTPHeaderDict* headers = nullptr,
                const std::map<std::string, std::vector<std::string>>& query = {},
                const RequestExtensions* extensions = nullptr);
    Request copy() const;

private:
    std::string url_;
    std::optional<std::string> method_;  // nullopt == auto
    std::optional<std::vector<uint8_t>> data_;
    HTTPHeaderDict headers_;
    std::map<std::string, std::optional<std::string>> proxies_;
    RequestExtensions extensions_;
};

// HEAD / PATCH / PUT factory helpers (functools.partial in Python).
Request head_request(const std::string& url);
Request patch_request(const std::string& url);
Request put_request(const std::string& url);

// ---- Response (networking/common.py) ----

// Reason phrase for a status code (http.HTTPStatus). Empty when unknown,
// mirroring Python's `reason or HTTPStatus(status).phrase` ValueError path.
std::optional<std::string> http_status_phrase(int status);

class Response {
public:
    // headers: raw pairs in order; duplicates kept (get_header joins).
    Response(std::vector<uint8_t> body, const std::string& url,
             std::vector<std::pair<std::string, std::string>> headers,
             int status = 200, std::optional<std::string> reason = std::nullopt,
             std::map<std::string, std::string> extensions = {});
    virtual ~Response() = default;

    // Read up to amt bytes (nullopt == all remaining). Empty at EOF.
    virtual std::vector<uint8_t> read(std::optional<size_t> amt = std::nullopt);
    virtual void close();
    bool closed() const { return closed_; }

    // Get header; multiple matches joined with ', ', except Set-Cookie
    // which returns only the first (RFC 9110 5.3).
    std::optional<std::string> get_header(const std::string& name,
                                          std::optional<std::string> def = std::nullopt) const;

    const std::vector<uint8_t>& body() const { return body_; }
    const std::string& url() const { return url_; }
    const std::vector<std::pair<std::string, std::string>>& headers() const { return headers_; }
    int status() const { return status_; }
    const std::optional<std::string>& reason() const { return reason_; }
    std::map<std::string, std::string>& extensions() { return extensions_; }
    const std::map<std::string, std::string>& extensions() const { return extensions_; }

protected:
    std::vector<uint8_t> body_;
    size_t pos_ = 0;
    bool closed_ = false;
    std::string url_;
    std::vector<std::pair<std::string, std::string>> headers_;
    int status_;
    std::optional<std::string> reason_;
    std::map<std::string, std::string> extensions_;
};

// ---- WebSocket (networking/websocket.py) ----

class WebSocketResponse : public Response {
public:
    using Response::Response;
    // Base implementations raise (Python: NotImplementedError).
    virtual void send(const std::vector<uint8_t>& message);
    virtual void send(const std::string& message);  // text frame
    virtual std::vector<uint8_t> recv();
};

}  // namespace ytdlp

namespace ytdlp {

// ---- RequestHandler (networking/common.py) ----

enum class Feature { AllProxy, NoProxy };

// Logger callbacks. Python passes a YoutubeDL logger object; here the
// handler only needs stdout (verbose/debug) and error sinks.
struct HandlerLogger {
    std::function<void(const std::string&)> stdout = [](const std::string&) {};
    std::function<void(const std::string&)> error = [](const std::string&) {};
};

struct ClientCertConfig {
    std::optional<std::string> client_certificate;
    std::optional<std::string> client_certificate_key;
    std::optional<std::string> client_certificate_password;
};

// Description of the SSL context make_ssl_context() would build.
// No TLS stack is linked in this port, so this is data, not a context.
struct SslContextConfig {
    bool verify = true;
    bool legacy_support = false;
    bool use_certifi = true;
    std::optional<std::string> keylog_file;  // $SSLKEYLOGFILE
    ClientCertConfig client_cert;
};

SslContextConfig make_ssl_context(bool verify = true,
                                  std::optional<std::string> client_certificate = std::nullopt,
                                  std::optional<std::string> client_certificate_key = std::nullopt,
                                  std::optional<std::string> client_certificate_password = std::nullopt,
                                  bool legacy_support = false, bool use_certifi = true);

class RequestHandler {
public:
    // RH_NAME / RH_KEY in Python are classproperties derived from the
    // class name (trailing 'RH' stripped). Subclasses override these.
    virtual std::string rh_name() const = 0;
    virtual std::string rh_key() const = 0;

    virtual ~RequestHandler() = default;

    RequestHandler(HandlerLogger logger = HandlerLogger(),
                   HTTPHeaderDict headers = HTTPHeaderDict(),
                   std::shared_ptr<YoutubeDLCookieJar> cookiejar = nullptr,
                   std::optional<double> timeout = std::nullopt,
                   std::map<std::string, std::optional<std::string>> proxies = {},
                   std::optional<std::string> source_address = std::nullopt,
                   bool verbose = false, bool prefer_system_certs = false,
                   ClientCertConfig client_cert = ClientCertConfig(),
                   bool verify = true, bool legacy_ssl_support = false);

    // Supported schemes / proxy schemes / features. Empty set means
    // "no check" only when the pointer is null (Python None); an empty
    // vector means "nothing supported". Mirrors _SUPPORTED_* = None.
    virtual std::optional<std::set<std::string>> supported_url_schemes() const { return std::set<std::string>{}; }
    virtual std::optional<std::set<std::string>> supported_proxy_schemes() const { return std::set<std::string>{}; }
    virtual std::optional<std::set<Feature>> supported_features() const { return std::set<Feature>{}; }

    void validate(const Request& request);
    // send() wraps _send() and stamps e.handler (wrap_request_errors).
    std::shared_ptr<Response> send(const Request& request);
    virtual void close() {}

    SslContextConfig make_ssl_context_config(std::optional<bool> legacy_ssl_support = std::nullopt) const;
    HTTPHeaderDict merge_headers(const HTTPHeaderDict& request_headers) const;
    // _get_headers: merged + _prepare_headers, sensitive() when
    // keep_header_casing, else a plain map.
    std::map<std::string, std::string> get_headers(const Request& request);
    double calculate_timeout(const Request& request) const;
    std::shared_ptr<YoutubeDLCookieJar> get_cookiejar(const Request& request) const;
    std::map<std::string, std::optional<std::string>> get_proxies(const Request& request) const;

    const HandlerLogger& logger() const { return logger_; }
    bool verbose() const { return verbose_; }
    double timeout() const { return timeout_; }
    const std::map<std::string, std::optional<std::string>>& proxies() const { return proxies_; }

protected:
    // Subclasses override _send (the transport) and may extend
    // _prepare_headers / _check_extensions.
    virtual std::shared_ptr<Response> _send(const Request& request) = 0;
    virtual void _prepare_headers(const Request& request, HTTPHeaderDict& headers);
    // Removes the extensions this handler understands from `remaining`;
    // leftovers are rejected by _validate. Base pops the four common
    // extensions and asserts their types (invalid_argument on mismatch).
    virtual void _check_extensions(const Request& request, std::set<std::string>& remaining);
    virtual void _validate(const Request& request);

    void check_url_scheme(const Request& request) const;
    void check_proxies(const std::map<std::string, std::optional<std::string>>& proxies) const;

    HandlerLogger logger_;
    HTTPHeaderDict headers_;
    std::shared_ptr<YoutubeDLCookieJar> cookiejar_;
    double timeout_ = kDefaultTimeout;
    std::map<std::string, std::optional<std::string>> proxies_;
    std::optional<std::string> source_address_;
    bool verbose_ = false;
    bool prefer_system_certs_ = false;
    ClientCertConfig client_cert_;
    bool verify_ = true;
    bool legacy_ssl_support_ = false;
};

// ---- RequestDirector (networking/common.py) ----

using Preference = std::function<int(const RequestHandler&, const Request&)>;

// Global preference registry (Python: _RH_PREFERENCES, filled by the
// @register_preference decorator on impersonate/requests/curl_cffi).
void register_preference(Preference pref);
const std::vector<Preference>& registered_preferences();

// Handler registry (Python: _REQUEST_HANDLERS + @register_rh).
// The registry maps RH_KEY -> a factory taking a HandlerLogger.
using HandlerFactory = std::function<std::shared_ptr<RequestHandler>(HandlerLogger)>;
void register_rh(const std::string& key, HandlerFactory factory);
std::shared_ptr<RequestHandler> create_registered_rh(const std::string& key, HandlerLogger logger = HandlerLogger());
std::vector<std::string> registered_rh_keys();

class RequestDirector {
public:
    explicit RequestDirector(HandlerLogger logger = HandlerLogger(), bool verbose = false);
    void close();
    void add_handler(std::shared_ptr<RequestHandler> handler);  // overwrites same RH_KEY
    std::shared_ptr<Response> send(const Request& request);
    const std::map<std::string, std::shared_ptr<RequestHandler>>& handlers() const { return handlers_; }
    std::vector<Preference>& preferences() { return preferences_; }

private:
    std::vector<std::shared_ptr<RequestHandler>> sorted_handlers(const Request& request);
    void print_verbose(const std::string& msg) const;

    std::map<std::string, std::shared_ptr<RequestHandler>> handlers_;
    std::vector<Preference> preferences_;
    HandlerLogger logger_;
    bool verbose_ = false;
};

// ---- ImpersonateRequestHandler (networking/impersonate.py) ----

class ImpersonateRequestHandler : public RequestHandler {
public:
    using RequestHandler::RequestHandler;
    ImpersonateRequestHandler(HandlerLogger logger, std::optional<ImpersonateTarget> impersonate,
                              HTTPHeaderDict headers = HTTPHeaderDict(),
                              std::shared_ptr<YoutubeDLCookieJar> cookiejar = nullptr,
                              std::optional<double> timeout = std::nullopt,
                              std::map<std::string, std::optional<std::string>> proxies = {},
                              std::optional<std::string> source_address = std::nullopt,
                              bool verbose = false, bool prefer_system_certs = false,
                              ClientCertConfig client_cert = ClientCertConfig(),
                              bool verify = true, bool legacy_ssl_support = false);

    // Map of supported target -> backend-specific value (here the
    // curl_cffi browser name; empty when the subclass has none), in
    // preference order (Python dict order, first match wins in
    // _resolve_target).
    virtual std::vector<std::pair<ImpersonateTarget, std::string>> supported_target_map() const { return {}; }
    std::vector<ImpersonateTarget> supported_targets() const;
    bool is_supported_target(const ImpersonateTarget& target) const;
    std::optional<ImpersonateTarget> resolve_target(const std::optional<ImpersonateTarget>& target) const;
    std::optional<ImpersonateTarget> get_request_target(const Request& request) const;
    // _get_impersonate_headers: merged headers with std_headers entries
    // removed when a target resolves, then _prepare_impersonate_headers.
    std::map<std::string, std::string> get_impersonate_headers(const Request& request);

    std::optional<ImpersonateTarget> impersonate() const { return impersonate_; }

protected:
    void _check_extensions(const Request& request, std::set<std::string>& remaining) override;
    void _validate(const Request& request) override;
    virtual void _prepare_impersonate_headers(const Request& request, HTTPHeaderDict& headers);

    std::optional<ImpersonateTarget> impersonate_;
};

// Preference: +1000 when the request or the handler wants impersonation.
int impersonate_preference(const RequestHandler& rh, const Request& request);

class WebSocketRequestHandler : public RequestHandler {
public:
    using RequestHandler::RequestHandler;
};

// ---- _helper.py ----

std::string get_redirect_method(const std::string& method, int status);

struct SocksProxyOpts {
    ProxyType proxytype = ProxyType::SOCKS5;
    std::string addr;
    int port = 1080;
    bool rdns = false;
    std::optional<std::string> username;
    std::optional<std::string> password;
};
// Throws std::invalid_argument on an unknown SOCKS scheme.
SocksProxyOpts make_socks_proxy_opts(const std::string& socks_proxy);

void add_accept_encoding_header(HTTPHeaderDict& headers,
                                const std::vector<std::string>& supported_encodings);

// InstanceStoreMixin: memoize one instance per key; close()s on clear
// (only when the instance type has a close() method, like Python's
// callable(getattr(instance, 'close', None)) check).
namespace detail {
template <typename T, typename = void>
struct has_close : std::false_type {};
template <typename T>
struct has_close<T, std::void_t<decltype(std::declval<T&>().close())>> : std::true_type {};
template <typename T>
void maybe_close(const std::shared_ptr<T>& inst) {
    if constexpr (has_close<T>::value) {
        if (inst) inst->close();
    }
}
}  // namespace detail

template <typename T>
class InstanceStore {
public:
    using Factory = std::function<std::shared_ptr<T>(const std::string& key)>;
    std::shared_ptr<T> get_instance(const std::string& key, const Factory& create) {
        for (const auto& [k, inst] : instances_)
            if (k == key) return inst;
        auto inst = create(key);
        instances_.emplace_back(key, inst);
        return inst;
    }
    void clear_instances() {
        for (const auto& [k, inst] : instances_) detail::maybe_close(inst);
        instances_.clear();
    }
    size_t size() const { return instances_.size(); }

private:
    std::vector<std::pair<std::string, std::shared_ptr<T>>> instances_;
};

// ---- Concrete handlers (capability stubs) ----
// validate() is fully live (schemes / proxies / features / extensions);
// _send() throws UnsupportedRequest naming the missing library, because
// this port links no libcurl / requests / websockets and does not
// reimplement urllib's opener machinery.

class UrllibRH : public RequestHandler {
public:
    static const std::vector<std::string> kSupportedEncodings;  // gzip, deflate
    UrllibRH(HandlerLogger logger = HandlerLogger(), bool enable_file_urls = false,
             HTTPHeaderDict headers = HTTPHeaderDict(),
             std::shared_ptr<YoutubeDLCookieJar> cookiejar = nullptr,
             std::optional<double> timeout = std::nullopt,
             std::map<std::string, std::optional<std::string>> proxies = {},
             std::optional<std::string> source_address = std::nullopt,
             bool verbose = false, bool prefer_system_certs = false,
             ClientCertConfig client_cert = ClientCertConfig(),
             bool verify = true, bool legacy_ssl_support = false);
    std::string rh_name() const override { return "Urllib"; }
    std::string rh_key() const override { return "Urllib"; }
    std::optional<std::set<std::string>> supported_url_schemes() const override;
    std::optional<std::set<std::string>> supported_proxy_schemes() const override;
    std::optional<std::set<Feature>> supported_features() const override;
    bool enable_file_urls() const { return enable_file_urls_; }

protected:
    std::shared_ptr<Response> _send(const Request& request) override;
    void _prepare_headers(const Request& request, HTTPHeaderDict& headers) override;

private:
    bool enable_file_urls_ = false;
};

// redirect_request() from _urllib.py's RedirectHandler: builds the
// follow-up request for a 301/302/303/307/308, stripping Cookie and
// Proxy-Authorization always, Authorization on cross-origin redirects,
// and the body + Content-* headers when the method changes to GET/HEAD.
Request urllib_redirect_request(const Request& req, int code,
                                const std::vector<std::pair<std::string, std::string>>& resp_headers,
                                const std::string& new_url);
// update_Request() from _urllib.py.
void update_request(Request& req, const std::optional<std::string>& url = std::nullopt,
                    const std::optional<std::vector<uint8_t>>& data = std::nullopt,
                    const HTTPHeaderDict* headers = nullptr,
                    const std::map<std::string, std::vector<std::string>>& query = {});

class RequestsRH : public RequestHandler {
public:
    using RequestHandler::RequestHandler;
    std::string rh_name() const override { return "Requests"; }
    std::string rh_key() const override { return "Requests"; }
    std::optional<std::set<std::string>> supported_url_schemes() const override;
    std::optional<std::set<std::string>> supported_proxy_schemes() const override;
    std::optional<std::set<Feature>> supported_features() const override;

protected:
    std::shared_ptr<Response> _send(const Request& request) override;
    void _prepare_headers(const Request& request, HTTPHeaderDict& headers) override;
};

int requests_preference(const RequestHandler& rh, const Request& request);

class CurlCFFIRH : public ImpersonateRequestHandler {
public:
    using ImpersonateRequestHandler::ImpersonateRequestHandler;
    std::string rh_name() const override { return "curl_cffi"; }
    std::string rh_key() const override { return "curl_cffi"; }
    std::optional<std::set<std::string>> supported_url_schemes() const override;
    std::optional<std::set<std::string>> supported_proxy_schemes() const override;
    std::optional<std::set<Feature>> supported_features() const override;
    // The full BROWSER_TARGETS table (curl_cffi 0.5..0.15), ordered as
    // Python builds _SUPPORTED_IMPERSONATE_TARGET_MAP for the newest
    // version: deprioritized targets last, mobile OS last, tor < edge <
    // firefox < safari < chrome, newest version first.
    std::vector<std::pair<ImpersonateTarget, std::string>> supported_target_map() const override;

protected:
    std::shared_ptr<Response> _send(const Request& request) override;
    void _check_extensions(const Request& request, std::set<std::string>& remaining) override;
};

int curl_cffi_preference(const RequestHandler& rh, const Request& request);

class WebsocketsRH : public WebSocketRequestHandler {
public:
    using WebSocketRequestHandler::WebSocketRequestHandler;
    std::string rh_name() const override { return "websockets"; }
    std::string rh_key() const override { return "websockets"; }
    std::optional<std::set<std::string>> supported_url_schemes() const override;
    std::optional<std::set<std::string>> supported_proxy_schemes() const override;
    std::optional<std::set<Feature>> supported_features() const override;

protected:
    std::shared_ptr<Response> _send(const Request& request) override;
    void _check_extensions(const Request& request, std::set<std::string>& remaining) override;
    void _prepare_headers(const Request& request, HTTPHeaderDict& headers) override;
};

}  // namespace ytdlp
