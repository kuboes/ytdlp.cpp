// See networking.hpp for the porting notes.
#include "networking.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <regex>

#include "utils_misc.hpp"
#include "utils_url.hpp"

namespace ytdlp {

// ---- HTTPError ----

namespace {
std::string join_names(const std::vector<std::string>& names, const std::string& sep) {
    std::string out;
    for (size_t i = 0; i < names.size(); ++i) {
        if (i) out += sep;
        out += names[i];
    }
    return out;
}
}  // namespace

namespace {
std::string http_error_message(const std::shared_ptr<Response>& response, bool redirect_loop) {
    std::string msg = "HTTP Error " + std::to_string(response->status()) + ": " +
                      response->reason().value_or("");
    if (redirect_loop) msg += " (redirect loop detected)";
    return msg;
}

std::string no_handlers_message(const std::vector<UnsupportedRequest>& unsupported,
                                const std::vector<std::string>& unexpected) {
    std::map<std::string, std::vector<std::string>> err_handler_map;
    for (const auto& err : unsupported)
        err_handler_map[err.msg()].push_back(err.handler);
    std::vector<std::string> parts;
    for (const auto& [msg, handlers] : err_handler_map)
        parts.push_back(msg + " (" + join_names(handlers, ", ") + ")");
    std::string reason_str = join_names(parts, ", ");
    if (!unexpected.empty()) {
        std::string u = std::to_string(unexpected.size()) + " unexpected error(s)";
        reason_str = reason_str.empty() ? u : reason_str + " + " + u;
    }
    std::string err_str = "Unable to handle request";
    if (!reason_str.empty()) err_str += ": " + reason_str;
    return err_str;
}

std::string incomplete_read_message(int partial, std::optional<int> expected) {
    std::string msg = std::to_string(partial) + " bytes read";
    if (expected) msg += ", " + std::to_string(*expected) + " more expected";
    return msg;
}
}  // namespace

HTTPError::HTTPError(std::shared_ptr<Response> response_, bool redirect_loop_)
    : RequestError(http_error_message(response_, redirect_loop_)),
      response(std::move(response_)), redirect_loop(redirect_loop_) {
    status = response->status();
    reason = response->reason().value_or("");
}

void HTTPError::close() {
    if (response) response->close();
}

std::string HTTPError::repr() const {
    return "<HTTPError " + std::to_string(status) + ": " + reason + ">";
}

NoSupportingHandlers::NoSupportingHandlers(std::vector<UnsupportedRequest> unsupported,
                                           std::vector<std::string> unexpected)
    : RequestError(no_handlers_message(unsupported, unexpected)),
      unsupported_errors(std::move(unsupported)), unexpected_errors(std::move(unexpected)) {}

IncompleteRead::IncompleteRead(int partial_, std::optional<int> expected_,
                               const std::string& cause_, const std::string& handler_)
    : TransportError(incomplete_read_message(partial_, expected_), cause_, handler_),
      partial(partial_), expected(expected_) {}

std::string IncompleteRead::repr() const {
    return "<IncompleteRead: " + std::string(what()) + ">";
}

// ---- ImpersonateTarget ----

ImpersonateTarget::ImpersonateTarget(std::optional<std::string> client_,
                                     std::optional<std::string> version_,
                                     std::optional<std::string> os_,
                                     std::optional<std::string> os_version_)
    : client(std::move(client_)), version(std::move(version_)),
      os(std::move(os_)), os_version(std::move(os_version_)) {
    validate();
}

void ImpersonateTarget::validate() const {
    if (version && !client)
        throw std::invalid_argument("client is required if version is set");
    if (os_version && !os)
        throw std::invalid_argument("os is required if os_version is set");
}

static bool field_matches(const std::optional<std::string>& a,
                          const std::optional<std::string>& b) {
    return !a || !b || *a == *b;
}

bool ImpersonateTarget::contains(const ImpersonateTarget& target) const {
    return field_matches(client, target.client) && field_matches(version, target.version) &&
           field_matches(os, target.os) && field_matches(os_version, target.os_version);
}

std::string ImpersonateTarget::str() const {
    std::string out = join_nonempty({client, version}) + ":" + join_nonempty({os, os_version});
    while (!out.empty() && out.back() == ':') out.pop_back();
    return out;
}

ImpersonateTarget ImpersonateTarget::from_str(const std::string& target) {
    static const std::regex re(
        R"((?:([^:-]+)(?:-([^:-]+))?)?(?::(?:([^:-]+)(?:-([^:-]+))?)?)?)");
    std::smatch m;
    if (!std::regex_match(target, m, re))
        throw std::invalid_argument("Invalid impersonate target \"" + target + "\"");
    auto opt = [&](size_t i) -> std::optional<std::string> {
        return m[i].matched ? std::optional<std::string>(m[i].str()) : std::nullopt;
    };
    return ImpersonateTarget(opt(1), opt(2), opt(3), opt(4));
}

bool ImpersonateTarget::operator==(const ImpersonateTarget& o) const {
    return client == o.client && version == o.version && os == o.os &&
           os_version == o.os_version;
}

static int cmp_opt(const std::optional<std::string>& a, const std::optional<std::string>& b) {
    const std::string av = a.value_or("");
    const std::string bv = b.value_or("");
    if (av < bv) return -1;
    if (av > bv) return 1;
    return 0;
}

bool ImpersonateTarget::operator<(const ImpersonateTarget& o) const {
    if (int c = cmp_opt(client, o.client)) return c < 0;
    if (int c = cmp_opt(version, o.version)) return c < 0;
    if (int c = cmp_opt(os, o.os)) return c < 0;
    return cmp_opt(os_version, o.os_version) < 0;
}

// ---- http_status_phrase ----

std::optional<std::string> http_status_phrase(int status) {
    // http.HTTPStatus phrases (subset used by yt-dlp paths + common codes).
    switch (status) {
        case 100: return "Continue";
        case 101: return "Switching Protocols";
        case 200: return "OK";
        case 201: return "Created";
        case 202: return "Accepted";
        case 203: return "Non-Authoritative Information";
        case 204: return "No Content";
        case 205: return "Reset Content";
        case 206: return "Partial Content";
        case 300: return "Multiple Choices";
        case 301: return "Moved Permanently";
        case 302: return "Found";
        case 303: return "See Other";
        case 304: return "Not Modified";
        case 305: return "Use Proxy";
        case 307: return "Temporary Redirect";
        case 308: return "Permanent Redirect";
        case 400: return "Bad Request";
        case 401: return "Unauthorized";
        case 402: return "Payment Required";
        case 403: return "Forbidden";
        case 404: return "Not Found";
        case 405: return "Method Not Allowed";
        case 406: return "Not Acceptable";
        case 407: return "Proxy Authentication Required";
        case 408: return "Request Timeout";
        case 409: return "Conflict";
        case 410: return "Gone";
        case 411: return "Length Required";
        case 412: return "Precondition Failed";
        case 413: return "Content Too Large";
        case 414: return "URI Too Long";
        case 415: return "Unsupported Media Type";
        case 416: return "Range Not Satisfiable";
        case 417: return "Expectation Failed";
        case 418: return "I'm a Teapot";
        case 421: return "Misdirected Request";
        case 422: return "Unprocessable Content";
        case 426: return "Upgrade Required";
        case 428: return "Precondition Required";
        case 429: return "Too Many Requests";
        case 431: return "Request Header Fields Too Large";
        case 451: return "Unavailable For Legal Reasons";
        case 500: return "Internal Server Error";
        case 501: return "Not Implemented";
        case 502: return "Bad Gateway";
        case 503: return "Service Unavailable";
        case 504: return "Gateway Timeout";
        case 505: return "HTTP Version Not Supported";
        default: return std::nullopt;
    }
}

}  // namespace ytdlp

