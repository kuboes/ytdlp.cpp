// Port of yt_dlp/minicurses.py (CONTROL_SEQUENCES, format_text,
// MultilinePrinterBase and its subclasses).
// Python semantics preserved, including:
//  - format_text's SyntaxError-equivalent messages (as std::invalid_argument),
//  - the RESET-in-text replacement quirk (RESET inside text is replaced
//    with fg+bg instead of ending the formatting),
//  - MultilinePrinter's FULLCAP / non-FULLCAP cursor branches,
//  - QuietMultilinePrinter inheriting the base write() (so write() still
//    forwards; only print_at_line/end are no-ops).
// Differences from Python:
//  - stream is std::ostream* (nullptr = stderr, matching write_string's
//    default); MultilineLogger takes a debug callback instead of a logger
//    object.
//  - supports_terminal_sequences only recognises std::cout/cerr/clog as
//    possible ttys; any other stream is never a tty. It also follows the
//    Python code exactly: on non-Windows it only requires TERM to be set
//    (it does NOT exclude TERM=dumb).
//  - have_fullcap is an optional constructor override (-1 = auto-detect,
//    0/1 = forced) so the FULLCAP branches are testable with a string
//    stream; Python computes it from the stream only.
//  - No __enter__/__exit__; call end() explicitly.
#pragma once

#include <functional>
#include <mutex>
#include <ostream>
#include <string>

namespace ytdlp {

// CONTROL_SEQUENCES from minicurses.py
namespace control_sequences {
inline constexpr const char* DOWN = "\n";
inline constexpr const char* UP = "\033[A";
inline constexpr const char* ERASE_LINE = "\033[K";
inline constexpr const char* RESET = "\033[0m";
} // namespace control_sequences

// Helpers re-implemented here from yt_dlp/utils/_utils.py (core; not ported).
// supports_terminal_sequences: true only if TERM is set (non-Windows) and
// the stream is a tty (std::cout/cerr/clog only; other streams are never
// ttys, nullptr never is).
bool supports_terminal_sequences(const std::ostream* stream);
// write_string: writes s to out (nullptr = std::cerr, as Python defaults
// to sys.stderr) and flushes.
void write_string(const std::string& s, std::ostream* out = nullptr);

// format_text(text, f): f is "[style] [light] font_color [on [light] bg_color]".
// Throws std::invalid_argument with Python's SyntaxError message text on
// malformed formats.
std::string format_text(const std::string& text, const std::string& f);

class MultilinePrinterBase {
public:
    // have_fullcap: -1 = auto-detect via supports_terminal_sequences(stream),
    // 0/1 = forced (test seam; Python always auto-detects).
    MultilinePrinterBase(std::ostream* stream = nullptr, int lines = 1, int have_fullcap = -1);
    virtual ~MultilinePrinterBase() = default;

    virtual void print_at_line(const std::string& text, int pos);
    virtual void end();
    virtual void write(const std::string& text);

    int maximum() const { return maximum_; }
    bool have_fullcap() const { return have_fullcap_; }

protected:
    std::string add_line_number(const std::string& text, int line) const;

    std::ostream* stream_;
    int maximum_;
    bool have_fullcap_;
};

// Does nothing on print_at_line/end; write() still forwards (base behaviour).
class QuietMultilinePrinter : public MultilinePrinterBase {
public:
    using MultilinePrinterBase::MultilinePrinterBase;
};

// stream is a logger object in Python; here it is a debug callback.
class MultilineLogger : public MultilinePrinterBase {
public:
    MultilineLogger(std::function<void(const std::string&)> debug, int lines = 1);
    void write(const std::string& text) override;
    void print_at_line(const std::string& text, int pos) override;

private:
    std::function<void(const std::string&)> debug_;
};

class BreaklineStatusPrinter : public MultilinePrinterBase {
public:
    using MultilinePrinterBase::MultilinePrinterBase;
    void print_at_line(const std::string& text, int pos) override;
};

class MultilinePrinter : public MultilinePrinterBase {
public:
    MultilinePrinter(std::ostream* stream = nullptr, int lines = 1,
                     bool preserve_output = true, int have_fullcap = -1);
    void print_at_line(const std::string& text, int pos) override;
    void end() override;

private:
    // _move_cursor generator, collected into one string.
    std::string move_cursor(int dest);

    bool preserve_output_;
    int lastline_ = 0;
    int lastlength_ = 0;
    std::mutex movelock_;
};

} // namespace ytdlp
