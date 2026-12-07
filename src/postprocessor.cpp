// Port of yt_dlp/postprocessor/common.py. See the header for the
// deliberate differences from Python.
#include "postprocessor.hpp"

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/xattr.h>
#include <unistd.h>
#include <utime.h>

#include <openssl/evp.h>

namespace ytdlp {
namespace {

std::string to_lower(std::string s) {
    for (char& c : s) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return s;
}

// shlex.quote for one word.
std::string shlex_quote_one(const std::string& s) {
    if (s.empty()) return "''";
    bool safe = true;
    for (unsigned char c : s) {
        bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
                  c == '_' || c == '@' || c == '%' || c == '+' || c == '=' || c == ':' ||
                  c == ',' || c == '.' || c == '/' || c == '-' || c == '+';
        if (!ok) {
            safe = false;
            break;
        }
    }
    if (safe) return s;
    std::string out = "'";
    for (char c : s) {
        if (c == '\'') out += "'\\''";
        else out += c;
    }
    out += "'";
    return out;
}

}  // namespace

XAttrMetadataError::XAttrMetadataError(int code, const std::string& msg)
    : PostProcessingError(msg), code(code) {
    if (code == ENOSPC || code == EDQUOT || msg.find("No space left") != std::string::npos ||
        msg.find("Disk quota exceeded") != std::string::npos) {
        reason = "NO_SPACE";
    } else if (code == E2BIG || msg.find("Argument list too long") != std::string::npos) {
        reason = "VALUE_TOO_LONG";
    } else {
        reason = "UNSUPPORTED";
    }
}

Value PpYdl::get_param(const std::string& name, Value def) const {
    const Value* v = params.find(name);
    return v ? *v : def;
}

bool PpYdl::has_compat_opt(const std::string& name) const {
    const Value* opts = params.find("compat_opts");
    if (!opts || !opts->is_array()) return false;
    for (const auto& o : opts->as_array()) {
        if (o.is_string() && o.as_string() == name) return true;
    }
    return false;
}

PostProcessor::PostProcessor(PpYdl* ydl, std::string pp_name) : pp_name_(std::move(pp_name)) {
    // The base __init__ always adds report_progress as a hook; here the
    // hook is a no-op sink unless the caller adds its own.
    progress_hooks_.push_back([](const Value&) {});
    set_downloader(ydl);
}

void PostProcessor::set_downloader(PpYdl* ydl) {
    ydl_ = ydl;
}

std::pair<std::vector<std::string>, Value> PostProcessor::run_wrapped(Value info) {
    Value info_copy = info;
    hook_progress("started", info_copy);
    auto ret = run_impl(std::move(info));
    hook_progress("finished", info_copy);
    return ret;
}

std::pair<std::vector<std::string>, Value> PostProcessor::run_impl(Value info) {
    return {{}, std::move(info)};
}

void PostProcessor::hook_progress(const std::string& status, const Value& info_dict) {
    if (progress_hooks_.empty()) return;
    Value s = Value::object({
        {"status", Value(status)},
        {"info_dict", info_dict},
        {"postprocessor", Value(pp_key())},
    });
    for (const auto& ph : progress_hooks_) ph(s);
}

void PostProcessor::to_screen(const std::string& text, bool prefix) {
    if (!ydl_) return;
    ydl_->to_screen(prefix ? "[" + pp_key() + "] " + text : text);
}

void PostProcessor::report_warning(const std::string& text) {
    if (ydl_) ydl_->report_warning(text);
}

void PostProcessor::write_debug(const std::string& text) {
    if (ydl_) ydl_->write_debug(text);
}

void PostProcessor::deprecation_warning(const std::string& msg) {
    if (ydl_) ydl_->deprecation_warning(msg);
}

void PostProcessor::try_utime(const std::string& path, double atime, double mtime,
                              const std::string& errnote) {
    struct utimbuf times {};
    times.actime = static_cast<time_t>(atime);
    times.modtime = static_cast<time_t>(mtime);
    if (::utime(path.c_str(), &times) != 0) report_warning(errnote);
}

std::vector<std::string> PostProcessor::configuration_args(
    const std::string& exe, const std::vector<std::string>& keys, std::vector<std::string> def) {
    // _configuration_args(pp_key, get_param('postprocessor_args'), exe, ...)
    std::string main_key = to_lower(pp_key());
    std::string exe_l = to_lower(exe);
    std::string root_key = main_key == exe_l ? exe_l : main_key + "+" + exe_l;
    std::vector<std::string> key_list;
    if (keys.empty()) {
        key_list = {root_key};
    } else {
        for (const auto& k : keys) key_list.push_back(root_key + k);
    }
    std::vector<std::vector<std::string>> key_groups;
    bool root_in_keys = false;
    for (const auto& k : key_list) {
        if (k == root_key) root_in_keys = true;
        key_groups.push_back({k});
    }
    bool use_compat = true;
    if (root_in_keys) {
        if (main_key != exe_l) key_groups.push_back({main_key, exe_l});
        key_groups.push_back({"default"});
    } else {
        use_compat = false;
    }
    Value argdict = get_param("postprocessor_args", Value());
    return cli_configuration_args(argdict, key_groups, std::move(def), use_compat);
}

std::optional<Value> PostProcessor::download_json(const std::string& url,
                                                  const std::vector<int>& expected_http_errors) {
    write_debug(pp_key() + " query: " + url);
    if (!ydl_ || !ydl_->urlopen) {
        throw PostProcessingError("Unable to communicate with " + pp_key() + " API: no downloader");
    }
    int retries = 3;
    const Value* rv = ydl_->params.find("extractor_retries");
    if (rv && rv->is_number()) retries = static_cast<int>(rv->as_number());
    std::string last_err;
    for (int count = 0; count <= retries; ++count) {
        try {
            std::vector<uint8_t> body = ydl_->urlopen(url, {});
            std::string text(body.begin(), body.end());
            return parse_json(text);
        } catch (const HttpError& e) {
            bool expected = false;
            for (int s : expected_http_errors) {
                if (s == e.status()) expected = true;
            }
            if (expected) return std::nullopt;
            last_err = e.what();
        } catch (const NetworkError& e) {
            last_err = e.what();
        }
        if (count < retries) {
            report_warning("Unable to communicate with " + pp_key() + " API: " + last_err +
                           " (retry " + std::to_string(count + 1) + ")");
        }
    }
    throw PostProcessingError("Unable to communicate with " + pp_key() + " API: " + last_err);
}

void PostProcessor::delete_downloaded_files(const std::vector<std::string>& files) {
    if (ydl_ && ydl_->delete_downloaded_files) {
        ydl_->delete_downloaded_files(files);
        return;
    }
    for (const auto& f : files) {
        if (!f.empty()) std::filesystem::remove(f);
    }
}

bool restrict_to(const PpYdl* ydl, const Value& info, bool video, bool audio, bool images,
                 bool simulated) {
    if (!simulated && ydl) {
        Value sim = ydl->get_param("simulate", Value(false));
        Value skip = ydl->get_param("skip_download", Value(false));
        if ((sim.is_bool() && sim.as_bool()) || (skip.is_bool() && skip.as_bool())) {
            return false;
        }
    }
    std::string format_type;
    const Value* vc = info.find("vcodec");
    const Value* ac = info.find("acodec");
    if (!vc || !vc->is_string() || vc->as_string() != "none") {
        format_type = "video";
    } else if (ac && ac->is_string() && ac->as_string() != "none") {
        format_type = "audio";
    } else {
        format_type = "images";
    }
    if (format_type == "video") return video;
    if (format_type == "audio") return audio;
    return images;
}

std::string hyphenate_date(const std::string& date_str) {
    if (date_str.size() == 8) {
        bool digits = true;
        for (char c : date_str) {
            if (c < '0' || c > '9') digits = false;
        }
        if (digits) {
            return date_str.substr(0, 4) + "-" + date_str.substr(4, 2) + "-" + date_str.substr(6, 2);
        }
    }
    return date_str;
}

std::string shell_quote(const std::vector<std::string>& args) {
    std::string out;
    for (size_t i = 0; i < args.size(); ++i) {
        if (i) out += ' ';
        out += shlex_quote_one(args[i]);
    }
    return out;
}

std::string prepend_extension(const std::string& filename, const std::string& ext) {
    std::filesystem::path p(filename);
    std::string stem = p.stem().string();
    std::string suffix = p.extension().string();
    std::filesystem::path out = p.parent_path() / (stem + "." + ext + suffix);
    return out.string();
}

std::vector<std::string> ordered_set(const std::vector<std::string>& items) {
    std::vector<std::string> out;
    for (const auto& x : items) {
        bool seen = false;
        for (const auto& y : out) {
            if (y == x) seen = true;
        }
        if (!seen) out.push_back(x);
    }
    return out;
}

std::vector<std::string> cli_configuration_args(const Value& argdict,
                                                const std::vector<std::vector<std::string>>& keys,
                                                std::vector<std::string> def, bool use_compat) {
    if (argdict.is_array()) {  // backward-compat list form
        if (use_compat) {
            std::vector<std::string> out;
            for (const auto& v : argdict.as_array()) {
                if (v.is_string()) out.push_back(v.as_string());
            }
            return out;
        }
        return def;
    }
    if (argdict.is_null()) return def;
    if (!argdict.is_object()) return def;
    for (const auto& key_list : keys) {
        std::vector<std::string> arg_list;
        for (const auto& key : key_list) {
            const Value* v = argdict.find(to_lower(key));
            if (v && v->is_array()) {
                for (const auto& item : v->as_array()) {
                    if (item.is_string()) arg_list.push_back(item.as_string());
                }
            }
        }
        if (!arg_list.empty()) return arg_list;
    }
    return def;
}

void write_xattr(const std::string& path, const std::string& key,
                 const std::vector<uint8_t>& value) {
    if (::setxattr(path.c_str(), key.c_str(), value.data(), value.size(), 0) == 0) return;
    int e = errno;
    throw XAttrMetadataError(e, std::strerror(e));
}

std::string sha256_hex(const std::string& input) {
    unsigned char digest[EVP_MAX_MD_SIZE];
    unsigned int len = 0;
    EVP_MD_CTX* ctx = EVP_MD_CTX_new();
    EVP_DigestInit_ex(ctx, EVP_sha256(), nullptr);
    EVP_DigestUpdate(ctx, input.data(), input.size());
    EVP_DigestFinal_ex(ctx, digest, &len);
    EVP_MD_CTX_free(ctx);
    static const char* kHex = "0123456789abcdef";
    std::string out;
    for (unsigned int i = 0; i < len; ++i) {
        out += kHex[digest[i] >> 4];
        out += kHex[digest[i] & 0xF];
    }
    return out;
}

std::string url_encode(const std::vector<std::pair<std::string, std::string>>& pairs) {
    static const char* kHex = "0123456789ABCDEF";
    auto enc = [&](const std::string& s) {
        std::string out;
        for (unsigned char c : s) {
            bool safe = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                        (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~';
            if (safe) {
                out += static_cast<char>(c);
            } else {
                out += '%';
                out += kHex[c >> 4];
                out += kHex[c & 0xF];
            }
        }
        return out;
    };
    std::string out;
    for (size_t i = 0; i < pairs.size(); ++i) {
        if (i) out += '&';
        out += enc(pairs[i].first);
        out += '=';
        out += enc(pairs[i].second);
    }
    return out;
}

}  // namespace ytdlp