namespace ytdlp {

// ---- Request ----

namespace {
std::string normalize_request_url(const std::string& url) {
    std::string u = url;
    if (u.rfind("//", 0) == 0) u = "http:" + u;
    return normalize_url(u);
}
}  // namespace

Request::Request(const std::string& url, std::optional<std::vector<uint8_t>> data,
                 HTTPHeaderDict headers,
                 std::map<std::string, std::optional<std::string>> proxies,
                 std::map<std::string, std::vector<std::string>> query,
                 std::optional<std::string> method, RequestExtensions extensions)
    : headers_(std::move(headers)), proxies_(std::move(proxies)),
      extensions_(std::move(extensions)) {
    std::string u = url;
    if (!query.empty()) u = update_url_query(u, query);
    set_url(u);
    set_method(std::move(method));
    set_data(std::move(data));
}

void Request::set_url(const std::string& url) {
    url_ = normalize_request_url(url);
}

std::string Request::method() const {
    if (method_) return *method_;
    return data_.has_value() ? "POST" : "GET";
}

void Request::set_method(std::optional<std::string> method) {
    if (!method) {
        method_ = std::nullopt;
        return;
    }
    std::string m = *method;
    std::transform(m.begin(), m.end(), m.begin(),
                   [](unsigned char c) { return std::toupper(c); });
    method_ = m;
}

void Request::set_data(std::optional<std::vector<uint8_t>> data) {
    // Python setter, verbatim:
    //   if data == self._data and self._data is None: pop Content-Length
    //   if data != self._data:
    //       if self._data is not None: pop Content-Length
    //       self._data = data
    //   if self._data is None: pop Content-Type
    //   elif 'Content-Type' not in headers: set default
    if (data == data_ && !data_) {
        headers_.pop("Content-Length");
    }
    if (data != data_) {
        if (data_) headers_.pop("Content-Length");
        data_ = std::move(data);
    }
    if (!data_) {
        headers_.pop("Content-Type");
    } else if (!headers_.contains("Content-Type")) {
        headers_.set("Content-Type", "application/x-www-form-urlencoded");
    }
}

void Request::update(const std::optional<std::string>& url,
                     const std::optional<std::vector<uint8_t>>& data,
                     const HTTPHeaderDict* headers,
                     const std::map<std::string, std::vector<std::string>>& query,
                     const RequestExtensions* extensions) {
    if (data) set_data(data);
    if (headers) headers_.update(*headers);
    if (extensions) {
        // Python: self.extensions.update(extensions) -- typed fields
        // overwrite only when set in the argument.
        if (extensions->cookiejar) extensions_.cookiejar = extensions->cookiejar;
        if (extensions->timeout) extensions_.timeout = extensions->timeout;
        if (extensions->legacy_ssl) extensions_.legacy_ssl = extensions->legacy_ssl;
        if (extensions->keep_header_casing) extensions_.keep_header_casing = extensions->keep_header_casing;
        if (extensions->impersonate) extensions_.impersonate = extensions->impersonate;
        for (const auto& [k, v] : extensions->extra) extensions_.extra[k] = v;
    }
    set_url(update_url_query(url.value_or(url_), query));
}

Request Request::copy() const {
    Request r(url_, data_, headers_.copy(), proxies_, {}, method_, extensions_);
    return r;
}

Request head_request(const std::string& url) {
    return Request(url, std::nullopt, HTTPHeaderDict(), {}, {},
                   std::optional<std::string>("HEAD"));
}
Request patch_request(const std::string& url) {
    return Request(url, std::nullopt, HTTPHeaderDict(), {}, {},
                   std::optional<std::string>("PATCH"));
}
Request put_request(const std::string& url) {
    return Request(url, std::nullopt, HTTPHeaderDict(), {}, {},
                   std::optional<std::string>("PUT"));
}

// ---- Response ----

Response::Response(std::vector<uint8_t> body, const std::string& url,
                   std::vector<std::pair<std::string, std::string>> headers,
                   int status, std::optional<std::string> reason,
                   std::map<std::string, std::string> extensions)
    : body_(std::move(body)), url_(url), headers_(std::move(headers)),
      status_(status), extensions_(std::move(extensions)) {
    reason_ = reason ? reason : http_status_phrase(status);
}

namespace {
bool iequals_ascii(const std::string& a, const std::string& b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i)
        if (std::tolower((unsigned char)a[i]) != std::tolower((unsigned char)b[i])) return false;
    return true;
}
}  // namespace

