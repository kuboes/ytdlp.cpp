// Tests for utils_html (yt_dlp/utils/_utils.py HTML helpers), translated
// from test/test_utils.py.
#include "test_common.hpp"
#include "utils_html.hpp"

using namespace ytdlp;

static Value obj(std::initializer_list<std::pair<std::string, Value>> items) {
    return Value::object(items);
}
static std::string s(const Value& v) { return v.is_string() ? v.as_string() : std::string("<null>"); }

static void test_unescape_html() {
    CHECK_EQ(unescape_html("%20;"), "%20;");
    CHECK_EQ(unescape_html("&#x2F;"), "/");
    CHECK_EQ(unescape_html("&#47;"), "/");
    CHECK_EQ(unescape_html("&eacute;"), "\xc3\xa9");
    CHECK_EQ(unescape_html("&#2013266066;"), "&#2013266066;");
    CHECK_EQ(unescape_html("&a&quot;"), "&a\"");
    CHECK_EQ(unescape_html("&period;&apos;"), ".'");
}

static void test_fix_xml_ampersands() {
    CHECK_EQ(fix_xml_ampersands("\"&x=y&z=a"), "\"&amp;x=y&amp;z=a");
    CHECK_EQ(fix_xml_ampersands("\"&amp;x=y&wrong;&z=a"), "\"&amp;x=y&amp;wrong;&amp;z=a");
    CHECK_EQ(fix_xml_ampersands("&amp;&apos;&gt;&lt;&quot;"), "&amp;&apos;&gt;&lt;&quot;");
    CHECK_EQ(fix_xml_ampersands("&#1234;&#x1abC;"), "&#1234;&#x1abC;");
    CHECK_EQ(fix_xml_ampersands("&#128512;&#x1F600;"), "&#128512;&#x1F600;");
    CHECK_EQ(fix_xml_ampersands("&#;&#x;"), "&amp;#;&amp;#x;");
    CHECK_EQ(fix_xml_ampersands("&#&#"), "&amp;#&amp;#");
}

