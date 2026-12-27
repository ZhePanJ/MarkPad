#include "test_util.h"

#include <filesystem>
#include <fstream>
#include <string>
#include <unistd.h>

#include "reader/preview_document.h"
#include "reader/preview_style.h"

using markpad::BuildPreviewDocument;
using markpad::kPreviewCsp;
using markpad::kPreviewScript;
using markpad::kPreviewStyle;

namespace {

bool Contains(const std::string& haystack, const std::string& needle)
{
    return haystack.find(needle) != std::string::npos;
}

size_t CountOccurrences(const std::string& haystack, const std::string& needle)
{
    size_t count = 0;
    size_t pos = 0;
    while ((pos = haystack.find(needle, pos)) != std::string::npos) {
        ++count;
        pos += needle.size();
    }
    return count;
}

class TempDir {
public:
    TempDir()
    {
        path_ = std::filesystem::temp_directory_path() /
                ("markpad_preview_test_" + std::to_string(static_cast<long>(::getpid())));
        std::error_code error;
        std::filesystem::remove_all(path_, error);
        std::filesystem::create_directories(path_);
    }

    ~TempDir()
    {
        std::error_code error;
        std::filesystem::remove_all(path_, error);
    }

    TempDir(const TempDir&) = delete;
    TempDir& operator=(const TempDir&) = delete;

    const std::filesystem::path& path() const { return path_; }