std::vector<uint8_t> Response::read(std::optional<size_t> amt) {
    if (closed_) return {};
    size_t avail = body_.size() - pos_;
    size_t n = amt ? std::min(*amt, avail) : avail;
    std::vector<uint8_t> out(body_.begin() + (std::ptrdiff_t)pos_,
                             body_.begin() + (std::ptrdiff_t)(pos_ + n));
    pos_ += n;
    return out;
}

void Response::close() {
    closed_ = true;
    pos_ = body_.size();
}

std::optional<std::string> Response::get_header(
    const std::string& name, std::optional<std::string> def) const {
    std::vector<std::string> matches;
    for (const auto& [k, v] : headers_)
        if (iequals_ascii(k, name)) matches.push_back(v);
    if (matches.empty()) return def;
    if (HTTPHeaderDict::title_case(name) == "Set-Cookie") return matches[0];
    std::string out;
    for (size_t i = 0; i < matches.size(); ++i) {
        if (i) out += ", ";
        out += matches[i];
    }
    return out;
}

// ---- WebSocketResponse ----

void WebSocketResponse::send(const std::vector<uint8_t>&) {
    throw std::runtime_error("WebSocketResponse.send: not implemented");
}
void WebSocketResponse::send(const std::string&) {
    throw std::runtime_error("WebSocketResponse.send: not implemented");
}
std::vector<uint8_t> WebSocketResponse::recv() {
    throw std::runtime_error("WebSocketResponse.recv: not implemented");
}

}  // namespace ytdlp

