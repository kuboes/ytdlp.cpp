// Port of yt_dlp/downloader/http.py (376 lines).
#include "downloader_http.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <random>
#include <stdexcept>
#include <sys/stat.h>
#include <system_error>
#include <unistd.h>

#include "utils_errors.hpp"
#include "utils_misc.hpp"
#include "utils_parse.hpp"

namespace ytdlp {
namespace {

struct RetryDownload {
    std::string source_error;
};
struct NextFragment {};
struct SucceedDownload {};

// int_or_none on a header string (Python: int_or_none(str)).
std::optional<long long> parse_ll_opt(const std::string& s) {
    try {
        size_t used = 0;
        long long v = std::stoll(s, &used);
        if (used != s.size()) return std::nullopt;
        return v;
    } catch (...) {
        return std::nullopt;
    }
}
std::optional<long long> parse_ll_opt(const std::optional<std::string>& s) {
    if (!s) return std::nullopt;
    return parse_ll_opt(*s);
}

// Python `a or b` for optionals (0 / None are falsy).
std::optional<long long> or_else(std::optional<long long> a, std::optional<long long> b) {
    if (a && *a != 0) return a;
    return b;
}

double now_seconds() {
    return (double)std::time(nullptr);
}

}  // namespace

void OutputSink::write(const std::vector<uint8_t>& data) {
    if (data.empty()) return;
    if (is_stdout) {
        size_t off = 0;
        while (off < data.size()) {
            ssize_t n = ::write(STDOUT_FILENO, data.data() + off, data.size() - off);
            if (n < 0) {
                if (errno == EINTR) continue;
                throw std::system_error(errno, std::generic_category(), "write to stdout");
            }
            off += (size_t)n;
        }
        return;
    }
    if (file) file->write(data);
}

void OutputSink::write(const std::string& s) {
    write(std::vector<uint8_t>(s.begin(), s.end()));
}

void OutputSink::close() {
    if (file) file->close();
    file.reset();
    is_stdout = false;
}

HttpFD::HttpFD(YdlHooks hooks, Value params, UrlOpener urlopen)
    : FileDownloader(std::move(hooks), std::move(params)), urlopen_(std::move(urlopen)) {}

std::shared_ptr<Response> HttpFD::urlopen_request(const Request& req) const {
    if (!urlopen_) throw DownloadError("HttpFD: no UrlOpener injected (ydl.urlopen)");
    return urlopen_(req);
}

void HttpFD::close_stream(Ctx& ctx) {
    if (ctx.stream.open()) {
        if (ctx.tmpfilename != "-") ctx.stream.close();
        else ctx.stream = OutputSink{};
    }
}

void HttpFD::establish_connection(Ctx& ctx, const std::string& url,
                                  const std::optional<std::vector<uint8_t>>& request_data,
                                  const HTTPHeaderDict& headers, RequestExtensions extensions,
                                  bool is_test, long long chunk_size_param,
                                  const Value& info_dict) {
    if (!is_test && chunk_size_param) {
        std::random_device rd;
        std::mt19937_64 gen(rd());
        std::uniform_int_distribution<long long> dist(
            (long long)(chunk_size_param * 0.95), chunk_size_param);
        ctx.chunk_size = dist(gen);
    } else {
        ctx.chunk_size = chunk_size_param;
    }

    auto req_range = parse_http_range(headers.get("Range").value_or(""));
    std::optional<long long> req_start = std::get<0>(req_range);
    std::optional<long long> req_end = std::get<1>(req_range);

    std::optional<long long> range_start;
    if (ctx.resume_len > 0) {
        range_start = ctx.resume_len + (req_start ? *req_start : 0);
        if (ctx.is_resume) report_resuming_byte(ctx.resume_len);
        ctx.open_mode = "ab";
    } else if (req_start) {
        range_start = req_start;
    } else if (ctx.chunk_size > 0) {
        range_start = 0;
    }
    ctx.is_resume = false;

    std::optional<long long> range_end;
    if (ctx.chunk_size) {
        // range_start is always set when chunk_size is set (see above).
        long long chunk_aware_end = *range_start + ctx.chunk_size - 1;
        range_end = req_end ? std::min(chunk_aware_end, *req_end) : chunk_aware_end;
    } else if (req_end) {
        range_end = req_end;
    }

    // try_call(lambda: range_start > range_end): false when either is None.
    if (range_start && range_end && *range_start > *range_end) {
        ctx.resume_len = 0;
        ctx.open_mode = "wb";
        throw RetryDownload{"Conflicting range. (start=" + std::to_string(*range_start) +
                            " > end=" + std::to_string(*range_end) + ")"};
    }
    // try_call(lambda: range_end >= ctx.content_len): skipped on the
    // first call (content_len unknown), like Python's AttributeError.
    if (range_end && ctx.content_len && *range_end >= *ctx.content_len) {
        range_end = *ctx.content_len - 1;
    }

    Request request(url, request_data, headers, {}, {}, std::nullopt, extensions);
    bool has_range = range_start.has_value();
    if (has_range) {
        std::string end_str = (range_end && *range_end != 0) ? std::to_string(*range_end) : "";
        request.headers().set("Range", "bytes=" + std::to_string(*range_start) + "-" + end_str);
    }
    try {
        ctx.data = urlopen_request(request);
        if (has_range) {
            auto cr = parse_http_range(ctx.data->get_header("Content-Range").value_or(""));
            std::optional<long long> cr_start = std::get<0>(cr);
            std::optional<long long> cr_end = std::get<1>(cr);
            std::optional<long long> content_len = std::get<2>(cr);
            if (range_start == cr_start &&
                (!ctx.chunk_size || cr_end == range_end ||
                 (content_len && range_end && *content_len < *range_end))) {
                ctx.content_len = content_len;
                if ((content_len && *content_len != 0) || (req_end && *req_end != 0)) {
                    auto a = or_else(content_len, req_end);
                    auto b = or_else(req_end, content_len);
                    // Both are non-null here (guarded by the `if`).
                    ctx.data_len = std::min(*a, *b) - (req_start ? *req_start : 0);
                }
                return;
            }
            if (*range_start > 0) report_unable_to_resume();
            ctx.resume_len = 0;
            ctx.open_mode = "wb";
        }
        ctx.data_len = ctx.content_len =
            parse_ll_opt(ctx.data->get_header("Content-length"));
    } catch (const HTTPError& err) {
        if (err.status == 416) {
            try {
                ctx.data = urlopen_request(Request(url, request_data, headers));
                auto content_length = ctx.data->get_header("Content-Length");
                if (!content_length) throw std::runtime_error("missing Content-Length header");
                long long cl = std::stoll(*content_length);
                if (ctx.resume_len - 100 < cl && cl < ctx.resume_len + 100) {
                    hooks_.report_file_already_downloaded(ctx.filename);
                    try_rename(ctx.tmpfilename, ctx.filename);
                    Value status = Value::object({
                        {"filename", Value(ctx.filename)},
                        {"status", Value("finished")},
                        {"downloaded_bytes", Value((double)ctx.resume_len)},
                        {"total_bytes", Value((double)ctx.resume_len)},
                    });
                    hook_progress(status, info_dict);
                    throw SucceedDownload{};
                }
                report_unable_to_resume();
                ctx.resume_len = 0;
                ctx.open_mode = "wb";
                return;
            } catch (const HTTPError& err2) {
                if (err2.status < 500 || err2.status >= 600) throw;
                // 5xx on the retry: fall through; download() will fail
                // on the stale/empty response, like Python.
                return;
            }
        } else if (err.status < 500 || err.status >= 600) {
            throw;
        }
        throw RetryDownload{err.what()};
    } catch (const CertificateVerifyError&) {
        throw;
    } catch (const TransportError& err) {
        throw RetryDownload{err.what()};
    }
}

bool HttpFD::download_inner(Ctx& ctx, const Value& info_dict, bool is_test) {
    if (!ctx.data) throw std::runtime_error("HttpFD: no response (connection failed)");
    std::optional<long long> data_len =
        parse_ll_opt(ctx.data->get_header("Content-length"));
    if (ctx.data->get_header("Content-encoding")) data_len = std::nullopt;

    if (is_test && (!data_len || *data_len > kTestFileSize)) data_len = kTestFileSize;

    if (data_len) *data_len += ctx.resume_len;

    if (data_len) {
        long long total = *data_len + ctx.resume_len;
        auto min_filesize = param_opt_number("min_filesize");
        auto max_filesize = param_opt_number("max_filesize");
        if (min_filesize && total < (long long)*min_filesize) {
            to_screen("\r[download] File is smaller than min-filesize (" +
                      std::to_string(total) + " bytes < " +
                      std::to_string((long long)*min_filesize) + " bytes). Aborting.");
            return false;
        }
        if (max_filesize && total > (long long)*max_filesize) {
            to_screen("\r[download] File is larger than max-filesize (" +
                      std::to_string(total) + " bytes > " +
                      std::to_string((long long)*max_filesize) + " bytes). Aborting.");
            return false;
        }
    }

    long long byte_counter = ctx.resume_len;
    long long block_size = ctx.block_size;
    double start = now_seconds();
    std::optional<double> now;
    double before = start;

    auto retry = [&](const std::string& err) -> void {
        close_stream(ctx);
        if (ctx.tmpfilename == "-") {
            ctx.resume_len = byte_counter;
        } else {
            try {
                ctx.resume_len = filesize_or_none(ctx.tmpfilename);
            } catch (...) {
                ctx.resume_len = 0;
            }
        }
        throw RetryDownload{err};
    };

    while (true) {
        std::vector<uint8_t> data_block;
        try {
            long long amt = block_size;
            if (is_test && data_len) amt = std::min(block_size, *data_len - byte_counter);
            if (amt < 0) amt = 0;
            data_block = ctx.data->read((size_t)amt);
        } catch (const TransportError& err) {
            retry(err.what());
        }
        byte_counter += (long long)data_block.size();
        if (data_block.empty()) break;

        if (!ctx.stream.open()) {
            try {
                OpenedFile opened = sanitize_open(ctx.tmpfilename, ctx.open_mode);
                ctx.stream.file = std::move(opened.file);
                ctx.stream.is_stdout = opened.is_stdout;
                ctx.tmpfilename = opened.filename;
                ctx.filename = undo_temp_name(ctx.tmpfilename);
                report_destination(ctx.filename);
            } catch (const std::exception& err) {
                report_error(std::string("unable to open for writing: ") + err.what());
                return false;
            }
        }

        try {
            ctx.stream.write(data_block);
        } catch (const std::exception& err) {
            hooks_.to_stderr("\n");
            report_error(std::string("unable to write data: ") + err.what());
            return false;
        }

        slow_down(start, now, (double)(byte_counter - ctx.resume_len));

        now = now_seconds();
        double after = *now;
        if (!param_bool("noresizebuffer", false)) {
            block_size = best_block_size(after - before, (double)data_block.size());
        }
        before = after;

        std::optional<double> speed = calc_speed(start, *now, (double)(byte_counter - ctx.resume_len));
        std::optional<long long> eta;
        if (ctx.data_len) {
            std::optional<double> total = (double)(*ctx.data_len - ctx.resume_len);
            eta = calc_eta(start, now_seconds(), total,
                           (double)(byte_counter - ctx.resume_len));
        }
        Value status = Value::object({
            {"status", Value("downloading")},
            {"downloaded_bytes", Value((double)byte_counter)},
            {"total_bytes", ctx.data_len ? Value((double)*ctx.data_len) : Value()},
            {"tmpfilename", Value(ctx.tmpfilename)},
            {"filename", Value(ctx.filename)},
            {"eta", eta ? Value((double)*eta) : Value()},
            {"speed", speed ? Value(*speed) : Value()},
            {"elapsed", Value(*now - ctx.start_time)},
        });
        if (const Value* cid = info_dict.find("ctx_id")) status.set("ctx_id", *cid);
        hook_progress(status, info_dict);

        if (data_len && byte_counter == *data_len) break;

        double throttled = param_number("throttledratelimit", 0);
        if (speed && *speed < throttled) {
            if (!ctx.throttle_start) {
                ctx.throttle_start = *now;
            } else if (*now - *ctx.throttle_start > 3) {
                if (ctx.stream.open() && ctx.tmpfilename != "-") ctx.stream.close();
                throw ThrottledDownload{};
            }
        } else if (speed) {
            ctx.throttle_start = std::nullopt;
        }
    }

    if (!ctx.stream.open()) {
        hooks_.to_stderr("\n");
        report_error("Did not get any data blocks");
        return false;
    }

    if (!is_test && ctx.chunk_size && ctx.content_len && byte_counter < *ctx.content_len) {
        ctx.resume_len = byte_counter;
        throw NextFragment{};
    }

    if (ctx.tmpfilename != "-") ctx.stream.close();

    if (data_len && byte_counter != *data_len) {
        retry(ContentTooShortError(byte_counter, *data_len).what());
    }

    try_rename(ctx.tmpfilename, ctx.filename);

    if (param_bool("updatetime", false)) {
        // try_utime returns the filetime; Python stores it in info_dict
        // (mutated here via a copy is not possible, so just apply it).
        last_filetime_ = try_utime(ctx.filename, ctx.data->get_header("last-modified"));
    }

    Value status = Value::object({
        {"downloaded_bytes", Value((double)byte_counter)},
        {"total_bytes", Value((double)byte_counter)},
        {"filename", Value(ctx.filename)},
        {"status", Value("finished")},
        {"elapsed", Value(now_seconds() - ctx.start_time)},
    });
    if (const Value* cid = info_dict.find("ctx_id")) status.set("ctx_id", *cid);
    hook_progress(status, info_dict);
    return true;
}

bool HttpFD::real_download(const std::string& filename, const Value& info_dict) {
    std::string url = info_dict.get_string("url");
    std::optional<std::vector<uint8_t>> request_data;
    if (const Value* rd = info_dict.find("request_data")) {
        if (rd->is_string()) {
            const std::string& s = rd->as_string();
            request_data = std::vector<uint8_t>(s.begin(), s.end());
        }
    }
    RequestExtensions extensions;
    if (auto tgt = get_impersonate_target(info_dict)) extensions.impersonate = tgt;

    Ctx ctx;
    ctx.filename = filename;
    ctx.tmpfilename = temp_name(filename);
    HTTPHeaderDict headers(std::vector<std::pair<std::string, std::string>>{{"Accept-Encoding", "identity"}});
    if (const Value* hh = info_dict.find("http_headers")) {
        if (hh->is_object()) {
            for (const auto& kv : hh->as_object()) {
                if (kv.second.is_string()) headers.set(kv.first, kv.second.as_string());
            }
        }
    }

    bool is_test = param_bool("test", false);
    long long chunk_size = 0;
    if (!is_test) {
        double cs = param_number("http_chunk_size", 0);
        if (cs == 0) {
            if (const Value* dopts = info_dict.find("downloader_options")) {
                cs = dopts->get_number("http_chunk_size", 0);
            }
        }
        chunk_size = (long long)cs;
    } else {
        chunk_size = kTestFileSize;
    }

    ctx.open_mode = "wb";
    ctx.resume_len = 0;
    ctx.block_size = (long long)param_number("buffersize", 1024);
    ctx.start_time = now_seconds();

    if (param_bool("continuedl", true)) {
        struct stat st {};
        if (::stat(ctx.tmpfilename.c_str(), &st) == 0 && S_ISREG(st.st_mode)) {
            ctx.resume_len = (long long)st.st_size;
        }
    }
    ctx.is_resume = ctx.resume_len > 0;

    int retries = 0;
    double retries_param = param_number("retries", 0);
    if (std::isinf(retries_param)) retries = INT32_MAX;
    else retries = (int)retries_param;

    RetryManager rm(retries, [&](const std::string& err, int count, int retries_) {
        report_retry(err, count, retries_);
    });
    while (rm.next()) {
        try {
            establish_connection(ctx, url, request_data, headers, extensions, is_test, chunk_size,
                               info_dict);
            return download_inner(ctx, info_dict, is_test);
        } catch (const RetryDownload& err) {
            rm.set_error(err.source_error);
            continue;
        } catch (const NextFragment&) {
            rm.clear_error();
            rm.decrement_attempt();
            continue;
        } catch (const SucceedDownload&) {
            return true;
        } catch (...) {
            close_stream(ctx);
            throw;
        }
    }
    return false;
}

}  // namespace ytdlp