    std::string WriteFile(const std::string& relativePath, const std::string& content) const
    {
        const std::filesystem::path filePath = path_ / std::filesystem::u8path(relativePath);
        std::filesystem::create_directories(filePath.parent_path());
        std::ofstream out(filePath, std::ios::binary);
        out.write(content.data(), static_cast<std::streamsize>(content.size()));
        out.close();
        return filePath.string();
    }

private:
    std::filesystem::path path_;
};

void TestDocumentStructure()
{
    const std::string body = "<h1 id=\"hello\">Hello</h1>\n<p>World</p>\n";
    const std::string document = BuildPreviewDocument(body, "Demo Doc", "");

    CHECK(Contains(document, "<!DOCTYPE html>"));
    CHECK(Contains(document, "<meta charset=\"utf-8\">"));
    CHECK(Contains(document, kPreviewCsp));
    CHECK(Contains(document, "<title>Demo Doc</title>"));
    CHECK(Contains(document, "<style>"));
    CHECK(Contains(document, kPreviewStyle));
    CHECK(Contains(document, "<script>"));
    CHECK(Contains(document, kPreviewScript));
    CHECK(Contains(document, body));

    const size_t bodyPos = document.find("<body>");
    const size_t scriptPos = document.find("<script>");
    const size_t headingPos = document.find("<h1 id=\"hello\">");
    CHECK(bodyPos != std::string::npos);
    CHECK(scriptPos != std::string::npos);
    CHECK(headingPos != std::string::npos);
    CHECK(bodyPos < headingPos);
    CHECK(headingPos < scriptPos);

    CHECK(Contains(document, "default-src 'none'"));
    CHECK(Contains(document, "img-src file: data: http: https:"));
    CHECK(Contains(document, "style-src 'unsafe-inline'"));
    CHECK(Contains(document, "script-src 'unsafe-inline' 'unsafe-eval'"));
    CHECK(Contains(document, "markpadScrollToHeading"));
}

void TestTitleEscaping()
{
    const std::string document =
        BuildPreviewDocument("<p>x</p>", "<script>alert(\"hi\") & 'x'</script>", "");
    CHECK(Contains(document, "<title>&lt;script&gt;alert(&quot;hi&quot;) &amp; 'x'&lt;/script&gt;"
                             "</title>"));
    CHECK(!Contains(document, "<title><script>"));
}

void TestRelativeImageInlining()
{
    TempDir dir;
    const std::string documentPath = dir.WriteFile("docs/note.md", "# Note\n");
    dir.WriteFile("docs/pic.png", "PNG");             // base64: UE5H
    dir.WriteFile("docs/sub/photo.JPEG", "PN");       // base64: UE4=
    dir.WriteFile("docs/diagram.svg", "P");           // base64: UA==
    dir.WriteFile("docs/my pic.gif", "hello");        // base64: aGVsbG8=
    dir.WriteFile("docs/amp&pic.webp", "PNG");        // base64: UE5H

    const std::string body =
        "<p><img src=\"pic.png\" alt=\"Pic\"></p>\n"
        "<p><img src=\"sub/photo.JPEG\" alt=\"Photo\"></p>\n"
        "<p><img src=\"diagram.svg\" alt=\"Svg\"></p>\n"
        "<p><img src=\"my%20pic.gif\" alt=\"Gif\"></p>\n"
        "<p><img src=\"amp&amp;pic.webp\" alt=\"Amp\"></p>\n"
        "<p><img src=\"sub/../pic.png?raw=1#frag\" alt=\"Query\"></p>\n";
    const std::string document = BuildPreviewDocument(body, "Note", documentPath);

    CHECK(Contains(document, "<img src=\"data:image/png;base64,UE5H\" alt=\"Pic\">"));
    CHECK(Contains(document, "<img src=\"data:image/jpeg;base64,UE4=\" alt=\"Photo\">"));
    CHECK(Contains(document, "<img src=\"data:image/svg+xml;base64,UA==\" alt=\"Svg\">"));
    CHECK(Contains(document, "<img src=\"data:image/gif;base64,aGVsbG8=\" alt=\"Gif\">"));
    CHECK(Contains(document, "<img src=\"data:image/webp;base64,UE5H\" alt=\"Amp\">"));
    CHECK_EQ(CountOccurrences(document, "data:image/png;base64,UE5H"), static_cast<size_t>(2));

    CHECK(!Contains(document, "src=\"pic.png\""));
    CHECK(!Contains(document, "src=\"sub/photo.JPEG\""));
    CHECK(!Contains(document, "src=\"diagram.svg\""));
    CHECK(!Contains(document, "src=\"my%20pic.gif\""));
    CHECK(!Contains(document, "src=\"amp&amp;pic.webp\""));
}

void TestMissingImageKeepsSrc()
{
    TempDir dir;
    const std::string documentPath = dir.WriteFile("note.md", "");
    const std::string body = "<p><img src=\"missing.png\" alt=\"Missing\"></p>";
    const std::string document = BuildPreviewDocument(body, "Note", documentPath);
    CHECK(Contains(document, "<img src=\"missing.png\" alt=\"Missing\">"));
    CHECK(!Contains(document, "data:image"));
}

void TestExternalImagesNotInlined()
{
    TempDir dir;
    const std::string documentPath = dir.WriteFile("note.md", "");
    const std::string body =
        "<p><img src=\"http://example.com/a.png\" alt=\"Http\"></p>\n"
        "<p><img src=\"https://example.com/b.png\" alt=\"Https\"></p>\n"
        "<p><img src=\"data:image/png;base64,AAAA\" alt=\"Data\"></p>\n"
        "<p><img src=\"//cdn.example.com/c.png\" alt=\"Proto\"></p>\n"
        "<p><img src=\"file:///tmp/d.png\" alt=\"File\"></p>\n";
    const std::string document = BuildPreviewDocument(body, "Note", documentPath);
    CHECK(Contains(document, "src=\"http://example.com/a.png\""));
    CHECK(Contains(document, "src=\"https://example.com/b.png\""));
    CHECK(Contains(document, "src=\"data:image/png;base64,AAAA\""));
    CHECK(Contains(document, "src=\"//cdn.example.com/c.png\""));
    CHECK(Contains(document, "src=\"file:///tmp/d.png\""));
    CHECK(!Contains(document, "data:image/png;base64,UE5H"));
}

void TestEmptyDocumentPathAndEmptyBody()
{
    TempDir dir;
    dir.WriteFile("note.md", "");
    dir.WriteFile("pic.png", "PNG");

    const std::string body = "<p><img src=\"pic.png\" alt=\"Pic\"></p>";
    const std::string document = BuildPreviewDocument(body, "Note", "");
    CHECK(Contains(document, body));
    CHECK(!Contains(document, "data:image"));

    const std::string empty = BuildPreviewDocument("", "", "");
    CHECK(Contains(empty, "<meta charset=\"utf-8\">"));
    CHECK(Contains(empty, "<title></title>"));
    CHECK(Contains(empty, "</html>"));
}

void TestSingleQuotedAndUnquotedSrc()
{
    TempDir dir;
    const std::string documentPath = dir.WriteFile("note.md", "");
    dir.WriteFile("a.png", "PNG");

    const std::string singleQuoted =
        BuildPreviewDocument("<img src='a.png' alt='A'>", "Note", documentPath);
    CHECK(Contains(singleQuoted, "<img src=\"data:image/png;base64,UE5H\" alt='A'>"));

    const std::string unquoted =
        BuildPreviewDocument("<img src=a.png alt=A>", "Note", documentPath);
    CHECK(Contains(unquoted, "<img src=\"data:image/png;base64,UE5H\" alt=A>"));
}

void TestImageTagInsideTextOrCodeUntouched()
{
    TempDir dir;
    const std::string documentPath = dir.WriteFile("note.md", "");
    dir.WriteFile("a.png", "PNG");

    // 代码块中 raw HTML 已被转义为 &lt;img，不应被当成标签改写。
    const std::string body = "<pre><code>&lt;img src=\"a.png\"&gt;</code></pre>\n"
                             "<p><img src=\"a.png\" alt=\"A\"></p>";
    const std::string document = BuildPreviewDocument(body, "Note", documentPath);
    CHECK(Contains(document, "&lt;img src=&quot;a.png&quot;&gt;") ||
          Contains(document, "&lt;img src=\"a.png\"&gt;"));
    CHECK(Contains(document, "<img src=\"data:image/png;base64,UE5H\" alt=\"A\">"));
}

}  // namespace

int main()
{
    TestDocumentStructure();
    TestTitleEscaping();
    TestRelativeImageInlining();
    TestMissingImageKeepsSrc();
    TestExternalImagesNotInlined();
    TestEmptyDocumentPathAndEmptyBody();
    TestSingleQuotedAndUnquotedSrc();
    TestImageTagInsideTextOrCodeUntouched();
    return TEST_MAIN_RESULT();
}
