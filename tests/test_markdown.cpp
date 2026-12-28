#include "test_util.h"

#include <string>
#include <vector>

#include "core/inline.h"
#include "core/markdown.h"

using markpad::Heading;
using markpad::InlinePlainText;
using markpad::RenderInline;
using markpad::RenderMarkdown;
using markpad::RenderResult;
using markpad::Slugify;

namespace {

std::string Render(const std::string& md)
{
    return RenderMarkdown(md).html;
}

void CheckOutline(const std::vector<Heading>& outline, size_t index, int level,
                  const std::string& text, const std::string& id)
{
    if (index >= outline.size()) {
        CHECK_EQ(outline.size() > index, true);
        return;
    }
    CHECK_EQ(outline[index].level, level);
    CHECK_EQ(outline[index].text, text);
    CHECK_EQ(outline[index].id, id);
}

void TestEmptyInput()
{
    RenderResult empty = RenderMarkdown("");
    CHECK_EQ(empty.html, std::string(""));
    CHECK_EQ(empty.outline.size(), static_cast<size_t>(0));

    RenderResult blank = RenderMarkdown("\n\n \t \n\n");
    CHECK_EQ(blank.html, std::string(""));
    CHECK_EQ(blank.outline.size(), static_cast<size_t>(0));
}

void TestSlugify()
{
    CHECK_EQ(Slugify("Hello, World!"), std::string("hello-world"));
    CHECK_EQ(Slugify("A - B"), std::string("a-b"));
    CHECK_EQ(Slugify("快速 开始"), std::string("快速-开始"));
    CHECK_EQ(Slugify("a_b"), std::string("a_b"));
    CHECK_EQ(Slugify("  ---  "), std::string("section"));
    CHECK_EQ(Slugify(""), std::string("section"));
    CHECK_EQ(Slugify("C#"), std::string("c"));
}

void TestHeadingsAndOutline()
{
    RenderResult result = RenderMarkdown(
        "# Hello World\n"
        "## 快速开始\n"
        "## Hello World\n"
        "### Sub *em* `code`\n");
    std::string expected =
        "<h1 id=\"hello-world\">Hello World</h1>\n"
        "<h2 id=\"快速开始\">快速开始</h2>\n"
        "<h2 id=\"hello-world-1\">Hello World</h2>\n"
        "<h3 id=\"sub-em-code\">Sub <em>em</em> <code>code</code></h3>\n";
    CHECK_EQ(result.html, expected);
    CHECK_EQ(result.outline.size(), static_cast<size_t>(4));
    CheckOutline(result.outline, 0, 1, "Hello World", "hello-world");
    CheckOutline(result.outline, 1, 2, "快速开始", "快速开始");
    CheckOutline(result.outline, 2, 2, "Hello World", "hello-world-1");
    CheckOutline(result.outline, 3, 3, "Sub em code", "sub-em-code");
    CHECK_EQ(result.outline[0].line, 0);
    CHECK_EQ(result.outline[1].line, 1);
    CHECK_EQ(result.outline[2].line, 2);
    CHECK_EQ(result.outline[3].line, 3);

    CHECK_EQ(Render("## Title ##"), std::string("<h2 id=\"title\">Title</h2>\n"));
    CHECK_EQ(Render("# C#"), std::string("<h1 id=\"c\">C#</h1>\n"));
    CHECK_EQ(Render("## ##"), std::string("<h2 id=\"section\"></h2>\n"));

    RenderResult emptyHeadings = RenderMarkdown("# \n## \n");
    CHECK_EQ(emptyHeadings.outline.size(), static_cast<size_t>(2));
    CheckOutline(emptyHeadings.outline, 0, 1, "", "section");
    CheckOutline(emptyHeadings.outline, 1, 2, "", "section-1");

    RenderResult collisions = RenderMarkdown("# foo\n# foo-1\n# foo\n");
    CHECK_EQ(collisions.outline.size(), static_cast<size_t>(3));
    CheckOutline(collisions.outline, 0, 1, "foo", "foo");
    CheckOutline(collisions.outline, 1, 1, "foo-1", "foo-1");
    CheckOutline(collisions.outline, 2, 1, "foo", "foo-2");

    CHECK_EQ(Render("#not a heading"), std::string("<p>#not a heading</p>\n"));
}

void TestHeadingSourceLines()
{
    RenderResult result = RenderMarkdown(
        "intro\n"
        "\n"
        "# Top\n"
        "text\n"
        "> ## Quoted\n"
        "> body\n"
        "\n"
        "- item\n"
        "  ### Nested\n"
        "# Top\n");
    CHECK_EQ(result.outline.size(), static_cast<size_t>(4));
    CheckOutline(result.outline, 0, 1, "Top", "top");
    CHECK_EQ(result.outline[0].line, 2);
    CheckOutline(result.outline, 1, 2, "Quoted", "quoted");
    CHECK_EQ(result.outline[1].line, 4);
    CheckOutline(result.outline, 2, 3, "Nested", "nested");
    CHECK_EQ(result.outline[2].line, 8);
    CheckOutline(result.outline, 3, 1, "Top", "top-1");
    CHECK_EQ(result.outline[3].line, 9);
}

void TestParagraphsAndBreaks()
{
    CHECK_EQ(Render("line one\nline two\n\nline three"),
             std::string("<p>line one\nline two</p>\n<p>line three</p>\n"));

    CHECK_EQ(Render("line one  \nline two\\\nline three"),
             std::string("<p>line one<br>\nline two<br>\nline three</p>\n"));
}

void TestFencedCode()
{
    CHECK_EQ(Render("```cpp\nint main() { return a < b && c > d; }\n```\n"),
             std::string("<pre><code class=\"language-cpp\">int main() { return a &lt; b "
                         "&amp;&amp; c &gt; d; }\n</code></pre>\n"));
    CHECK_EQ(Render("```\nhello\n```"),
             std::string("<pre><code>hello\n</code></pre>\n"));
    CHECK_EQ(Render("~~~js\nlet x = 1;\n~~~"),
             std::string("<pre><code class=\"language-js\">let x = 1;\n</code></pre>\n"));
    CHECK_EQ(Render("```\nabc"),
             std::string("<pre><code>abc\n</code></pre>\n"));
    CHECK_EQ(Render("```\n# not heading\n```"),
             std::string("<pre><code># not heading\n</code></pre>\n"));
}

void TestBlockQuote()
{
    CHECK_EQ(Render("> quote **bold**\n> line2\n"),
             std::string("<blockquote>\n<p>quote <strong>bold</strong>\nline2</p>\n"
                         "</blockquote>\n"));
    CHECK_EQ(Render("> outer\n> > inner\n"),
             std::string("<blockquote>\n<p>outer</p>\n<blockquote>\n<p>inner</p>\n"
                         "</blockquote>\n</blockquote>\n"));
}

void TestHorizontalRule()
{
    CHECK_EQ(Render("---\n\n***\n\n___"), std::string("<hr>\n<hr>\n<hr>\n"));
    CHECK_EQ(Render("- - -"), std::string("<hr>\n"));
    CHECK_EQ(Render("a\n---"), std::string("<p>a</p>\n<hr>\n"));
}

void TestLists()
{
    CHECK_EQ(Render("- a\n- b"), std::string("<ul>\n<li>a</li>\n<li>b</li>\n</ul>\n"));
    CHECK_EQ(Render("1. one\n2. two"),
             std::string("<ol>\n<li>one</li>\n<li>two</li>\n</ol>\n"));
    CHECK_EQ(Render("- a\n  - b\n  - c\n- d"),
             std::string("<ul>\n<li>a\n<ul>\n<li>b</li>\n<li>c</li>\n</ul></li>\n"
                         "<li>d</li>\n</ul>\n"));
    CHECK_EQ(Render("- a\n\n- b"), std::string("<ul>\n<li>a</li>\n<li>b</li>\n</ul>\n"));
    CHECK_EQ(Render("- a\n\nParagraph"),
             std::string("<ul>\n<li>a</li>\n</ul>\n<p>Paragraph</p>\n"));
}

void TestTaskLists()
{
    CHECK_EQ(Render("- [ ] todo\n- [x] done\n- [X] also"),
             std::string("<ul>\n"
                         "<li class=\"task-list-item\"><input type=\"checkbox\" disabled> todo</li>\n"
                         "<li class=\"task-list-item\"><input type=\"checkbox\" disabled checked> done</li>\n"
                         "<li class=\"task-list-item\"><input type=\"checkbox\" disabled checked> also</li>\n"
                         "</ul>\n"));
}

void TestTables()
{
    std::string md =
        "| Name | Value | Note |\n"
        "| :--- | :---: | ---: |\n"
        "| a | **1** | x |\n"
        "| b | 2 | y |\n";
    std::string expected =
        "<table>\n"
        "<thead>\n"
        "<tr><th style=\"text-align:left\">Name</th><th style=\"text-align:center\">Value</th>"
        "<th style=\"text-align:right\">Note</th></tr>\n"
        "</thead>\n"
        "<tbody>\n"
        "<tr><td style=\"text-align:left\">a</td><td style=\"text-align:center\"><strong>1</strong>"
        "</td><td style=\"text-align:right\">x</td></tr>\n"
        "<tr><td style=\"text-align:left\">b</td><td style=\"text-align:center\">2</td>"
        "<td style=\"text-align:right\">y</td></tr>\n"
        "</tbody>\n"
        "</table>\n";
    CHECK_EQ(Render(md), expected);

    CHECK_EQ(Render("Col A | Col B\n--- | ---\n1 | 2\n"),
             std::string("<table>\n<thead>\n<tr><th>Col A</th><th>Col B</th></tr>\n"
                         "</thead>\n<tbody>\n<tr><td>1</td><td>2</td></tr>\n"
                         "</tbody>\n</table>\n"));

    CHECK_EQ(Render("a | b\n---\n"), std::string("<p>a | b</p>\n<hr>\n"));
}

void TestInline()
{
    CHECK_EQ(RenderInline("*em* _em2_ **strong** __strong2__ ~~del~~"),
             std::string("<em>em</em> <em>em2</em> <strong>strong</strong> "
                         "<strong>strong2</strong> <del>del</del>"));
    CHECK_EQ(RenderInline("**a *b* c**"),
             std::string("<strong>a <em>b</em> c</strong>"));
    CHECK_EQ(RenderInline("*a **b** c*"),
             std::string("<em>a <strong>b</strong> c</em>"));
    CHECK_EQ(RenderInline("***both***"),
             std::string("<strong><em>both</em></strong>"));
    CHECK_EQ(RenderInline("snake_case_name"), std::string("snake_case_name"));
    CHECK_EQ(RenderInline("`a < b` and `*x*`"),
             std::string("<code>a &lt; b</code> and <code>*x*</code>"));
    CHECK_EQ(RenderInline("5 < 6 & 7 > 3 \"q\""),
             std::string("5 &lt; 6 &amp; 7 &gt; 3 &quot;q&quot;"));
}

void TestLinksAndImages()
{
    CHECK_EQ(RenderInline("[text](https://example.com/a?b=1&c=2 \"Title\")"),
             std::string("<a href=\"https://example.com/a?b=1&amp;c=2\" title=\"Title\">text</a>"));
    CHECK_EQ(RenderInline("[rel](docs/a.md)"),
             std::string("<a href=\"docs/a.md\">rel</a>"));
    CHECK_EQ(RenderInline("[anchor](#sec)"),
             std::string("<a href=\"#sec\">anchor</a>"));
    CHECK_EQ(RenderInline("[mail](mailto:a@b.com)"),
             std::string("<a href=\"mailto:a@b.com\">mail</a>"));
    CHECK_EQ(RenderInline("[bad](javascript:alert(1))"), std::string("<a>bad</a>"));
    CHECK_EQ(RenderInline("[**x**](javascript:alert(1))"), std::string("<a><strong>x</strong></a>"));
    CHECK_EQ(RenderInline("[**bold**](https://x.test)"),
             std::string("<a href=\"https://x.test\"><strong>bold</strong></a>"));

    CHECK_EQ(RenderInline("![alt *x*](img/a.png)"),
             std::string("<img src=\"img/a.png\" alt=\"alt x\">"));
    CHECK_EQ(RenderInline("![remote](https://example.com/a.png \"t\")"),
             std::string("<img src=\"https://example.com/a.png\" alt=\"remote\" title=\"t\">"));
    CHECK_EQ(RenderInline("![d](data:image/png;base64,AAAA)"),
             std::string("<img src=\"data:image/png;base64,AAAA\" alt=\"d\">"));
    CHECK_EQ(RenderInline("![evil](javascript:alert(1))"), std::string("evil"));
}

void TestEscapesAndRawHtml()
{
    CHECK_EQ(RenderInline("\\*not em\\* and \\[x\\]"), std::string("*not em* and [x]"));
    CHECK_EQ(RenderInline("\\a"), std::string("\\a"));

    CHECK_EQ(Render("<script>alert(1)</script>"),
             std::string("<p>&lt;script&gt;alert(1)&lt;/script&gt;</p>\n"));
    CHECK_EQ(Render("<div>\nhi\n</div>"),
             std::string("<p>&lt;div&gt;\nhi\n&lt;/div&gt;</p>\n"));
    CHECK_EQ(Render("Inline <b>html</b>"), std::string("<p>Inline &lt;b&gt;html&lt;/b&gt;</p>\n"));
}

void TestPlainText()
{
    CHECK_EQ(InlinePlainText("**a** ~~b~~"), std::string("a b"));
    CHECK_EQ(InlinePlainText("A *b* `c` [d](https://x) ![e](f.png)"),
             std::string("A b c d e"));

    RenderResult result = RenderMarkdown("## A *b* `c` [d](https://x) ![e](f.png)\n");
    CHECK_EQ(result.html,
             std::string("<h2 id=\"a-b-c-d-e\">A <em>b</em> <code>c</code> "
                         "<a href=\"https://x\">d</a> <img src=\"f.png\" alt=\"e\"></h2>\n"));
    CHECK_EQ(result.outline.size(), static_cast<size_t>(1));
    CheckOutline(result.outline, 0, 2, "A b c d e", "a-b-c-d-e");
}

void TestMalformedInline()
{
    CHECK_EQ(RenderInline("**bold"), std::string("**bold"));
    CHECK_EQ(RenderInline("`unclosed"), std::string("`unclosed"));
    CHECK_EQ(RenderInline("* x *"), std::string("* x *"));
    CHECK_EQ(RenderInline("[](https://x.test)"), std::string("<a href=\"https://x.test\"></a>"));
    CHECK_EQ(RenderInline("[label]"), std::string("[label]"));
    CHECK_EQ(RenderInline("[]("), std::string("[]("));
}

}  // namespace

int main()
{
    TestEmptyInput();
    TestSlugify();
    TestHeadingsAndOutline();
    TestHeadingSourceLines();
    TestParagraphsAndBreaks();
    TestFencedCode();
    TestBlockQuote();
    TestHorizontalRule();
    TestLists();
    TestTaskLists();
    TestTables();
    TestInline();
    TestLinksAndImages();
    TestEscapesAndRawHtml();
    TestPlainText();
    TestMalformedInline();
    return TEST_MAIN_RESULT();
}
