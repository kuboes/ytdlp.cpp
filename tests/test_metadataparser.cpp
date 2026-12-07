// Tests for postprocessor/metadataparser.py.
// Python oracle: test/test_postprocessors.py::TestMetadataFromField
// (format_to_regex / field_to_template / to_action, translated
// verbatim) plus run() behaviour for INTERPRET and REPLACE.
#include "test_common.hpp"

#include "pp_metadataparser.hpp"

using namespace ytdlp;
using Kind = MetadataParserPP::ActionKind;

int main() {
    // ---- format_to_regex (verbatim from the Python test) ----
    CHECK_EQ(MetadataParserPP::format_to_regex("%(title)s - %(artist)s"),
             "(?P<title>.+)\\ \\-\\ (?P<artist>.+)");
    CHECK_EQ(MetadataParserPP::format_to_regex("(?P<x>.+)"), "(?P<x>.+)");
    CHECK_EQ(MetadataParserPP::format_to_regex("text (?P<x>.+)"), "text (?P<x>.+)");
    CHECK_EQ(MetadataParserPP::format_to_regex("x"), "(?s)(?P<x>.+)");
    CHECK_EQ(MetadataParserPP::format_to_regex("Field_Name1"), "(?s)(?P<Field_Name1>.+)");
    CHECK_EQ(MetadataParserPP::format_to_regex("\xc3\xa9"), "(?s)(?P<\xc3\xa9>.+)");
    CHECK_EQ(MetadataParserPP::format_to_regex("invalid "), "invalid ");

    // ---- field_to_template (verbatim) ----
    CHECK_EQ(MetadataParserPP::field_to_template("title"), "%(title)s");
    CHECK_EQ(MetadataParserPP::field_to_template("1"), "1");
    CHECK_EQ(MetadataParserPP::field_to_template("foo bar"), "foo bar");
    CHECK_EQ(MetadataParserPP::field_to_template(" literal"), " literal");

    // ---- to_action (verbatim) ----
    {
        auto [in, out] = MetadataFromFieldPP::to_action(
            "%(title)s \\: %(artist)s:%(title)s : %(artist)s");
        CHECK_EQ(in, "%(title)s : %(artist)s");
        CHECK_EQ(out, "%(title)s : %(artist)s");
        CHECK_THROWS(MetadataFromFieldPP::to_action("no-colon-here"));
        CHECK_THROWS(MetadataFromFieldPP::to_action("a:"));
    }

    // ---- validate_action ----
    MetadataParserPP::validate_action(Kind::Interpret, {"title", "%(title)s - %(artist)s"});
    MetadataParserPP::validate_action(Kind::Replace, {"title", "a", "b"});
    CHECK_THROWS(MetadataParserPP::validate_action(Kind::Replace, {"title", "a"}));
    CHECK_THROWS(MetadataParserPP::validate_action(Kind::Interpret, {"title", "(?<!x)a"}));

    // ---- PyRegex basics ----
    {
        PyRegex re("(?P<x>.+) - (?P<y>.+)");
        std::map<std::string, std::string> g;
        CHECK(re.search("hello - world", g));
        CHECK_EQ(g["x"], "hello");
        CHECK_EQ(g["y"], "world");
        auto [s, n] = PyRegex("l+").subn("L", "hello");
        CHECK_EQ(s, "heLo");
        CHECK_EQ(n, 1);
        auto [s2, n2] = PyRegex(R"((\w+)@(\w+))").subn(R"(\2@\1)", "a@b c@d");
        CHECK_EQ(s2, "b@a d@c");
        CHECK_EQ(n2, 2);
        auto [s3, n3] = PyRegex(R"((?P<w>\w+))").subn(R"(\g<w>!)", "hi");
        CHECK_EQ(s3, "hi!");
        CHECK_EQ(n3, 1);
        // (?s) makes . match newlines.
        std::map<std::string, std::string> g2;
        CHECK(PyRegex("(?s)(?P<x>.+)").search("a\nb", g2));
        CHECK_EQ(g2["x"], "a\nb");
        CHECK_THROWS(PyRegex("(?<!x)a"));
    }

    // ---- INTERPRET via run: '%(title)s - %(artist)s' ----
    {
        PpYdl ydl;
        MetadataParserPP pp(&ydl, {{Kind::Interpret, {"title", "%(title)s - %(artist)s"}}});
        Value info = Value::object({{"title", Value("My Song - The Artist")}});
        auto [files, out] = pp.run_wrapped(std::move(info));
        CHECK_EQ(out.get_string("title"), "My Song");
        CHECK_EQ(out.get_string("artist"), "The Artist");
    }
    {
        // Single field name: whole title is parsed as that field.
        PpYdl ydl;
        MetadataFromFieldPP pp(&ydl, {"title:artist"});
        Value info = Value::object({{"title", Value("The Artist")}});
        auto [files, out] = pp.run_wrapped(std::move(info));
        CHECK_EQ(out.get_string("artist"), "The Artist");
    }
    {
        // No match: info unchanged, message on screen.
        PpYdl ydl;
        std::vector<std::string> screens;
        ydl.to_screen = [&](const std::string& m) { screens.push_back(m); };
        MetadataParserPP pp(&ydl, {{Kind::Interpret, {"title", "%(title)s - %(artist)s"}}});
        Value info = Value::object({{"title", Value("NoSeparatorHere")}});
        auto [files, out] = pp.run_wrapped(std::move(info));
        CHECK(out.find("artist") == nullptr);
        CHECK(!screens.empty());
    }
    {
        // evaluate_outtmpl via PpYdl (template with two fields).
        PpYdl ydl;
        ydl.evaluate_outtmpl = [](const std::string& tmpl, const Value& info) {
            (void)tmpl;
            return info.get_string("title") + " | " + info.get_string("album");
        };
        MetadataParserPP pp(&ydl, {{Kind::Interpret, {"title", "%(title)s | %(album)s"}}});
        Value info = Value::object({
            {"title", Value("Song")}, {"album", Value("Record")},
        });
        auto [files, out] = pp.run_wrapped(std::move(info));
        CHECK_EQ(out.get_string("title"), "Song");
        CHECK_EQ(out.get_string("album"), "Record");
    }

    // ---- REPLACE via run ----
    {
        PpYdl ydl;
        MetadataParserPP pp(&ydl, {{Kind::Replace, {"title", "World", "There"}}});
        Value info = Value::object({{"title", Value("Hello World World")}});
        auto [files, out] = pp.run_wrapped(std::move(info));
        CHECK_EQ(out.get_string("title"), "Hello There There");
    }
    {
        // Missing field: no-op. Non-string field: warning, no-op.
        PpYdl ydl;
        std::vector<std::string> warns;
        ydl.report_warning = [&](const std::string& m) { warns.push_back(m); };
        MetadataParserPP pp(&ydl, {{Kind::Replace, {"view_count", "1", "2"}}});
        Value info = Value::object({{"view_count", Value(123)}});
        auto [files, out] = pp.run_wrapped(std::move(info));
        CHECK_EQ(out.get_number("view_count"), 123);
        CHECK_EQ(warns.size(), 1u);
        MetadataParserPP pp2(&ydl, {{Kind::Replace, {"missing", "1", "2"}}});
        auto [f2, out2] = pp2.run_wrapped(Value::object({}));
        CHECK(out2.find("missing") == nullptr);
    }
    {
        // Regex search with backreference in replacement.
        PpYdl ydl;
        MetadataParserPP pp(&ydl, {{Kind::Replace, {"title", R"((\d+))", R"([\1])"}}});
        Value info = Value::object({{"title", Value("track 42 end")}});
        auto [files, out] = pp.run_wrapped(std::move(info));
        CHECK_EQ(out.get_string("title"), "track [42] end");
    }

    return test_finish("metadataparser");
}
