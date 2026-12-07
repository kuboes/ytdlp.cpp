// Misc helpers from yt_dlp/utils/_utils.py: sanitize_filename/path,
// _change_extension / prepend+replace_extension / subtitles_filename,
// expand_path, orderedSet, merge/filter dicts, variadic, try_get,
// render_table, match_str, parse_http_range, determine_file_encoding,
// cli_option family, detect_exe_version / check_executable /
// get_exe_version, LazyList, PagedList, RetryManager, shell_quote.
#pragma once
#include <cstdint>
#include <stdexcept>
#include <functional>
#include <memory>
#include <tuple>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>
#include "infodict.hpp"

namespace ytdlp {

// is_id: nullopt == NO_DEFAULT (yt-dlp's new rules), true/false as given.
std::string sanitize_filename(const std::string& s, bool restricted = false,
                              std::optional<bool> is_id = std::nullopt);
// windows=true reproduces the win32 branch (tested with mocked platform).
std::string sanitize_path(const std::string& s, bool force = false, bool windows = false);

std::string prepend_extension(const std::string& filename, const std::string& ext,
                              const std::optional<std::string>& expected_real_ext = std::nullopt);
std::string replace_extension(const std::string& filename, const std::string& ext,
                              const std::optional<std::string>& expected_real_ext = std::nullopt);
std::string subtitles_filename(const std::string& filename, const std::string& sub_lang,
                               const std::string& sub_format,
                               const std::optional<std::string>& expected_real_ext = std::nullopt);

// _UnsafeExtensionError: thrown by sanitize_extension; enabled flag mirrors
// the Python class attribute (tests toggle it).
struct UnsafeExtensionError : std::runtime_error {
    explicit UnsafeExtensionError(const std::string& extension);
    std::string extension;
    static bool enabled;
    static std::string sanitize_extension(const std::string& extension, bool prepend = false,
                                          const std::vector<std::string>& allowed_exts = {});
};

std::string expand_path(const std::string& s);

template <typename T>
std::vector<T> ordered_set(const std::vector<T>& items) {
    std::vector<T> out;
    for (const T& v : items)
        if (std::find(out.begin(), out.end(), v) == out.end()) out.push_back(v);
    return out;
}
std::vector<Value> ordered_set_values(const std::vector<Value>& items);

Value merge_dicts(const std::vector<Value>& dicts);
Value filter_dict(const Value& dct, const std::function<bool(const std::string&, const Value&)>& cond = nullptr);
// variadic: arrays pass through, everything else is wrapped in a 1-list.
// With blocked="dict", strings also pass through (Python's
// variadic(x, allowed_types=dict)); dicts are then wrapped instead.
Value variadic(const Value& x);
Value variadic(const Value& x, const std::string& blocked);
// try_call: call fn, returning nullopt on any exception; when
// expected_type is given, only values of that type pass through.
std::optional<Value> try_call(const std::function<std::optional<Value>()>& fn,
                              const std::optional<std::string>& expected_type = std::nullopt);
std::optional<Value> try_get(const Value& src,
                             const std::function<std::optional<Value>(const Value&)>& getter);
std::string join_nonempty(const std::vector<std::optional<std::string>>& values,
                          const std::string& delim = "-");
std::string format_field(const Value& obj, const Value& field, const std::string& templ = "%s",
                         const std::optional<Value>& ignore = std::nullopt,
                         const std::string& def = "");

// delim is the delimiter string for the separator row ("" == no row).
std::string render_table(const std::vector<std::string>& header_row,
                         const std::vector<std::vector<std::string>>& data,
                         const std::string& delim = "", int extra_gap = 0, bool hide_empty = false);
bool match_str(const std::string& filter_str, const Value& dct, bool incomplete = false);
bool match_str(const std::string& filter_str, const Value& dct, const std::set<std::string>& incomplete);

std::tuple<std::optional<long long>, std::optional<long long>, std::optional<long long>>
parse_http_range(const std::string& range);
std::pair<std::optional<std::string>, size_t> determine_file_encoding(const std::vector<uint8_t>& data);

std::vector<std::string> cli_option(const Value& params, const std::string& command_option,
                                    const std::string& param,
                                    const std::optional<std::string>& separator = std::nullopt);
std::vector<std::string> cli_bool_option(const Value& params, const std::string& command_option,
                                         const std::string& param, const std::string& true_value = "true",
                                         const std::string& false_value = "false",
                                         const std::optional<std::string>& separator = std::nullopt);
std::vector<std::string> cli_valueless_option(const Value& params, const std::string& command_option,
                                              const std::string& param, const Value& expected_value = Value(true));
std::vector<std::string> cli_configuration_args(const Value& argdict,
                                                const std::vector<Value>& keys,
                                                const std::vector<std::string>& def = {},
                                                bool use_compat = true);

std::string detect_exe_version(const std::string& output, const std::string& version_re = "",
                               const std::string& unrecognized = "present");
// Returns the exe name if runnable, empty string otherwise.
std::string check_executable(const std::string& exe, const std::vector<std::string>& args = {});
std::optional<std::string> get_exe_version(const std::string& exe,
                                           const std::vector<std::string>& args = {"--version"},
                                           const std::string& version_re = "",
                                           const std::vector<std::string>& unrecognized = {"present", "broken"});

std::string shell_quote_args(const std::vector<std::string>& args);

// Lazy immutable list from a generator.
class LazyList {
public:
    using Generator = std::function<std::optional<Value>()>;
    explicit LazyList(Generator gen, bool reverse = false);
    explicit LazyList(std::vector<Value> items, bool reverse = false);
    // Shares generator state + cache (like Python's __reversed__/__copy__).
    LazyList reversed() const;
    LazyList copy() const;

