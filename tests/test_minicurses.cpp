// Tests for minicurses, ported from yt_dlp/minicurses.py semantics.
// No Python-side unit test exists; expected values were captured from
// running the Python code (format_text outputs, error messages, and
// MultilinePrinter byte streams) and pinned here.
#include "test_common.hpp"
#include "../src/minicurses.hpp"
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>
using namespace ytdlp;

// CHECK_THROWS only checks that something throws; this also pins the message.
static void check_format_error(const std::string& f, const std::string& expected_msg) {
    bool threw = false;
    std::string msg;
    try {
        (void)format_text("x", f);
    } catch (const std::invalid_argument& e) {
        threw = true;
        msg = e.what();
    } catch (...) {
        threw = true;
        msg = "<wrong exception type>";
    }
    CHECK(threw);
    CHECK_EQ(msg, expected_msg);
}

int main() {
    // format_text: colours, light, bg, styles
    CHECK_EQ(format_text("x", "red"), "\x1b[0;31mx\x1b[0m");
    CHECK_EQ(format_text("x", "bold green on light blue"), "\x1b[1;32m\x1b[0;104mx\x1b[0m");
    CHECK_EQ(format_text("x", "light red"), "\x1b[0;91mx\x1b[0m");
    CHECK_EQ(format_text("x", "on blue"), "\x1b[44mx\x1b[0m");
    CHECK_EQ(format_text("x", "red on green"), "\x1b[0;31m\x1b[42mx\x1b[0m");
    CHECK_EQ(format_text("x", "underlined white on black"), "\x1b[4;37m\x1b[40mx\x1b[0m");
    CHECK_EQ(format_text("x", "normal red"), "\x1b[0;31mx\x1b[0m");
    CHECK_EQ(format_text("x", "light cyan on light yellow"), "\x1b[0;96m\x1b[0;103mx\x1b[0m");
    CHECK_EQ(format_text("x", "BOLD RED"), "\x1b[1;31mx\x1b[0m");
    CHECK_EQ(format_text("x", "  red  "), "\x1b[0;31mx\x1b[0m");
    CHECK_EQ(format_text("x", "on light red"), "\x1b[0;101mx\x1b[0m");
    CHECK_EQ(format_text("x", "red on purple"), "\x1b[0;31m\x1b[45mx\x1b[0m");
    CHECK_EQ(format_text("x", ""), "x"); // no formatting: text unchanged
    // RESET inside text is replaced with fg+bg (Python quirk)
    CHECK_EQ(format_text("a\x1b[0mb", "red"), "\x1b[0;31ma\x1b[0;31mb\x1b[0m");
    CHECK_EQ(format_text("a\x1b[0mb", "red on blue"), "\x1b[0;31m\x1b[44ma\x1b[0;31m\x1b[44mb\x1b[0m");
    CHECK_EQ(format_text("a\x1b[0mb", ""), "a\x1b[0mb"); // no colour: no replacement

    // format_text: error messages (Python SyntaxError text, as invalid_argument)
    check_format_error("on", "Empty background format specified in 'ON'");
    check_format_error("red on", "Empty background format specified in 'RED ON'");
    check_format_error("red ON", "Empty background format specified in 'RED ON'");
    check_format_error("red on light", "LIGHT in 'RED ON LIGHT' must be a color");
    check_format_error("red blue", "Invalid format 'RED' in 'RED BLUE'");
    check_format_error("red on blue extra", "EXTRA in 'RED ON BLUE EXTRA' must be a color");
    check_format_error("foo", "FOO in 'FOO' must be a color");
    check_format_error("on foo", "FOO in 'ON FOO' must be a color");
    check_format_error("red on foo", "FOO in 'RED ON FOO' must be a color");
    check_format_error("light", "LIGHT in 'LIGHT' must be a color");
    check_format_error("bold", "BOLD in 'BOLD' must be a color");
    check_format_error("bold foo", "FOO in 'BOLD FOO' must be a color");
    check_format_error("red on blue on green", "Invalid format 'RED ON' in 'RED ON BLUE ON GREEN'");
    check_format_error("on on blue", "ON in 'ON ON BLUE' must be a color");

    // CONTROL_SEQUENCES
    CHECK_EQ(std::string(control_sequences::DOWN), "\n");
    CHECK_EQ(std::string(control_sequences::UP), "\x1b[A");
    CHECK_EQ(std::string(control_sequences::ERASE_LINE), "\x1b[K");
    CHECK_EQ(std::string(control_sequences::RESET), "\x1b[0m");

    // supports_terminal_sequences: string streams are never ttys
    {
        std::ostringstream oss;
        CHECK(!supports_terminal_sequences(&oss));
        CHECK(!supports_terminal_sequences(nullptr));
    }

    // MultilinePrinterBase: write forwards, print_at_line/end are no-ops
    {
        std::ostringstream oss;
        MultilinePrinterBase p(&oss, 2);
        CHECK_EQ(p.maximum(), 1);
        p.print_at_line("x", 0);
        p.end();
        CHECK_EQ(oss.str(), "");
        p.write("a");
        p.write("b");
        CHECK_EQ(oss.str(), "ab");
    }

    // QuietMultilinePrinter: print_at_line/end output nothing; write() still
    // forwards (inherited base behaviour, as in Python).
    {
        std::ostringstream oss;
        QuietMultilinePrinter p(&oss, 1);
        p.print_at_line("x", 0);
        p.end();
        CHECK_EQ(oss.str(), "");
        p.write("y");
        CHECK_EQ(oss.str(), "y");
    }

    // BreaklineStatusPrinter: line-numbered lines, each with '\n'
    {
        std::ostringstream oss;
        BreaklineStatusPrinter p(&oss, 2);
        p.print_at_line("msg", 0);
        p.print_at_line("msg2", 1);
        CHECK_EQ(oss.str(), "1: msg\n2: msg2\n");
    }
    {
        // lines=1: no line numbers
        std::ostringstream oss;
        BreaklineStatusPrinter p(&oss, 1);
        p.print_at_line("msg", 0);
        CHECK_EQ(oss.str(), "msg\n");
    }

    // MultilineLogger: write goes to the debug callback; print_at_line adds
    // the line number.
    {
        std::string got;
        MultilineLogger p([&](const std::string& s) { got += "DBG:" + s; }, 2);
        CHECK(!p.have_fullcap());
        p.print_at_line("hello", 0);
        p.write("raw");
        CHECK_EQ(got, "DBG:1: helloDBG:raw");
    }

    // MultilinePrinter, FULLCAP (forced): \r + UP/DOWN + ERASE_LINE
    {
        std::ostringstream oss;
        MultilinePrinter p(&oss, 2, true, 1);
        CHECK(p.have_fullcap());
        p.print_at_line("hello", 0);
        p.print_at_line("world", 1);
        p.print_at_line("again", 0);
        p.end();
        CHECK_EQ(oss.str(), "\r\x1b[Khello\r\n\x1b[Kworld\r\x1b[A\x1b[Kagain\r\n\n");
    }
    {
        // preserve_output=false: erase everything on end()
        std::ostringstream oss;
        MultilinePrinter p(&oss, 2, false, 1);
        p.print_at_line("hello", 0);
        p.end();
        CHECK_EQ(oss.str(), "\r\x1b[Khello\r\n\x1b[K\x1b[A\x1b[K");
    }
    {
        // moving down two lines, then non-preserving end() over 3 lines
        std::ostringstream oss;
        MultilinePrinter p(&oss, 3, false, 1);
        p.print_at_line("x", 2);
        p.end();
        CHECK_EQ(oss.str(), "\r\n\n\x1b[Kx\r\x1b[K\x1b[A\x1b[K\x1b[A\x1b[K");
    }
    {
        // end() with nothing printed: just move to the last line + '\n'
        std::ostringstream oss;
        MultilinePrinter p(&oss, 2, true, 1);
        p.end();
        CHECK_EQ(oss.str(), "\r\n\n");
    }
    {
        // down movement only (no UP)
        std::ostringstream oss;
        MultilinePrinter p(&oss, 3, true, 1);
        p.print_at_line("x", 1);
        p.end();
        CHECK_EQ(oss.str(), "\r\n\x1b[Kx\r\n\n");
    }

    // MultilinePrinter, no FULLCAP: \r/\n + space padding
    {
        // same line redraw pads the shorter text with spaces
        std::ostringstream oss;
        MultilinePrinter p(&oss, 1, true, 0);
        CHECK(!p.have_fullcap());
        p.print_at_line("longtext", 0);
        p.print_at_line("short", 0);
        p.end();
        CHECK_EQ(oss.str(), "\rlongtext\rshort   \n");
    }
    {
        // different line (same pos value here, lines=1): '\r' each time
        std::ostringstream oss;
        MultilinePrinter p(&oss, 1, true, 0);
        p.print_at_line("a", 0);
        p.print_at_line("b", 0);
        p.end();
        CHECK_EQ(oss.str(), "\ra\rb\n");
    }
    {
        // preserve_output=false: '\r' + spaces + '\r'
        std::ostringstream oss;
        MultilinePrinter p(&oss, 1, false, 0);
        p.print_at_line("hello", 0);
        p.end();
        CHECK_EQ(oss.str(), "\rhello\r     \r");
    }
    {
        // lines=2: line numbers, '\n' between lines
        std::ostringstream oss;
        MultilinePrinter p(&oss, 2, true, 0);
        p.print_at_line("x", 0);
        p.print_at_line("y", 1);
        p.end();
        CHECK_EQ(oss.str(), "\r1: x\n2: y\n");
    }
    {
        // lines=2, non-preserving end(): erase last line with spaces
        std::ostringstream oss;
        MultilinePrinter p(&oss, 2, false, 0);
        p.print_at_line("x", 0);
        p.print_at_line("y", 1);
        p.end();
        CHECK_EQ(oss.str(), "\r1: x\n2: y\r    \r");
    }
    {
        // end() with nothing printed
        std::ostringstream oss;
        MultilinePrinter p(&oss, 1, true, 0);
        p.end();
        CHECK_EQ(oss.str(), "\n");
    }

    return test_finish("test_minicurses");
}