static void test_extract_attributes() {
    CHECK_EQ(extract_attributes("<e x=\"y\">"), obj({{"x", Value("y")}}));
    CHECK_EQ(extract_attributes("<e x='y'>"), obj({{"x", Value("y")}}));
    CHECK_EQ(extract_attributes("<e x=y>"), obj({{"x", Value("y")}}));
    CHECK_EQ(extract_attributes("<e x=\"a 'b' c\">"), obj({{"x", Value("a 'b' c")}}));
    CHECK_EQ(extract_attributes("<e x='a \"b\" c'>"), obj({{"x", Value("a \"b\" c")}}));
    CHECK_EQ(extract_attributes("<e x=\"&#121;\">"), obj({{"x", Value("y")}}));
    CHECK_EQ(extract_attributes("<e x=\"&#x79;\">"), obj({{"x", Value("y")}}));
    CHECK_EQ(extract_attributes("<e x=\"&amp;\">"), obj({{"x", Value("&")}}));
    CHECK_EQ(extract_attributes("<e x=\"&quot;\">"), obj({{"x", Value("\"")}}));
    CHECK_EQ(extract_attributes("<e x=\"&pound;\">"), obj({{"x", Value("\xc2\xa3")}}));
    CHECK_EQ(extract_attributes("<e x=\"&lambda;\">"), obj({{"x", Value("\xce\xbb")}}));
    CHECK_EQ(extract_attributes("<e x=\"&foo\">"), obj({{"x", Value("&foo")}}));
    CHECK_EQ(extract_attributes("<e x=\"'\">"), obj({{"x", Value("'")}}));
    CHECK_EQ(extract_attributes("<e x='\"'>"), obj({{"x", Value("\"")}}));
    CHECK_EQ(extract_attributes("<e x >"), obj({{"x", Value()}}));
    CHECK_EQ(extract_attributes("<e x=y a>"), obj({{"x", Value("y")}, {"a", Value()}}));
    CHECK_EQ(extract_attributes("<e x= y>"), obj({{"x", Value("y")}}));
    CHECK_EQ(extract_attributes("<e x=1 y=2 x=3>"), obj({{"x", Value("3")}, {"y", Value("2")}}));
    CHECK_EQ(extract_attributes("<e \nx=\ny\n>"), obj({{"x", Value("y")}}));
    CHECK_EQ(extract_attributes("<e \nx=\n\"y\"\n>"), obj({{"x", Value("y")}}));
    CHECK_EQ(extract_attributes("<e \nx=\n'y'\n>"), obj({{"x", Value("y")}}));
    CHECK_EQ(extract_attributes("<e \nx=\"\ny\n\">"), obj({{"x", Value("\ny\n")}}));
    CHECK_EQ(extract_attributes("<e CAPS=x>"), obj({{"caps", Value("x")}}));
    CHECK_EQ(extract_attributes("<e x=1 X=2>"), obj({{"x", Value("2")}}));
    CHECK_EQ(extract_attributes("<e X=1 x=2>"), obj({{"x", Value("2")}}));
    CHECK_EQ(extract_attributes("<e _:funny-name1=1>"), obj({{"_:funny-name1", Value("1")}}));
    CHECK_EQ(extract_attributes("<e x=\"F\xc3\xa4ilte \xe4\xb8\x96\xe7\x95\x8c \xf0\x9f\x98\x80\">"),
             obj({{"x", Value("F\xc3\xa4ilte \xe4\xb8\x96\xe7\x95\x8c \xf0\x9f\x98\x80")}}));
    CHECK_EQ(extract_attributes("<e x=\"d\xc3\xa9" "compose&#769;\">"),
             obj({{"x", Value("d\xc3\xa9" "compose\xcc\x81")}}));
    CHECK_EQ(extract_attributes("<e x=\"Smile &#128512;!\">"),
             obj({{"x", Value("Smile \xf0\x9f\x98\x80!")}}));
    CHECK_EQ(extract_attributes("<mal\"formed/>"), obj({}));
    // Extra scanner checks grounded in CPython's HTMLParser.
    CHECK_EQ(extract_attributes("<e / >"), obj({}));
    CHECK_EQ(extract_attributes("<e/x=1>"), obj({{"x", Value("1")}}));
    CHECK_EQ(extract_attributes("<e x=1/y=2>"), obj({{"x", Value("1/y=2")}}));
    CHECK_EQ(extract_attributes("<e x=\"a>b\">"), obj({{"x", Value("a>b")}}));
}

static void test_clean_html() {
    CHECK_EQ(clean_html(std::string("a:\nb")), std::string("a: b"));
    CHECK_EQ(clean_html(std::string("a:\n   \"b\"")), std::string("a: \"b\""));
    CHECK_EQ(clean_html(std::string("a<br>\xc2\xa0" "b")), std::string("a\nb"));
    CHECK(!clean_html(std::nullopt).has_value());
}