namespace ytdlp {

// ---- make_ssl_context ----

SslContextConfig make_ssl_context(bool verify,
                                  std::optional<std::string> client_certificate,
                                  std::optional<std::string> client_certificate_key,
                                  std::optional<std::string> client_certificate_password,
                                  bool legacy_support, bool use_certifi) {
    SslContextConfig cfg;
    cfg.verify = verify;
    cfg.legacy_support = legacy_support;
    cfg.use_certifi = use_certifi;
    cfg.client_cert.client_certificate = std::move(client_certificate);
    cfg.client_cert.client_certificate_key = std::move(client_certificate_key);
    cfg.client_cert.client_certificate_password = std::move(client_certificate_password);
    const char* keylog = std::getenv("SSLKEYLOGFILE");
    if (keylog && *keylog) cfg.keylog_file = keylog;
    return cfg;
}

// ---- RequestHandler ----

RequestHandler::RequestHandler(HandlerLogger logger, HTTPHeaderDict headers,
                               std::shared_ptr<YoutubeDLCookieJar> cookiejar,
                               std::optional<double> timeout,
                               std::map<std::string, std::optional<std::string>> proxies,
                               std::optional<std::string> source_address, bool verbose,
                               bool prefer_system_certs, ClientCertConfig client_cert,
                               bool verify, bool legacy_ssl_support)
    : logger_(std::move(logger)), headers_(std::move(headers)),
      cookiejar_(cookiejar ? std::move(cookiejar)
                           : std::make_shared<YoutubeDLCookieJar>()),
      timeout_(timeout.value_or(kDefaultTimeout)), proxies_(std::move(proxies)),
      source_address_(std::move(source_address)), verbose_(verbose),
      prefer_system_certs_(prefer_system_certs), client_cert_(std::move(client_cert)),
      verify_(verify), legacy_ssl_support_(legacy_ssl_support) {}

SslContextConfig RequestHandler::make_ssl_context_config(
    std::optional<bool> legacy_ssl_support) const {
    return make_ssl_context(verify_, client_cert_.client_certificate,
                            client_cert_.client_certificate_key,
                            client_cert_.client_certificate_password,
                            legacy_ssl_support.value_or(legacy_ssl_support_),
                            !prefer_system_certs_);
}

HTTPHeaderDict RequestHandler::merge_headers(const HTTPHeaderDict& request_headers) const {
    HTTPHeaderDict merged = headers_;
    merged.update(request_headers);
    return merged;
}

void RequestHandler::_prepare_headers(const Request&, HTTPHeaderDict&) {}

std::map<std::string, std::string> RequestHandler::get_headers(const Request& request) {
    HTTPHeaderDict headers = merge_headers(request.headers());
    _prepare_headers(request, headers);
    if (request.extensions().keep_header_casing.value_or(false)) {
        std::map<std::string, std::string> out;
        for (const auto& [k, v] : headers.sensitive()) out[k] = v;
        return out;
    }
    std::map<std::string, std::string> out;
    for (const auto& [k, v] : headers.items()) out[k] = v;
    return out;
}

double RequestHandler::calculate_timeout(const Request& request) const {
    return request.extensions().timeout.value_or(timeout_);
}

std::shared_ptr<YoutubeDLCookieJar> RequestHandler::get_cookiejar(const Request& request) const {
    return request.extensions().cookiejar ? request.extensions().cookiejar : cookiejar_;
}

std::map<std::string, std::optional<std::string>> RequestHandler::get_proxies(
    const Request& request) const {
    return request.proxies().empty() ? proxies_ : request.proxies();
}

void RequestHandler::check_url_scheme(const Request& request) const {
    auto supported = supported_url_schemes();
    if (!supported) return;
    std::string scheme = url_parse(request.url()).scheme;
    std::transform(scheme.begin(), scheme.end(), scheme.begin(),
                   [](unsigned char c) { return std::tolower(c); });
    if (!supported->count(scheme))
        throw UnsupportedRequest("Unsupported url scheme: \"" + scheme + "\"");
}

void RequestHandler::check_proxies(
    const std::map<std::string, std::optional<std::string>>& proxies) const {
    auto features = supported_features();
    auto url_schemes = supported_url_schemes();
    auto proxy_schemes = supported_proxy_schemes();
    for (const auto& [proxy_key, proxy_url] : proxies) {
        if (!proxy_url) continue;
        if (proxy_key == "no") {
            if (features && !features->count(Feature::NoProxy))
                throw UnsupportedRequest("\"no\" proxy is not supported");
            continue;
        }
        if (proxy_key == "all") {
            if (features && !features->count(Feature::AllProxy))
                throw UnsupportedRequest("\"all\" proxy is not supported");
        }
        if (url_schemes && proxy_key != "all" &&
            !url_schemes->count(proxy_key))
            continue;  // Unlikely this handler will use this proxy.
        if (!proxy_schemes) continue;
        std::optional<std::string> scheme;
        try {
            scheme = parse_proxy_scheme(*proxy_url);
        } catch (const std::invalid_argument& e) {
            throw UnsupportedRequest("Invalid proxy url \"" + *proxy_url + "\": " + e.what());
        }
        if (!scheme)
            throw UnsupportedRequest("Proxy \"" + *proxy_url + "\" missing scheme");
        std::string lower = *scheme;
        std::transform(lower.begin(), lower.end(), lower.begin(),
                       [](unsigned char c) { return std::tolower(c); });
        if (!proxy_schemes->count(lower))
            throw UnsupportedRequest("Unsupported proxy type: \"" + lower + "\"");
    }
}

void RequestHandler::_check_extensions(const Request& request, std::set<std::string>& remaining) {
    // Type assertions (Python: assert isinstance(...)).
    const auto& ext = request.extensions();
    (void)ext;  // typed fields are always the right type by construction
    for (const char* k : {"cookiejar", "timeout", "legacy_ssl", "keep_header_casing"})
        remaining.erase(k);
}

void RequestHandler::_validate(const Request& request) {
    check_url_scheme(request);
    check_proxies(request.proxies().empty() ? proxies_ : request.proxies());
    std::set<std::string> remaining;
    for (const auto& [k, v] : request.extensions().extra) remaining.insert(k);
    // The four base extensions are always "present" conceptually; only
    // extras can be left over, plus impersonate (popped by subclasses).
    if (request.extensions().impersonate) remaining.insert("impersonate");
    _check_extensions(request, remaining);
    if (!remaining.empty()) {
        std::string keys;
        for (const auto& k : remaining) {
            if (!keys.empty()) keys += ", ";
            keys += k;
        }
        throw UnsupportedRequest("Unsupported extensions: " + keys);
    }
}

void RequestHandler::validate(const Request& request) {
    try {
        _validate(request);
    } catch (RequestError& e) {
        if (e.handler.empty()) e.handler = rh_key();
        throw;
    }
}

std::shared_ptr<Response> RequestHandler::send(const Request& request) {
    try {
        return _send(request);
    } catch (RequestError& e) {
        if (e.handler.empty()) e.handler = rh_key();
        throw;
    }
}

// ---- RequestDirector ----

namespace {
std::vector<Preference>& global_preferences() {
    static std::vector<Preference> prefs;
    return prefs;
}
std::map<std::string, HandlerFactory>& rh_registry() {
    static std::map<std::string, HandlerFactory> reg;
    return reg;
}
}  // namespace

void register_preference(Preference pref) {
    global_preferences().push_back(std::move(pref));
}
const std::vector<Preference>& registered_preferences() {
    return global_preferences();
}
void register_rh(const std::string& key, HandlerFactory factory) {
    rh_registry()[key] = std::move(factory);
}
std::shared_ptr<RequestHandler> create_registered_rh(const std::string& key, HandlerLogger logger) {
    auto it = rh_registry().find(key);
    if (it == rh_registry().end()) return nullptr;
    return it->second(std::move(logger));
}
std::vector<std::string> registered_rh_keys() {
    std::vector<std::string> keys;
    for (const auto& [k, v] : rh_registry()) keys.push_back(k);
    return keys;
}

RequestDirector::RequestDirector(HandlerLogger logger, bool verbose)
    : preferences_(global_preferences()), logger_(std::move(logger)), verbose_(verbose) {}

void RequestDirector::close() {
    for (auto& [k, h] : handlers_) h->close();
    handlers_.clear();
}

void RequestDirector::add_handler(std::shared_ptr<RequestHandler> handler) {
    handlers_[handler->rh_key()] = std::move(handler);
}

void RequestDirector::print_verbose(const std::string& msg) const {
    if (verbose_) logger_.stdout("director: " + msg);
}

std::vector<std::shared_ptr<RequestHandler>> RequestDirector::sorted_handlers(
    const Request& request) {
    std::map<std::string, int> prefs;
    for (const auto& [k, h] : handlers_) {
        int total = 0;
        for (const auto& p : preferences_) total += p(*h, request);
        prefs[k] = total;
    }
    if (verbose_) {
        std::string s = "Handler preferences for this request: ";
        bool first = true;
        for (const auto& [k, h] : handlers_) {
            if (!first) s += ", ";
            first = false;
            s += h->rh_name() + "=" + std::to_string(prefs[k]);
        }
        print_verbose(s);
    }
    std::vector<std::shared_ptr<RequestHandler>> out;
    for (const auto& [k, h] : handlers_) out.push_back(h);
    std::sort(out.begin(), out.end(), [&](const auto& a, const auto& b) {
        return prefs[a->rh_key()] > prefs[b->rh_key()];
    });
    return out;
}

std::shared_ptr<Response> RequestDirector::send(const Request& request) {
    if (handlers_.empty())
        throw RequestError("No request handlers configured");
    std::vector<UnsupportedRequest> unsupported_errors;
    std::vector<std::string> unexpected_errors;
    for (const auto& handler : sorted_handlers(request)) {
        print_verbose("Checking if \"" + handler->rh_name() + "\" supports this request.");
        try {
            handler->validate(request);
        } catch (const UnsupportedRequest& e) {
            print_verbose("\"" + handler->rh_name() + "\" cannot handle this request (reason: " +
                          std::string(e.what()) + ")");
            unsupported_errors.push_back(e);
            continue;
        }
        print_verbose("Sending request via \"" + handler->rh_name() + "\"");
        std::shared_ptr<Response> response;
        try {
            response = handler->send(request);
        } catch (const RequestError&) {
            throw;
        } catch (const std::exception& e) {
            logger_.error("[" + handler->rh_name() + "] Unexpected error: " + e.what());
            unexpected_errors.push_back(e.what());
            continue;
        }
        return response;
    }
    throw NoSupportingHandlers(unsupported_errors, unexpected_errors);
}

}  // namespace ytdlp

