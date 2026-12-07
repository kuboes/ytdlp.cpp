// Port of yt_dlp/downloader/fragment.py (526 lines).
#include "downloader_fragment.hpp"

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <utime.h>

#include "aes.hpp"
#include "progress.hpp"
#include "utils_errors.hpp"
#include "utils_misc.hpp"

namespace ytdlp {
namespace {

double now_seconds() { return (double)std::time(nullptr); }

Value headers_to_value(const HTTPHeaderDict& headers) {
    Value::Object obj;
    for (const auto& kv : headers.items()) obj.push_back({kv.first, Value(kv.second)});
    return Value(std::move(obj));
}

HTTPHeaderDict value_to_headers(const Value& v) {
    HTTPHeaderDict h;
    if (v.is_object()) {
        for (const auto& kv : v.as_object()) {
            if (kv.second.is_string()) h.set(kv.first, kv.second.as_string());
        }
    }
    return h;
}

std::vector<uint8_t> be64_iv(long long media_sequence) {
    std::vector<uint8_t> iv(16, 0);
    uint64_t v = (uint64_t)media_sequence;
    for (int i = 0; i < 8; ++i) iv[8 + i] = (uint8_t)(v >> (56 - 8 * i));
    return iv;
}

}  // namespace

FragmentFD::FragmentFD(YdlHooks hooks, Value params, UrlOpener urlopen)
    : FileDownloader(std::move(hooks), std::move(params)), urlopen_(std::move(urlopen)) {}

std::shared_ptr<Response> FragmentFD::urlopen_request(const Request& req) const {
    if (!urlopen_) throw DownloadError("FragmentFD: no UrlOpener injected (ydl.urlopen)");
    return urlopen_(req);
}

void FragmentFD::report_retry_fragment(const std::string& err, long long frag_index, int count,
                                       int retries) {
    hooks_.deprecation_warning("yt_dlp.downloader.FragmentFD.report_retry_fragment is deprecated. "
                               "Use yt_dlp.downloader.FileDownloader.report_retry instead");
    report_retry(err, count, retries, frag_index);
}

void FragmentFD::report_skip_fragment(long long frag_index, const std::string& err) {
    std::string e = err.empty() ? "" : " " + err + ";";
    to_screen("[download]" + e + " Skipping fragment " + std::to_string(frag_index) + " ...");
}

Request FragmentFD::prepare_url(const Value& info_dict, const std::string& url) {
    HTTPHeaderDict headers;
    if (const Value* hh = info_dict.find("http_headers")) headers = value_to_headers(*hh);
    return Request(url, std::nullopt, headers);
}

bool FragmentFD::do_ytdl_file(const FragCtx& ctx) const {
    return ctx.do_ytdl_file() && ctx.tmpfilename != "-" && !param_bool("_no_ytdl_file", false);
}

void FragmentFD::read_ytdl_file(FragCtx& ctx) {
    try {
        OpenedFile opened = sanitize_open(ytdl_filename(ctx.filename), "r");
        if (!opened.file) throw std::runtime_error("cannot open .ytdl file");
        std::vector<uint8_t> data = opened.file->read_all();
        opened.file->close();
        Value ytdl_data = parse_json(std::string(data.begin(), data.end()));
        const Value* downloader = ytdl_data.find("downloader");
        if (!downloader) throw std::runtime_error("no downloader key");
        const Value* cur = downloader->find("current_fragment");
        if (!cur) throw std::runtime_error("no current_fragment key");
        ctx.fragment_index = (long long)cur->get_number("index", 0);
        if (const Value* es = downloader->find("extra_state")) ctx.extra_state = *es;
    } catch (...) {
        ctx.ytdl_corrupt = true;
    }
}

void FragmentFD::write_ytdl_file(FragCtx& ctx) {
    OpenedFile opened = sanitize_open(ytdl_filename(ctx.filename), "w");
    Value::Object downloader;
    downloader.push_back({"current_fragment",
                          Value::object({{"index", Value((double)ctx.fragment_index)}})});
    if (!ctx.extra_state.is_null() &&
        !(ctx.extra_state.is_object() && ctx.extra_state.as_object().empty())) {
        downloader.push_back({"extra_state", ctx.extra_state});
    }
    if (ctx.fragment_count) {
        downloader.push_back({"fragment_count", Value((double)*ctx.fragment_count)});
    }
    Value doc = Value::object({{"downloader", Value(std::move(downloader))}});
    std::string text = doc.dump();
    if (opened.file) {
        opened.file->write(text);
        opened.file->close();
    }
}

void FragmentFD::prepare_and_start_frag_download(FragCtx& ctx, const Value& info_dict) {
    prepare_frag_download(ctx);
    start_frag_download(ctx, info_dict);
}

void FragmentFD::prepare_frag_download(FragCtx& ctx) {
    std::string total_frags_str;
    if (!ctx.is_live()) {
        total_frags_str = std::to_string(ctx.total_frags);
        if (ctx.ad_frags) {
            total_frags_str += " (not including " + std::to_string(ctx.ad_frags) + " ad)";
        }
    } else {
        total_frags_str = "unknown (live)";
    }
    to_screen("[" + fd_name() + "] Total fragments: " + total_frags_str);
    report_destination(ctx.filename);

    YdlHooks quiet_hooks = hooks_;
    quiet_hooks.to_screen = [](const std::string&) {};
    quiet_hooks.to_console_title = [](const std::string&) {};
    Value frag_params = params_.deep_copy();
    frag_params.set("noprogress", Value(true));
    frag_params.set("test", Value(false));
    frag_params.set("sleep_interval", Value(0.0));
    frag_params.set("max_sleep_interval", Value(0.0));
    frag_params.set("sleep_interval_subtitles", Value(0.0));
    auto dl = std::make_shared<HttpFD>(quiet_hooks, frag_params, urlopen_);

    std::string tmpfilename = temp_name(ctx.filename);
    std::string open_mode = "wb";
    long long resume_len = filesize_or_none(tmpfilename);
    if (resume_len > 0) open_mode = "ab";

    ctx.tmpfilename = tmpfilename;
    ctx.fragment_index = 0;

    if (do_ytdl_file(ctx)) {
        bool ytdl_file_exists =
            std::filesystem::is_regular_file(ytdl_filename(ctx.filename));
        bool continuedl = param_bool("continuedl", true);
        if (continuedl && ytdl_file_exists) {
            read_ytdl_file(ctx);
            bool is_corrupt = ctx.ytdl_corrupt;
            bool is_inconsistent = ctx.fragment_index > 0 && resume_len == 0;
            if (is_corrupt || is_inconsistent) {
                std::string message = is_corrupt ? ".ytdl file is corrupt"
                                                 : "Inconsistent state of incomplete fragment download";
                report_warning(message + ". Restarting from the beginning ...");
                ctx.fragment_index = 0;
                resume_len = 0;
                ctx.ytdl_corrupt = false;
                write_ytdl_file(ctx);
            }
        } else {
            if (!continuedl) {
                if (ytdl_file_exists) read_ytdl_file(ctx);
                ctx.fragment_index = 0;
                resume_len = 0;
            }
            write_ytdl_file(ctx);
        }
    }

    OpenedFile opened = sanitize_open(tmpfilename, open_mode);
    auto sink = std::make_shared<OutputSink>();
    sink->file = std::move(opened.file);
    sink->is_stdout = opened.is_stdout;
    ctx.dl = dl;
    ctx.dest_stream = sink;
    ctx.tmpfilename = opened.filename;
    ctx.complete_frags_downloaded_bytes = resume_len;
}

double FragmentFD::start_frag_download(FragCtx& ctx, const Value& info_dict) {
    long long resume_len = ctx.complete_frags_downloaded_bytes;
    long long total_frags = ctx.total_frags;
    std::optional<std::string> ctx_id = ctx.ctx_id;

    auto state = std::make_shared<Value>(Value::object({
        {"status", Value("downloading")},
        {"downloaded_bytes", Value((double)resume_len)},
        {"fragment_index", Value((double)ctx.fragment_index)},
        {"fragment_count", Value((double)total_frags)},
        {"filename", Value(ctx.filename)},
        {"tmpfilename", Value(ctx.tmpfilename)},
    }));
    auto progress = std::make_shared<ProgressCalculator>(resume_len);
    auto hook_mutex = std::make_shared<std::mutex>();

    ctx.started = now_seconds();
    // NB: info_dict is captured BY VALUE: callers often pass a
    // temporary (like Python's closure keeping the dict alive).
    ctx.dl->add_progress_hook(
        [this, &ctx, info_dict, state, progress, hook_mutex, total_frags, ctx_id](Value& s) {
            std::lock_guard<std::mutex> lock(*hook_mutex);
            std::string status = s.get_string("status");
            if (status != "downloading" && status != "finished") return;
            if (total_frags == 0 && ctx.fragment_count) {
                state->set("fragment_count", Value((double)*ctx.fragment_count));
            }
            if (ctx_id) {
                const Value* s_ctx = s.find("ctx_id");
                if (!s_ctx || !s_ctx->is_string() || s_ctx->as_string() != *ctx_id) return;
            }
            state->set("max_progress",
                       ctx.max_progress ? Value((double)*ctx.max_progress) : Value());
            state->set("progress_idx",
                       ctx.progress_idx ? Value((double)*ctx.progress_idx) : Value());
            state->set("elapsed", Value(progress->elapsed()));
            long long frag_total_bytes = 0;
            if (const Value* tb = s.find("total_bytes")) {
                if (tb->is_number()) frag_total_bytes = (long long)tb->as_number();
            }
            Value info_d = Value::object({});
            if (const Value* id = s.find("info_dict")) info_d = *id;
            s.erase("info_dict");
            s.set("fragment_info_dict", info_d);

            std::optional<long long> downloaded_bytes;
            if (const Value* db = s.find("downloaded_bytes")) {
                if (db->is_number()) downloaded_bytes = (long long)db->as_number();
            }
            if (!ctx.is_live()) {
                double estimated = ((double)ctx.complete_frags_downloaded_bytes + frag_total_bytes) /
                                   (state->get_number("fragment_index") + 1) * total_frags;
                progress->set_total((long long)estimated);
                progress->update(downloaded_bytes);
                auto tot = progress->total();
                state->set("total_bytes_estimate", tot ? Value((double)*tot) : Value());
            } else {
                progress->update(downloaded_bytes);
            }
            if (status == "finished") {
                state->set("fragment_index",
                           Value(state->get_number("fragment_index") + 1));
                ctx.fragment_index = (long long)state->get_number("fragment_index");
                progress->thread_reset();
            }
            long long downloaded = progress->downloaded();
            state->set("downloaded_bytes", Value((double)downloaded));
            ctx.complete_frags_downloaded_bytes = downloaded;
            auto speed = progress->speed().smooth();
            state->set("speed", speed ? Value(*speed) : Value());
            ctx.speed = speed ? *speed : 0;
            auto eta = progress->eta().smooth();
            state->set("eta", eta ? Value(*eta) : Value());
            hook_progress(*state, info_dict);
        });
    return ctx.started;
}

bool FragmentFD::finish_frag_download(FragCtx& ctx, const Value& info_dict) {
    if (ctx.dest_stream) ctx.dest_stream->close();
    if (do_ytdl_file(ctx)) try_remove(ytdl_filename(ctx.filename));
    double elapsed = now_seconds() - ctx.started;

    bool to_file = ctx.tmpfilename != "-";
    long long downloaded_bytes = to_file ? filesize_or_none(ctx.tmpfilename)
                                         : ctx.complete_frags_downloaded_bytes;
    if (!downloaded_bytes) {
        if (to_file) try_remove(ctx.tmpfilename);
        report_error("The downloaded file is empty");
        return false;
    }
    if (to_file) {
        try_rename(ctx.tmpfilename, ctx.filename);
        if (param_bool("updatetime", false) && ctx.fragment_filetime) {
            try {
                struct utimbuf times {};
                times.actime = (time_t)now_seconds();
                times.modtime = (time_t)*ctx.fragment_filetime;
                ::utime(ctx.filename.c_str(), &times);
            } catch (...) {
            }
        }
    }
    Value status = Value::object({
        {"downloaded_bytes", Value((double)downloaded_bytes)},
        {"total_bytes", Value((double)downloaded_bytes)},
        {"filename", Value(ctx.filename)},
        {"status", Value("finished")},
        {"elapsed", Value(elapsed)},
    });
    if (ctx.ctx_id) status.set("ctx_id", Value(*ctx.ctx_id));
    status.set("max_progress", ctx.max_progress ? Value((double)*ctx.max_progress) : Value());
    status.set("progress_idx", ctx.progress_idx ? Value((double)*ctx.progress_idx) : Value());
    hook_progress(status, info_dict);
    return true;
}

void FragmentFD::prepare_external_frag_download(FragCtx& ctx) {
    std::string total_frags_str;
    if (!ctx.is_live()) {
        total_frags_str = std::to_string(ctx.total_frags);
        if (ctx.ad_frags) {
            total_frags_str += " (not including " + std::to_string(ctx.ad_frags) + " ad)";
        }
    } else {
        total_frags_str = "unknown (live)";
    }
    to_screen("[" + fd_name() + "] Total fragments: " + total_frags_str);
    ctx.tmpfilename = temp_name(ctx.filename);
    ctx.fragment_index = 0;
}

bool FragmentFD::download_fragment(FragCtx& ctx, const std::string& frag_url,
                                   const Value& info_dict,
                                   const std::optional<HTTPHeaderDict>& headers,
                                   const std::optional<std::string>& request_data) {
    std::string fragment_filename =
        ctx.tmpfilename + "-Frag" + std::to_string(ctx.fragment_index);
    Value fragment_info_dict = Value::object({{"url", Value(frag_url)}});
    if (headers) {
        fragment_info_dict.set("http_headers", headers_to_value(*headers));
    } else if (const Value* hh = info_dict.find("http_headers")) {
        fragment_info_dict.set("http_headers", *hh);
    }
    if (request_data) fragment_info_dict.set("request_data", Value(*request_data));
    if (ctx.ctx_id) fragment_info_dict.set("ctx_id", Value(*ctx.ctx_id));

    long long frag_resume_len = 0;
    if (ctx.dl->param_bool("continuedl", true)) {
        frag_resume_len = filesize_or_none(ctx.dl->temp_name(fragment_filename));
    }
    fragment_info_dict.set("frag_resume_len", Value((double)frag_resume_len));
    ctx.frag_resume_len = frag_resume_len;

    auto [success, downloaded] = ctx.dl->download(fragment_filename, fragment_info_dict);
    if (!success) return false;
    if (auto ft = ctx.dl->last_filetime()) ctx.fragment_filetime = ft;
    ctx.fragment_filename_sanitized = fragment_filename;
    return true;
}

std::optional<std::vector<uint8_t>> FragmentFD::read_fragment(FragCtx& ctx) {
    if (ctx.fragment_filename_sanitized.empty()) return std::nullopt;
    try {
        OpenedFile opened = sanitize_open(ctx.fragment_filename_sanitized, "rb");
        ctx.fragment_filename_sanitized = opened.filename;
        if (!opened.file) return std::vector<uint8_t>{};
        std::vector<uint8_t> data = opened.file->read_all();
        opened.file->close();
        return data;
    } catch (const std::system_error& err) {
        if (err.code().value() == ENOENT) {
            if (ctx.is_live()) return std::nullopt;
            throw;
        }
        throw;
    }
}

void FragmentFD::append_fragment(FragCtx& ctx, const std::vector<uint8_t>& frag_content) {
    try {
        ctx.dest_stream->write(frag_content);
    } catch (...) {
        // The finally block below still runs (Python try/finally).
        if (do_ytdl_file(ctx)) write_ytdl_file(ctx);
        if (!param_bool("keep_fragments", false)) {
            try_remove(ctx.fragment_filename_sanitized);
        }
        ctx.fragment_filename_sanitized.clear();
        throw;
    }
    if (do_ytdl_file(ctx)) write_ytdl_file(ctx);
    if (!param_bool("keep_fragments", false)) {
        try_remove(ctx.fragment_filename_sanitized);
    }
    ctx.fragment_filename_sanitized.clear();
}

FragmentFD::Decrypter FragmentFD::decrypter(const Value& info_dict) {
    auto key_cache = std::make_shared<std::map<std::string, std::vector<uint8_t>>>();
    auto mutex = std::make_shared<std::mutex>();
    bool is_test = param_bool("test", false);
    return [this, info_dict, key_cache, mutex, is_test](
               Fragment& fragment,
               const std::optional<std::vector<uint8_t>>& frag_content)
               -> std::optional<std::vector<uint8_t>> {
        std::lock_guard<std::mutex> lock(*mutex);
        if (!frag_content) return std::nullopt;
        if (!fragment.decrypt_info.is_object()) return frag_content;
        const Value& di = fragment.decrypt_info;
        if (di.get_string("METHOD") != "AES-128") return frag_content;
        std::vector<uint8_t> iv;
        const Value* ivv = di.find("IV");
        if (ivv && ivv->is_string() && !ivv->as_string().empty()) {
            const std::string& s = ivv->as_string();
            iv.assign(s.begin(), s.end());
        } else {
            iv = be64_iv(fragment.media_sequence);
        }
        std::vector<uint8_t> key;
        const Value* keyv = di.find("KEY");
        if (keyv && keyv->is_string() && !keyv->as_string().empty()) {
            const std::string& s = keyv->as_string();
            key.assign(s.begin(), s.end());
        } else {
            std::string uri;
            const Value* hls_aes = info_dict.find("hls_aes");
            if (hls_aes) {
                if (const Value* u = hls_aes->find("uri")) {
                    if (u->is_string()) uri = u->as_string();
                }
            }
            if (uri.empty()) uri = di.get_string("URI");
            auto it = key_cache->find(uri);
            if (it == key_cache->end()) {
                auto resp = urlopen_request(prepare_url(info_dict, uri));
                std::vector<uint8_t> bytes = resp->read();
                (*key_cache)[uri] = bytes;
                key = bytes;
            } else {
                key = it->second;
            }
            fragment.decrypt_info.set("KEY", Value(std::string(key.begin(), key.end())));
        }
        if (is_test) return frag_content;
        return unpad_pkcs7(aes_cbc_decrypt_bytes(*frag_content, key, iv));
    };
}

void FragmentFD::download_single_fragment(FragCtx& ctx, const Fragment& fragment,
                                          const Value& info_dict,
                                          const std::function<bool(long long)>& is_fatal_fn) {
    long long frag_index = ctx.fragment_index = fragment.frag_index;
    ctx.last_error = std::nullopt;
    HTTPHeaderDict headers = [&] {
        HTTPHeaderDict h;
        if (const Value* hh = info_dict.find("http_headers")) {
            if (hh->is_object()) {
                for (const auto& kv : hh->as_object()) {
                    if (kv.second.is_string()) h.set(kv.first, kv.second.as_string());
                }
            }
        }
        return h;
    }();
    if (fragment.byte_range) {
        headers.set("Range", "bytes=" + std::to_string(fragment.byte_range->first) + "-" +
                                 std::to_string(fragment.byte_range->second - 1));
    }
    long long idx = (fragment.index && *fragment.index != 0) ? *fragment.index
                                                             : (frag_index - 1);
    bool fatal = is_fatal_fn(idx);

    std::optional<std::string> request_data;
    if (const Value* rd = info_dict.find("request_data")) {
        if (rd->is_string()) request_data = rd->as_string();
    }
    int frag_retries = (int)param_number("fragment_retries", 0);
    RetryManager rm(frag_retries, [&](const std::string& err, int count, int retries) {
        if (fatal && count > retries) {
            if (ctx.dest_stream) ctx.dest_stream->close();
        }
        report_retry(err, count, retries, frag_index, fatal);
        ctx.last_error = err;
    });
    while (rm.next()) {
        try {
            ctx.fragment_count = fragment.fragment_count;
            if (!download_fragment(ctx, fragment.url, info_dict, headers, request_data)) {
                return;
            }
            break;
        } catch (const HTTPError& err) {
            rm.set_error(err.what());
            continue;
        } catch (const IncompleteRead& err) {
            rm.set_error(err.what());
            continue;
        } catch (const DownloadError&) {
            if (fatal) throw;
            break;  // swallowed, like Python's bare except
        }
    }
}

// append_fragment closure: true to continue, false to stop.
bool FragmentFD::append_one_fragment(FragCtx& ctx,
                                     const std::optional<std::vector<uint8_t>>& frag_content,
                                     long long frag_index,
                                     const std::function<bool(long long)>& is_fatal_fn,
                                     const FragDownloadOptions& opts) {
    if (frag_content && !frag_content->empty()) {
        std::vector<uint8_t> packed = opts.pack_func
                                          ? opts.pack_func(*frag_content, frag_index)
                                          : *frag_content;
        append_fragment(ctx, packed);
    } else if (!is_fatal_fn(frag_index - 1)) {
        report_skip_fragment(frag_index, "fragment not found");
    } else {
        if (ctx.dest_stream) ctx.dest_stream->close();
        report_error("fragment " + std::to_string(frag_index) + " not found, unable to continue");
        return false;
    }
    return true;
}

bool FragmentFD::download_and_append_fragments(FragCtx& ctx, std::vector<Fragment> fragments,
                                               const Value& info_dict,
                                               const FragDownloadOptions& opts) {
    std::function<bool(long long)> is_fatal_fn = opts.is_fatal;
    if (!param_bool("skip_unavailable_fragments", true)) {
        is_fatal_fn = [](long long) { return true; };
    }
    auto interrupt_trigger = opts.interrupt_trigger;
    if (!interrupt_trigger) {
        interrupt_trigger = std::make_shared<std::atomic<bool>>(true);
    }
    Decrypter decrypt_fragment = decrypter(info_dict);

    long long max_progress = ctx.max_progress.value_or(1);
    long long max_workers = (long long)std::ceil(param_number("concurrent_fragment_downloads", 1) /
                                                 (double)max_progress);
    if (max_workers > 1) {
        std::atomic<size_t> next_idx{0};
        std::vector<std::optional<std::string>> filenames(fragments.size());
        std::vector<std::exception_ptr> errors(fragments.size());
        std::vector<std::thread> pool;
        for (long long w = 0; w < max_workers; ++w) {
            pool.emplace_back([&, this] {
                while (true) {
                    if (!interrupt_trigger->load()) return;
                    size_t i = next_idx.fetch_add(1);
                    if (i >= fragments.size()) return;
                    try {
                        FragCtx copy = ctx;
                        download_single_fragment(copy, fragments[i], info_dict, is_fatal_fn);
                        filenames[i] = copy.fragment_filename_sanitized;
                    } catch (...) {
                        errors[i] = std::current_exception();
                    }
                }
            });
        }
        for (auto& t : pool) t.join();
        for (size_t i = 0; i < fragments.size(); ++i) {
            if (errors[i]) std::rethrow_exception(errors[i]);
            ctx.fragment_filename_sanitized = filenames[i].value_or("");
            ctx.fragment_index = fragments[i].frag_index;
            auto content = read_fragment(ctx);
            if (!append_one_fragment(ctx, decrypt_fragment(fragments[i], content),
                                     fragments[i].frag_index, is_fatal_fn, opts)) {
                return false;
            }
        }
    } else {
        for (auto& fragment : fragments) {
            if (!interrupt_trigger->load()) break;
            download_single_fragment(ctx, fragment, info_dict, is_fatal_fn);
            auto content = read_fragment(ctx);
            if (!append_one_fragment(ctx, decrypt_fragment(fragment, content),
                                     fragment.frag_index, is_fatal_fn, opts)) {
                return false;
            }
        }
    }

    if (opts.finish_func) {
        ctx.dest_stream->write(opts.finish_func());
    }
    return finish_frag_download(ctx, info_dict);
}

bool FragmentFD::download_and_append_fragments_multiple(
    std::vector<std::tuple<FragCtx*, std::vector<Fragment>, Value>> args,
    const FragDownloadOptions& opts) {
    auto interrupt_trigger = std::make_shared<std::atomic<bool>>(true);
    size_t max_progress = args.size();
    if (max_progress == 1) {
        auto& [ctx, fragments, info_dict] = args[0];
        FragDownloadOptions o = opts;
        o.interrupt_trigger = interrupt_trigger;
        return download_and_append_fragments(*ctx, fragments, info_dict, o);
    }
    bool is_live = false;
    for (const auto& [ctx, fragments, info_dict] : args) {
        (void)ctx;
        (void)fragments;
        if (info_dict.get_bool("is_live", false)) is_live = true;
    }
    std::vector<std::thread> threads;
    std::vector<bool> results(max_progress, false);
    std::vector<std::exception_ptr> errors(max_progress);
    for (size_t idx = 0; idx < args.size(); ++idx) {
        threads.emplace_back([&, idx] {
            try {
                auto& [ctx, fragments, info_dict] = args[idx];
                ctx->max_progress = (long long)max_progress;
                ctx->progress_idx = (long long)idx;
                FragDownloadOptions o = opts;
                o.interrupt_trigger = interrupt_trigger;
                results[idx] = download_and_append_fragments(*ctx, fragments, info_dict, o);
            } catch (...) {
                errors[idx] = std::current_exception();
            }
        });
    }
    for (auto& t : threads) t.join();
    for (auto& e : errors) {
        if (e) std::rethrow_exception(e);
    }
    bool result = true;
    for (bool r : results) result = result && r;
    if (!interrupt_trigger->load() && !is_live) {
        throw DownloadCancelled("Interrupted by user");
    }
    return result;
}

}  // namespace ytdlp