static void test_get_elements() {
    const std::string by_class = "\n        <span class=\"foo bar\">nice</span>\n    ";
    CHECK_EQ(get_element_by_class("foo", by_class).value_or(""), "nice");
    CHECK(!get_element_by_class("no-such-class", by_class).has_value());
    CHECK_EQ(get_element_html_by_class("foo", by_class).value_or(""), "<span class=\"foo bar\">nice</span>");
    CHECK(!get_element_by_class("no-such-class", by_class).has_value());

    CHECK_EQ(get_element_by_attribute("class", "foo bar", by_class).value_or(""), "nice");
    CHECK(!get_element_by_attribute("class", "foo", by_class).has_value());
    CHECK(!get_element_by_attribute("class", "no-such-foo", by_class).has_value());
    const std::string by_attr = "\n        <div itemprop=\"author\" itemscope>foo</div>\n    ";
    CHECK_EQ(get_element_by_attribute("itemprop", "author", by_attr).value_or(""), "foo");
    CHECK_EQ(get_element_html_by_attribute("class", "foo bar", by_class).value_or(""),
             "<span class=\"foo bar\">nice</span>");
    CHECK(!get_element_html_by_attribute("class", "foo", by_class).has_value());
    CHECK_EQ(get_element_html_by_attribute("itemprop", "author", by_attr).value_or(""),
             "<div itemprop=\"author\" itemscope>foo</div>");

    const std::string multi = "\n        <span class=\"foo bar\">nice</span><span class=\"foo bar\">also nice</span>\n    ";
    CHECK_EQ(get_elements_by_class("foo", multi), (std::vector<std::string>{"nice", "also nice"}));
    CHECK(get_elements_by_class("no-such-class", multi).empty());
    CHECK_EQ(get_elements_html_by_class("foo", multi),
             (std::vector<std::string>{"<span class=\"foo bar\">nice</span>",
                                       "<span class=\"foo bar\">also nice</span>"}));
    CHECK_EQ(get_elements_by_attribute("class", "foo bar", multi),
             (std::vector<std::string>{"nice", "also nice"}));
    CHECK(get_elements_by_attribute("class", "foo", multi).empty());
    CHECK_EQ(get_elements_html_by_attribute("class", "foo bar", multi),
             (std::vector<std::string>{"<span class=\"foo bar\">nice</span>",
                                       "<span class=\"foo bar\">also nice</span>"}));

    auto pairs = get_elements_text_and_html_by_attribute("class", "foo bar", multi);
    CHECK_EQ(pairs.size(), (size_t)2);
    CHECK_EQ(pairs[0].first, "nice");
    CHECK_EQ(pairs[0].second, "<span class=\"foo bar\">nice</span>");
    CHECK_EQ(pairs[1].first, "also nice");
    CHECK(get_elements_text_and_html_by_attribute("class", "foo", multi).empty());
    auto tag_a = get_elements_text_and_html_by_attribute(
        "class", "foo", "<a class=\"foo\">nice</a><span class=\"foo\">nice</span>", "a");
    CHECK_EQ(tag_a.size(), (size_t)1);
    CHECK_EQ(tag_a[0].first, "nice");
    CHECK_EQ(tag_a[0].second, "<a class=\"foo\">nice</a>");
}

static void test_get_element_by_tag() {
    const std::string html =
        "\n    random text lorem ipsum</p>\n"
        "    <div>\n"
        "        this should be returned\n"
        "        <span>this should also be returned</span>\n"
        "        <div>\n"
        "            this should also be returned\n"
        "        </div>\n"
        "        closing tag above should not trick, so this should also be returned\n"
        "    </div>\n"
        "    but this text should not be returned\n    ";
    std::string stripped = html.substr(5, html.size() - 10); // strip() equivalent for this input
    std::string outer_html = stripped.substr(32, 276 - 32);
    std::string outer_text = outer_html.substr(5, outer_html.size() - 5 - 6);
    std::string span_html = stripped.substr(78, 119 - 78);
    std::string span_text = span_html.substr(6, span_html.size() - 6 - 7);
    auto div = get_element_text_and_html_by_tag("div", html);
    CHECK_EQ(div.first, outer_text);
    CHECK_EQ(div.second, outer_html);
    auto span = get_element_text_and_html_by_tag("span", html);
    CHECK_EQ(span.first, span_text);
    CHECK_EQ(span.second, span_html);
    CHECK_THROWS(get_element_text_and_html_by_tag("article", html));
    // Nested same-tag elements do not end the outer element early.
    auto nested = get_element_text_and_html_by_tag("div", "<div><div>inner</div>tail</div>after");
    CHECK_EQ(nested.first, "<div>inner</div>tail");
    CHECK_EQ(nested.second, "<div><div>inner</div>tail</div>");
}

int main() {
    test_unescape_html();
    test_fix_xml_ampersands();
    test_extract_attributes();
    test_clean_html();
    test_get_elements();
    test_get_element_by_tag();
    return test_finish("utils_html");
}