namespace ytdlp {

// ---- ImpersonateRequestHandler ----

ImpersonateRequestHandler::ImpersonateRequestHandler(
    HandlerLogger logger, std::optional<ImpersonateTarget> impersonate,
    HTTPHeaderDict headers, std::shared_ptr<YoutubeDLCookieJar> cookiejar,
    std::optional<double> timeout,
    std::map<std::string, std::optional<std::string>> proxies,
    std::optional<std::string> source_address, bool verbose, bool prefer_system_certs,
    ClientCertConfig client_cert, bool verify, bool legacy_ssl_support)
    : RequestHandler(std::move(logger), std::move(headers), std::move(cookiejar),
                     timeout, std::move(proxies), std::move(source_address), verbose,
                     prefer_system_certs, std::move(client_cert), verify, legacy_ssl_support),
      impersonate_(std::move(impersonate)) {}

std::vector<ImpersonateTarget> ImpersonateRequestHandler::supported_targets() const {
    std::vector<ImpersonateTarget> out;
    for (const auto& [t, v] : supported_target_map()) out.push_back(t);
    return out;
}

bool ImpersonateRequestHandler::is_supported_target(const ImpersonateTarget& target) const {
    return resolve_target(target).has_value();
}

std::optional<ImpersonateTarget> ImpersonateRequestHandler::resolve_target(
    const std::optional<ImpersonateTarget>& target) const {
    if (!target) return std::nullopt;
    for (const auto& supported : supported_targets()) {
        if (supported.contains(*target)) {
            if (verbose_)
                logger_.stdout(rh_name() + ": resolved impersonate target " + target->str() +
                               " to " + supported.str());
            return supported;
        }
    }
    return std::nullopt;
}

void ImpersonateRequestHandler::_check_extensions(const Request& request,
                                                  std::set<std::string>& remaining) {
    RequestHandler::_check_extensions(request, remaining);
    if (remaining.count("impersonate")) {
        remaining.erase("impersonate");
        if (request.extensions().impersonate && !supported_targets().empty() &&
            !is_supported_target(*request.extensions().impersonate))
            throw UnsupportedRequest("Unsupported impersonate target: " +
                                     request.extensions().impersonate->str());
    }
}

void ImpersonateRequestHandler::_validate(const Request& request) {
    RequestHandler::_validate(request);
    if (impersonate_ && !supported_targets().empty() && !is_supported_target(*impersonate_))
        throw UnsupportedRequest("Unsupported impersonate target: " + impersonate_->str());
}

std::optional<ImpersonateTarget> ImpersonateRequestHandler::get_request_target(
    const Request& request) const {
    std::optional<ImpersonateTarget> t = request.extensions().impersonate;
    if (!t) t = impersonate_;
    return resolve_target(t);
}

void ImpersonateRequestHandler::_prepare_impersonate_headers(const Request&, HTTPHeaderDict&) {}

std::map<std::string, std::string> ImpersonateRequestHandler::get_impersonate_headers(
    const Request& request) {
    HTTPHeaderDict headers = merge_headers(request.headers());
    if (get_request_target(request)) {
        // NOTE: bind std_headers() to a local first; iterating
        // std_headers().items() directly would dangle (the temporary
        // dies at the end of the for-init statement).
        HTTPHeaderDict stdh = std_headers();
        for (const auto& [k, v] : stdh.items()) {
            auto cur = headers.get(k);
            if (cur && *cur == v) headers.pop(k);
        }
    }
    _prepare_impersonate_headers(request, headers);
    if (request.extensions().keep_header_casing.value_or(false)) {
        std::map<std::string, std::string> out;
        for (const auto& [k, v] : headers.sensitive()) out[k] = v;
        return out;
    }
    std::map<std::string, std::string> out;
    for (const auto& [k, v] : headers.items()) out[k] = v;
    return out;
}

int impersonate_preference(const RequestHandler& rh, const Request& request) {
    const auto* irh = dynamic_cast<const ImpersonateRequestHandler*>(&rh);
    bool wants = request.extensions().impersonate.has_value() ||
                 (irh && irh->impersonate().has_value());
    return wants ? 1000 : 0;
}

// ---- _helper.py ----

std::string get_redirect_method(const std::string& method, int status) {
    std::string m = method;
    if (status == 303 && m != "HEAD") m = "GET";
    if ((status == 301 || status == 302) && m == "POST") m = "GET";
    return m;
}

SocksProxyOpts make_socks_proxy_opts(const std::string& socks_proxy) {
    ParsedUrl parts = url_parse(socks_proxy);
    std::string scheme = parts.scheme;
    std::transform(scheme.begin(), scheme.end(), scheme.begin(),
                   [](unsigned char c) { return std::tolower(c); });
    SocksProxyOpts opts;
    if (scheme == "socks5") {
        opts.proxytype = ProxyType::SOCKS5;
        opts.rdns = false;
    } else if (scheme == "socks5h") {
        opts.proxytype = ProxyType::SOCKS5;
        opts.rdns = true;
    } else if (scheme == "socks4") {
        opts.proxytype = ProxyType::SOCKS4;
        opts.rdns = false;
    } else if (scheme == "socks4a") {
        opts.proxytype = ProxyType::SOCKS4A;
        opts.rdns = true;
    } else {
        throw std::invalid_argument("Unknown SOCKS proxy version: " + scheme);
    }
    // url_parse splits netloc; hostname/port/userinfo need re-splitting.
    std::string netloc = parts.netloc;
    std::string userinfo;
    auto at = netloc.find('@');
    if (at != std::string::npos) {
        userinfo = netloc.substr(0, at);
        netloc = netloc.substr(at + 1);
    }
    auto colon = userinfo.find(':');
    auto unquote = [](const std::string& s) {
        std::string out;
        for (size_t i = 0; i < s.size(); ++i) {
            if (s[i] == '%' && i + 2 < s.size() &&
                std::isxdigit((unsigned char)s[i + 1]) && std::isxdigit((unsigned char)s[i + 2])) {
                auto hex = [](char c) { return std::isdigit((unsigned char)c) ? c - '0' : std::tolower((unsigned char)c) - 'a' + 10; };
                out += static_cast<char>(hex(s[i + 1]) * 16 + hex(s[i + 2]));
                i += 2;
            } else {
                out += s[i];
            }
        }
        return out;
    };
    if (!userinfo.empty()) {
        opts.username = unquote(colon == std::string::npos ? userinfo : userinfo.substr(0, colon));
        if (colon != std::string::npos) opts.password = unquote(userinfo.substr(colon + 1));
    }
    // host[:port]; IPv6 literals are bracketed.
    std::string host = netloc;
    int port = 1080;
    if (!netloc.empty() && netloc[0] == '[') {
        auto close = netloc.find(']');
        host = netloc.substr(1, close == std::string::npos ? std::string::npos : close - 1);
        if (close != std::string::npos && close + 1 < netloc.size() && netloc[close + 1] == ':')
            port = std::stoi(netloc.substr(close + 2));
    } else {
        auto c = netloc.rfind(':');
        if (c != std::string::npos) {
            host = netloc.substr(0, c);
            port = std::stoi(netloc.substr(c + 1));
        }
    }
    opts.addr = host;
    opts.port = port;
    return opts;
}

void add_accept_encoding_header(HTTPHeaderDict& headers,
                                const std::vector<std::string>& supported_encodings) {
    if (headers.contains("Accept-Encoding")) return;
    std::string joined;
    for (size_t i = 0; i < supported_encodings.size(); ++i) {
        if (i) joined += ", ";
        joined += supported_encodings[i];
    }
    headers.set("Accept-Encoding", joined.empty() ? "identity" : joined);
}

}  // namespace ytdlp