    Value at(long long idx);                       // throws std::out_of_range
    std::vector<Value> slice(std::optional<long long> start, std::optional<long long> stop,
                             long long step = 1);
    std::vector<Value> exhaust();                  // whole list (reversed if reversed)
    std::vector<Value> cache() const;              // items pulled so far
    size_t size();                                 // exhausts
    bool empty();
    std::vector<Value> to_vector();                // iteration order

private:
    struct State {
        Generator gen;
        std::vector<Value> cache;
        bool exhausted = false;
        bool reversed = false;
    };
    std::shared_ptr<State> state_;
    void pull(long long n);
    void exhaust_state();
    static long long reverse_index(long long x) { return ~x; }
};

class PagedList {
public:
    using PageFunc = std::function<std::vector<Value>(long long pagenum)>;
    PagedList(PageFunc pagefunc, long long pagesize, bool use_cache = true);
    virtual ~PagedList() = default;
    std::vector<Value> getpage(long long pagenum);
    std::vector<Value> getslice(long long start = 0, std::optional<long long> end = std::nullopt);
    Value at(long long idx);  // throws std::out_of_range
    bool empty();
    size_t size();  // getslice() length (tests only)

protected:
    virtual std::vector<Value> getslice_impl(long long start, std::optional<long long> end) = 0;
    PageFunc pagefunc_;
    long long pagesize_;
    long long pagecount_ = -1;  // -1 == inf
    bool use_cache_;
    std::map<long long, std::vector<Value>> cache_;
};

class OnDemandPagedList : public PagedList {
public:
    OnDemandPagedList(PageFunc pagefunc, long long pagesize) : PagedList(pagefunc, pagesize) {}

protected:
    std::vector<Value> getslice_impl(long long start, std::optional<long long> end) override;
};

class InAdvancePagedList : public PagedList {
public:
    InAdvancePagedList(PageFunc pagefunc, long long pagecount, long long pagesize);

protected:
    std::vector<Value> getslice_impl(long long start, std::optional<long long> end) override;
};

// RetryManager: `while (rm.next()) { try {...} catch (...) { rm.set_error(...); } }`
class RetryManager {
public:
    using ErrorCallback = std::function<void(const std::string& error, int attempt, int retries)>;
    RetryManager(int retries, ErrorCallback error_callback);
    bool next();
    void set_error(const std::string& error);
    int attempt() const { return attempt_; }

private:
    enum class State { kNone, kFresh, kSet };
    int retries_;
    ErrorCallback callback_;
    int attempt_ = 0;
    State state_ = State::kNone;
    std::string error_;
};
void report_retry(const std::string& e, int count, int retries, std::optional<double> sleep_seconds,
                  const std::function<void(const std::string&)>& warn,
                  const std::function<void(const std::string&)>& info);

}  // namespace ytdlp
