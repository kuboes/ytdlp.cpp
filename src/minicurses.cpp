#include "minicurses.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <iostream>
#include <map>
#include <utility>
#include <vector>

#ifndef _WIN32
#include <unistd.h>
#endif

namespace ytdlp {
namespace {

const std::map<std::string, char>& colors() {
    static const std::map<std::string, char> c = {
        {"BLACK", '0'}, {"RED", '1'}, {"GREEN", '2'}, {"YELLOW", '3'},
        {"BLUE", '4'}, {"PURPLE", '5'}, {"CYAN", '6'}, {"WHITE", '7'},
    };
    return c;
}

const std::map<std::string, char>& text_styles() {
    static const std::map<std::string, char> s = {
        {"NORMAL", '0'}, {"BOLD", '1'}, {"UNDERLINED", '4'},
    };
    return s;
}

std::string upper_ascii(const std::string& s) {
    std::string out = s;
    for (char& c : out) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return out;
}

// Python str.split() with no args: split on runs of whitespace.
std::vector<std::string> split_ws(const std::string& s) {
    std::vector<std::string> tokens;
    size_t i = 0;
    while (i < s.size()) {
        while (i < s.size() && std::isspace(static_cast<unsigned char>(s[i]))) ++i;
        if (i >= s.size()) break;
        size_t j = i;
        while (j < s.size() && !std::isspace(static_cast<unsigned char>(s[j]))) ++j;
        tokens.push_back(s.substr(i, j - i));
        i = j;
    }
    return tokens;
}

std::string join_tokens(const std::vector<std::string>& tokens, const std::string& sep) {
    std::string out;
    for (size_t i = 0; i < tokens.size(); ++i) {
        if (i) out += sep;
        out += tokens[i];
    }
    return out;
}

// Python repr() of a str without quotes inside: '...'.
std::string repr_single(const std::string& s) { return "'" + s + "'"; }

std::string replace_all(std::string text, const std::string& from, const std::string& to) {
    if (from.empty()) return text;
    size_t pos = 0;
    while ((pos = text.find(from, pos)) != std::string::npos) {
        text.replace(pos, from.size(), to);
        pos += to.size();
    }
    return text;
}

bool has_token(const std::vector<std::string>& tokens, const std::string& t) {
    return std::find(tokens.begin(), tokens.end(), t) != tokens.end();
}

} // namespace

bool supports_terminal_sequences(const std::ostream* stream) {
#ifdef _WIN32
    // Python: False unless WINDOWS_VT_MODE is enabled; this port never
    // enables it.
    (void)stream;
    return false;
#else
    const char* term = std::getenv("TERM");
    if (!term || !*term) return false;
    if (!stream) return false;
    if (stream == &std::cout) return ::isatty(STDOUT_FILENO) != 0;
    if (stream == &std::cerr || stream == &std::clog) return ::isatty(STDERR_FILENO) != 0;
    return false;
#endif
}

void write_string(const std::string& s, std::ostream* out) {
    if (!out) out = &std::cerr;
#ifdef _WIN32
    // Python (nt + supports_terminal_sequences): pad line breaks with a
    // space so the console does not eat them.
    std::string text = s;
    if (supports_terminal_sequences(out)) {
        std::string padded;
        for (size_t i = 0; i < text.size();) {
            if (text[i] == '\r' || text[i] == '\n') {
                size_t j = i;
                while (j < text.size() && (text[j] == '\r' || text[j] == '\n')) ++j;
                padded += ' ';
                padded += text.substr(i, j - i);
                i = j;
            } else {
                padded += text[i++];
            }
        }
        text = padded;
    }
    out->write(text.data(), static_cast<std::streamsize>(text.size()));
#else
    out->write(s.data(), static_cast<std::streamsize>(s.size()));
#endif
    out->flush();
}

std::string format_text(const std::string& text, const std::string& f) {
    const std::string fu = upper_ascii(f);
    std::vector<std::string> tokens = split_ws(fu);

    std::string bg_color;
    if (has_token(tokens, "ON")) {
        if (tokens.back() == "ON") {
            throw std::invalid_argument("Empty background format specified in " + repr_single(fu));
        }
        if (!colors().count(tokens.back())) {
            throw std::invalid_argument(tokens.back() + " in " + repr_single(fu) + " must be a color");
        }
        bg_color = std::string("4") + colors().at(tokens.back());
        tokens.pop_back();
        if (!tokens.empty() && tokens.back() == "LIGHT") {
            bg_color = "0;10" + bg_color.substr(1);
            tokens.pop_back();
        }
        if (tokens.empty() || tokens.back() != "ON") {
            // Python: f.split(" ON ", 1)[1]
            std::string rest;
            size_t pos = fu.find(" ON ");
            if (pos != std::string::npos) {
                rest = fu.substr(pos + 4);
            } else {
                rest = join_tokens(tokens, " ");
            }
            throw std::invalid_argument("Invalid format " + repr_single(rest) + " in " + repr_single(fu));
        }
        bg_color = std::string("\033[") + bg_color + "m";
        tokens.pop_back();
    }

    std::string fg_color;
    if (tokens.empty()) {
        fg_color = "";
    } else if (!colors().count(tokens.back())) {
        throw std::invalid_argument(tokens.back() + " in " + repr_single(fu) + " must be a color");
    } else {
        fg_color = std::string("3") + colors().at(tokens.back());
        tokens.pop_back();
        if (!tokens.empty() && tokens.back() == "LIGHT") {
            fg_color = std::string("9") + fg_color.substr(1);
            tokens.pop_back();
        }
        std::string fg_style = "NORMAL";
        if (!tokens.empty() && text_styles().count(tokens.back())) {
            fg_style = tokens.back();
            tokens.pop_back();
        }
        fg_color = std::string("\033[") + text_styles().at(fg_style) + ";" + fg_color + "m";
        if (!tokens.empty()) {
            throw std::invalid_argument("Invalid format " + repr_single(join_tokens(tokens, " ")) +
                                        " in " + repr_single(fu));
        }
    }

    if (!fg_color.empty() || !bg_color.empty()) {
        std::string replaced = replace_all(text, control_sequences::RESET, fg_color + bg_color);
        return fg_color + bg_color + replaced + control_sequences::RESET;
    }
    return text;
}

MultilinePrinterBase::MultilinePrinterBase(std::ostream* stream, int lines, int have_fullcap)
    : stream_(stream), maximum_(lines - 1),
      have_fullcap_(have_fullcap < 0 ? supports_terminal_sequences(stream)
                                     : have_fullcap != 0) {}

void MultilinePrinterBase::print_at_line(const std::string&, int) {}

void MultilinePrinterBase::end() {}

void MultilinePrinterBase::write(const std::string& text) {
    write_string(text, stream_);
}

std::string MultilinePrinterBase::add_line_number(const std::string& text, int line) const {
    if (maximum_) return std::to_string(line + 1) + ": " + text;
    return text;
}

MultilineLogger::MultilineLogger(std::function<void(const std::string&)> debug, int lines)
    // Python: supports_terminal_sequences(logger object) is False (no isatty).
    : MultilinePrinterBase(nullptr, lines, 0), debug_(std::move(debug)) {}

void MultilineLogger::write(const std::string& text) {
    if (debug_) debug_(text);
}

void MultilineLogger::print_at_line(const std::string& text, int pos) {
    write(add_line_number(text, pos));
}

void BreaklineStatusPrinter::print_at_line(const std::string& text, int pos) {
    write(add_line_number(text, pos) + "\n");
}

MultilinePrinter::MultilinePrinter(std::ostream* stream, int lines, bool preserve_output, int have_fullcap)
    : MultilinePrinterBase(stream, lines, have_fullcap), preserve_output_(preserve_output) {}

std::string MultilinePrinter::move_cursor(int dest) {
    int current = std::min(lastline_, maximum_);
    std::string out = "\r";
    int distance = dest - current;
    if (distance < 0) {
        for (int i = 0; i < -distance; ++i) out += control_sequences::UP;
    } else if (distance > 0) {
        for (int i = 0; i < distance; ++i) out += control_sequences::DOWN;
    }
    lastline_ = dest;
    return out;
}

void MultilinePrinter::print_at_line(const std::string& text, int pos) {
    std::lock_guard<std::mutex> guard(movelock_);
    if (have_fullcap_) {
        write(move_cursor(pos) + control_sequences::ERASE_LINE + text);
        return;
    }

    std::string numbered = add_line_number(text, pos);
    size_t textlen = numbered.size();
    std::string prefix;
    if (lastline_ == pos) {
        // move cursor at the start of progress when writing to same line
        prefix = "\r";
        if (static_cast<size_t>(lastlength_) > textlen) {
            numbered += std::string(static_cast<size_t>(lastlength_) - textlen, ' ');
        }
        lastlength_ = static_cast<int>(textlen);
    } else {
        // otherwise, break the line
        prefix = "\n";
        lastlength_ = static_cast<int>(textlen);
    }
    write(prefix + numbered);
    lastline_ = pos;
}

void MultilinePrinter::end() {
    std::lock_guard<std::mutex> guard(movelock_);
    // move cursor to the end of the last line, and write line break
    // so that other to_screen calls can precede
    std::string text = have_fullcap_ ? move_cursor(maximum_) : "";
    if (preserve_output_) {
        write(text + "\n");
        return;
    }

    if (have_fullcap_) {
        std::string erased = text + control_sequences::ERASE_LINE;
        for (int i = 0; i < maximum_; ++i) {
            erased += control_sequences::UP;
            erased += control_sequences::ERASE_LINE;
        }
        write(erased);
    } else {
        write("\r" + std::string(static_cast<size_t>(lastlength_), ' ') + "\r");
    }
}

} // namespace ytdlp