namespace ytdlp {

// ---- UrllibRH ----

const std::vector<std::string> UrllibRH::kSupportedEncodings = {"gzip", "deflate"};

UrllibRH::UrllibRH(HandlerLogger logger, bool enable_file_urls, HTTPHeaderDict headers,
                   std::shared_ptr<YoutubeDLCookieJar> cookiejar, std::optional<double> timeout,
                   std::map<std::string, std::optional<std::string>> proxies,
                   std::optional<std::string> source_address, bool verbose,
                   bool prefer_system_certs, ClientCertConfig client_cert, bool verify,
                   bool legacy_ssl_support)
    : RequestHandler(std::move(logger), std::move(headers), std::move(cookiejar), timeout,
                     std::move(proxies), std::move(source_address), verbose, prefer_system_certs,
                     std::move(client_cert), verify, legacy_ssl_support),
      enable_file_urls_(enable_file_urls) {}

std::optional<std::set<std::string>> UrllibRH::supported_url_schemes() const {
    std::set<std::string> s = {"http", "https", "data", "ftp"};
    if (enable_file_urls_) s.insert("file");
    return s;
}
std::optional<std::set<std::string>> UrllibRH::supported_proxy_schemes() const {
    return std::set<std::string>{"http", "socks4", "socks4a", "socks5", "socks5h"};
}
std::optional<std::set<Feature>> UrllibRH::supported_features() const {
    return std::set<Feature>{Feature::NoProxy, Feature::AllProxy};
}

void UrllibRH::_prepare_headers(const Request&, HTTPHeaderDict& headers) {
    add_accept_encoding_header(headers, kSupportedEncodings);
}

std::shared_ptr<Response> UrllibRH::_send(const Request&) {
    throw UnsupportedRequest(
        "UrllibRH transport is not available in this C++ port: "
        "urllib's opener machinery (cookies, redirects, decompression) "
        "is not reimplemented; inject a custom RequestHandler instead");
}

Request urllib_redirect_request(const Request& req, int code,
                                const std::vector<std::pair<std::string, std::string>>&,
                                const std::string& new_url) {
    if (code != 301 && code != 302 && code != 303 && code != 307 && code != 308)
        throw HTTPError(std::make_shared<Response>(std::vector<uint8_t>{}, req.url(), std::vector<std::pair<std::string, std::string>>{}, code));
    std::string new_method = get_redirect_method(req.method(), code);
    std::optional<std::vector<uint8_t>> new_data = req.data();
    std::vector<std::string> remove_headers = {"Cookie", "Proxy-Authorization"};
    if (should_strip_sensitive_headers(req.url(), new_url))
        remove_headers.push_back("Authorization");
    if (new_method != req.method()) {
        new_data = std::nullopt;
        remove_headers.push_back("Content-Length");
        remove_headers.push_back("Content-Type");
    }
    HTTPHeaderDict new_headers;
    for (const auto& [k, v] : req.headers().items()) {
        bool drop = false;
        for (const auto& r : remove_headers)
            if (HTTPHeaderDict::title_case(k) == r) drop = true;
        if (!drop) new_headers.set(k, v);
    }
    Request out(new_url, new_data, new_headers, req.proxies(), {},
                std::optional<std::string>(new_method));
    return out;
}

void update_request(Request& req, const std::optional<std::string>& url,
                    const std::optional<std::vector<uint8_t>>& data,
                    const HTTPHeaderDict* headers,
                    const std::map<std::string, std::vector<std::string>>& query) {
    req.update(url, data, headers, query, nullptr);
}

// ---- RequestsRH ----

std::optional<std::set<std::string>> RequestsRH::supported_url_schemes() const {
    return std::set<std::string>{"http", "https"};
}
std::optional<std::set<std::string>> RequestsRH::supported_proxy_schemes() const {
    return std::set<std::string>{"http", "https", "socks4", "socks4a", "socks5", "socks5h"};
}
std::optional<std::set<Feature>> RequestsRH::supported_features() const {
    return std::set<Feature>{Feature::NoProxy, Feature::AllProxy};
}

void RequestsRH::_prepare_headers(const Request&, HTTPHeaderDict& headers) {
    add_accept_encoding_header(headers, {"gzip", "deflate"});
}

std::shared_ptr<Response> RequestsRH::_send(const Request&) {
    throw UnsupportedRequest(
        "RequestsRH transport is not available in this C++ port: "
        "the Python 'requests' library is not linked; "
        "inject a custom RequestHandler instead");
}

int requests_preference(const RequestHandler&, const Request&) { return 100; }

// ---- CurlCFFIRH ----

std::optional<std::set<std::string>> CurlCFFIRH::supported_url_schemes() const {
    return std::set<std::string>{"http", "https"};
}
std::optional<std::set<std::string>> CurlCFFIRH::supported_proxy_schemes() const {
    return std::set<std::string>{"http", "https", "socks4", "socks4a", "socks5", "socks5h"};
}
std::optional<std::set<Feature>> CurlCFFIRH::supported_features() const {
    return std::set<Feature>{Feature::NoProxy, Feature::AllProxy};
}

namespace {
// BROWSER_TARGETS from networking/_curlcffi.py, ordered exactly as
// Python builds _SUPPORTED_IMPERSONATE_TARGET_MAP for the newest
// curl_cffi (0.17): deprioritized targets last, mobile OS last,
// tor < edge < firefox < safari < chrome, newest version first.
// The stored value is the curl_cffi browser name (newest-version
// semantics; _TARGETS_COMPAT_LOOKUP only applies to < 0.11).
struct CurlTargetEntry {
    std::pair<int, int> since_version;
    const char* name;
    ImpersonateTarget target;
};
static const CurlTargetEntry kCurlTargets[] = {
// BROWSER_TARGETS from networking/_curlcffi.py (generated, do not hand-edit).
    {{0, 5}, "chrome99", ImpersonateTarget("chrome", "99", "windows", "10")},
    {{0, 5}, "chrome99_android", ImpersonateTarget("chrome", "99", "android", "12")},
    {{0, 5}, "chrome100", ImpersonateTarget("chrome", "100", "windows", "10")},
    {{0, 5}, "chrome101", ImpersonateTarget("chrome", "101", "windows", "10")},
    {{0, 5}, "chrome104", ImpersonateTarget("chrome", "104", "windows", "10")},
    {{0, 5}, "chrome107", ImpersonateTarget("chrome", "107", "windows", "10")},
    {{0, 5}, "chrome110", ImpersonateTarget("chrome", "110", "windows", "10")},
    {{0, 5}, "edge99", ImpersonateTarget("edge", "99", "windows", "10")},
    {{0, 5}, "edge101", ImpersonateTarget("edge", "101", "windows", "10")},
    {{0, 6}, "chrome116", ImpersonateTarget("chrome", "116", "windows", "10")},
    {{0, 6}, "chrome119", ImpersonateTarget("chrome", "119", "macos", "14")},
    {{0, 6}, "chrome120", ImpersonateTarget("chrome", "120", "macos", "14")},
    {{0, 6}, "safari170", ImpersonateTarget("safari", "17.0", "macos", "14")},
    {{0, 6}, "safari172_ios", ImpersonateTarget("safari", "17.2", "ios", "17.2")},
    {{0, 6}, "safari153", ImpersonateTarget("safari", "15.3", "macos", "11")},
    {{0, 6}, "safari155", ImpersonateTarget("safari", "15.5", "macos", "12")},
    {{0, 7}, "chrome123", ImpersonateTarget("chrome", "123", "macos", "14")},
    {{0, 7}, "chrome124", ImpersonateTarget("chrome", "124", "macos", "14")},
    {{0, 8}, "safari180", ImpersonateTarget("safari", "18.0", "macos", "15")},
    {{0, 8}, "safari180_ios", ImpersonateTarget("safari", "18.0", "ios", "18.0")},
    {{0, 9}, "chrome131", ImpersonateTarget("chrome", "131", "macos", "14")},
    {{0, 9}, "chrome131_android", ImpersonateTarget("chrome", "131", "android", "14")},
    {{0, 9}, "chrome133a", ImpersonateTarget("chrome", "133", "macos", "15")},
    {{0, 9}, "firefox133", ImpersonateTarget("firefox", "133", "macos", "14")},
    {{0, 10}, "firefox135", ImpersonateTarget("firefox", "135", "macos", "14")},
    {{0, 11}, "tor145", ImpersonateTarget("tor", "14.5", "macos", "14")},
    {{0, 11}, "safari184", ImpersonateTarget("safari", "18.4", "macos", "15")},
    {{0, 11}, "safari184_ios", ImpersonateTarget("safari", "18.4", "ios", "18.4")},
    {{0, 11}, "chrome136", ImpersonateTarget("chrome", "136", "macos", "15")},
    {{0, 12}, "safari260", ImpersonateTarget("safari", "26.0", "macos", "26")},
    {{0, 12}, "safari260_ios", ImpersonateTarget("safari", "26.0", "ios", "26.0")},
    {{0, 14}, "chrome142", ImpersonateTarget("chrome", "142", "macos", "26")},
    {{0, 14}, "safari2601", ImpersonateTarget("safari", "26.0.1", "macos", "26")},
    {{0, 15}, "chrome145", ImpersonateTarget("chrome", "145", "macos", "26")},
    {{0, 15}, "chrome146", ImpersonateTarget("chrome", "146", "macos", "26")},
    {{0, 15}, "firefox144", ImpersonateTarget("firefox", "144", "macos", "26")},
    {{0, 15}, "firefox147", ImpersonateTarget("firefox", "147", "macos", "26")},
    {{0, 17}, "chrome151", ImpersonateTarget("chrome", "151", "windows", "10")},
    {{0, 17}, "chrome151_macos", ImpersonateTarget("chrome", "151", "macos", "26")},
    {{0, 17}, "chrome152", ImpersonateTarget("chrome", "152", "windows", "10")},
    {{0, 17}, "chrome152_macos", ImpersonateTarget("chrome", "152", "macos", "26")},
    {{0, 17}, "firefox153", ImpersonateTarget("firefox", "153", "windows", "10")},
    {{0, 17}, "firefox154", ImpersonateTarget("firefox", "154", "windows", "10")},
    {{0, 17}, "firefox155", ImpersonateTarget("firefox", "155", "windows", "10")},
    {{0, 17}, "safari270", ImpersonateTarget("safari", "27.0", "macos", "27")},
    {{0, 17}, "safari270_ios", ImpersonateTarget("safari", "27.0", "ios", "27.0")},
};
static std::vector<int> version_tuple(const std::string& v) {
    std::vector<int> out;
    size_t pos = 0;
    while (pos <= v.size()) {
        size_t dot = v.find('.', pos);
        std::string part = v.substr(pos, dot == std::string::npos ? std::string::npos : dot - pos);
        try { out.push_back(std::stoi(part)); } catch (...) { out.push_back(0); }
        if (dot == std::string::npos) break;
        pos = dot + 1;
    }
    return out;
}
static int compare_version_tuple(const std::vector<int>& a, const std::vector<int>& b) {
    for (size_t i = 0; i < std::max(a.size(), b.size()); ++i) {
        int av = i < a.size() ? a[i] : 0;
        int bv = i < b.size() ? b[i] : 0;
        if (av != bv) return av < bv ? -1 : 1;
    }
    return 0;
}
static std::vector<std::pair<ImpersonateTarget, std::string>> build_curl_cffi_target_map() {
    static const std::set<ImpersonateTarget> kDeprioritized = {
        ImpersonateTarget("chrome", "133", "macos", "15"),
        ImpersonateTarget("chrome", "136", "macos", "15"),
    };
    static const char* kClientOrder[] = {"tor", "edge", "firefox", "safari", "chrome"};
    std::vector<std::pair<ImpersonateTarget, std::string>> entries;
    for (const auto& e : kCurlTargets) entries.emplace_back(e.target, e.name);
    std::sort(entries.begin(), entries.end(),
              [](const auto& a, const auto& b) {
                  const ImpersonateTarget& ta = a.first;
                  const ImpersonateTarget& tb = b.first;
                  bool da = !kDeprioritized.count(ta);
                  bool db = !kDeprioritized.count(tb);
                  if (da != db) return da > db;
                  bool ma = ta.os && (*ta.os == "ios" || *ta.os == "android");
                  bool mb = tb.os && (*tb.os == "ios" || *tb.os == "android");
                  if (ma != mb) return !ma > !mb;
                  auto client_idx = [](const std::optional<std::string>& c) {
                      for (int i = 0; i < 5; ++i)
                          if (c && *c == kClientOrder[i]) return i;
                      return -1;
                  };
                  int ca = client_idx(ta.client), cb = client_idx(tb.client);
                  if (ca != cb) return ca > cb;
                  int vc = compare_version_tuple(version_tuple(ta.version.value_or("0")),
                                                 version_tuple(tb.version.value_or("0")));
                  if (vc != 0) return vc > 0;
                  return ta.os.value_or("") > tb.os.value_or("");
              });
    return entries;
}
}  // namespace

std::vector<std::pair<ImpersonateTarget, std::string>> CurlCFFIRH::supported_target_map() const {
    return build_curl_cffi_target_map();
}

void CurlCFFIRH::_check_extensions(const Request& request, std::set<std::string>& remaining) {
    ImpersonateRequestHandler::_check_extensions(request, remaining);
    // CurlCFFIRH ignores legacy ssl options currently.
    for (const char* k : {"cookiejar", "timeout", "legacy_ssl"}) remaining.erase(k);
}

std::shared_ptr<Response> CurlCFFIRH::_send(const Request&) {
    throw UnsupportedRequest(
        "CurlCFFIRH transport is not available in this C++ port: "
        "curl_cffi / curl-impersonate is not linked; "
        "inject a custom RequestHandler instead");
}

int curl_cffi_preference(const RequestHandler&, const Request&) { return -100; }

// ---- WebsocketsRH ----

std::optional<std::set<std::string>> WebsocketsRH::supported_url_schemes() const {
    return std::set<std::string>{"wss", "ws"};
}
std::optional<std::set<std::string>> WebsocketsRH::supported_proxy_schemes() const {
    return std::set<std::string>{"socks4", "socks4a", "socks5", "socks5h"};
}
std::optional<std::set<Feature>> WebsocketsRH::supported_features() const {
    return std::set<Feature>{Feature::AllProxy, Feature::NoProxy};
}

void WebsocketsRH::_check_extensions(const Request& request, std::set<std::string>& remaining) {
    RequestHandler::_check_extensions(request, remaining);
    for (const char* k : {"timeout", "cookiejar", "legacy_ssl", "keep_header_casing"})
        remaining.erase(k);
}

void WebsocketsRH::_prepare_headers(const Request& request, HTTPHeaderDict& headers) {
    if (!headers.contains("cookie")) {
        auto jar = get_cookiejar(request);
        auto cookie_header = jar->get_cookie_header(request.url());
        if (cookie_header) headers.set("cookie", *cookie_header);
    }
}

std::shared_ptr<Response> WebsocketsRH::_send(const Request&) {
    throw UnsupportedRequest(
        "WebsocketsRH transport is not available in this C++ port: "
        "the Python 'websockets' library is not linked; "
        "inject a custom RequestHandler instead");
}

}  // namespace ytdlp
