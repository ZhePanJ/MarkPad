#include "test_util.h"

#include <string>
#include <vector>

#include "annotations/anchor.h"
#include "core/markdown.h"

using markpad::AnnotationAnchor;
using markpad::BlockSpan;
using markpad::BuildAnchor;
using markpad::CodePointCount;
using markpad::ContentFingerprint;
using markpad::FindEnclosingBlock;
using markpad::NormalizedLevenshteinSimilarity;
using markpad::NormalizeLf;
using markpad::ReanchorAnnotation;
using markpad::ReanchorResult;
using markpad::ReanchorStatus;
using markpad::RenderMarkdown;
using markpad::RenderResult;

namespace {

size_t FindOrFail(const std::string& text, const std::string& needle)
{
    const size_t pos = text.find(needle);
    CHECK(pos != std::string::npos);
    return pos == std::string::npos ? 0 : pos;
}

void CheckNear(double actual, double expected, double tolerance)
{
    const double diff = actual - expected;
    CHECK((diff < 0 ? -diff : diff) <= tolerance);
}

void TestNormalizationAndHash()
{
    CHECK_EQ(NormalizeLf("a\r\nb\rc"), std::string("a\nb\nc"));
    CHECK_EQ(ContentFingerprint("abc"), ContentFingerprint("abc"));
    CHECK(ContentFingerprint("abc") != ContentFingerprint("abd"));
    CHECK_EQ(CodePointCount("a这😀"), static_cast<size_t>(3));
}

void TestSimilarity()
{
    CheckNear(NormalizedLevenshteinSimilarity("", ""), 1.0, 1e-9);
    CheckNear(NormalizedLevenshteinSimilarity("需要复核", "需要复核"), 1.0, 1e-9);
    CheckNear(NormalizedLevenshteinSimilarity("这一节的", "这一节地"), 0.75, 1e-9);
    CheckNear(NormalizedLevenshteinSimilarity("需要复核", "需要重新复核"), 1.0 - 2.0 / 6.0, 1e-9);
    CheckNear(NormalizedLevenshteinSimilarity("abc", ""), 0.0, 1e-9);
}

void TestSourceRanges()
{
    const std::string md = "# Title\n\nParagraph text\n";
    const RenderResult plain = RenderMarkdown(md);
    CHECK_EQ(plain.html, std::string("<h1 id=\"title\">Title</h1>\n<p>Paragraph text</p>\n"));
    CHECK(!plain.blocks.empty());
    CHECK(plain.html.find("data-source-start") == std::string::npos);

    const RenderResult ranged = RenderMarkdown(md, true);
    CHECK(ranged.html.find("data-source-start=\"0\" data-source-end=\"7\"") != std::string::npos);
    CHECK(ranged.html.find("data-source-start=\"9\" data-source-end=\"23\"") != std::string::npos);
    CHECK(!ranged.blocks.empty());
    bool foundParagraph = false;
    for (const BlockSpan& block : ranged.blocks) {
        if (block.start == 9 && block.end == 23) {
            foundParagraph = true;
        }
    }
    CHECK(foundParagraph);
}

void TestBuildAnchor()
{
    const std::string content =
        "# 标题\n\n第一段包含重要结论需要复核。\n\n## 小节\n正文。\n";
    const size_t start = FindOrFail(content, "重要结论");
    const size_t end = start + std::string("重要结论").size();
    const AnnotationAnchor anchor = BuildAnchor(content, start, end);

    CHECK_EQ(anchor.quote, std::string("重要结论"));
    CHECK_EQ(anchor.startOffset, start);
    CHECK_EQ(anchor.endOffset, end);
    CHECK_EQ(anchor.startLine, 2);
    CHECK_EQ(anchor.headingPath.size(), static_cast<size_t>(1));
    if (!anchor.headingPath.empty()) {
        CHECK_EQ(anchor.headingPath[0], std::string("标题"));
    }
    CHECK_EQ(anchor.contentHash, ContentFingerprint(content));
    CHECK(anchor.prefix.find("第一段包含") != std::string::npos);
    CHECK(anchor.suffix.find("需要复核") != std::string::npos);
}

void TestReanchorUnchangedAndShifted()
{
    const std::string content =
        "# 标题\n\n第一段包含重要结论需要复核。\n";
    const size_t start = FindOrFail(content, "重要结论");
    const AnnotationAnchor anchor = BuildAnchor(content, start, start + 12);

    const ReanchorResult same = ReanchorAnnotation(anchor, content);
    CHECK_EQ(same.status, ReanchorStatus::Attached);
    CHECK_EQ(same.start, start);
    CHECK_EQ(same.end, start + 12);
    CHECK_EQ(same.score, 1.0);

    const std::string shifted =
        "新增开头段落。\n\n" + content;
    const ReanchorResult moved = ReanchorAnnotation(anchor, shifted);
    CHECK_EQ(moved.status, ReanchorStatus::Attached);
    const size_t expectedStart = FindOrFail(shifted, "重要结论");
    CHECK_EQ(moved.start, expectedStart);
    CHECK_EQ(moved.end, expectedStart + 12);
}

void TestReanchorContextAndDistance()
{
    const std::string original =
        "# 文档\n\n第一处说明文字包含重要结论需要复核。\n\n"
        "第二处完全不同的内容也包含重要结论但是前后文不一样。\n";
    const size_t firstStart = FindOrFail(original, "重要结论");
    const AnnotationAnchor firstAnchor = BuildAnchor(original, firstStart, firstStart + 12);

    const ReanchorResult first = ReanchorAnnotation(firstAnchor, original);
    CHECK_EQ(first.status, ReanchorStatus::Attached);
    CHECK_EQ(first.start, firstStart);

    const size_t secondStart = original.find("重要结论", firstStart + 1);
    const AnnotationAnchor secondAnchor = BuildAnchor(original, secondStart, secondStart + 12);
    const std::string edited =
        "# 文档\n\n第一处说明文字包含重要结论需要复核。\n\n"
        "第二处完全不同的内容也包含重要结论但是前后文不一样。\n\n补充尾部段落。\n";
    const ReanchorResult second = ReanchorAnnotation(secondAnchor, edited);
    CHECK_EQ(second.status, ReanchorStatus::Attached);
    CHECK_EQ(second.start, secondStart);
}

void TestReanchorOrphanAndHeadingRename()
{
    const std::string content = "# 原题\n\n正文重要结论。\n";
    const size_t start = FindOrFail(content, "重要结论");
    const AnnotationAnchor anchor = BuildAnchor(content, start, start + 12);

    const ReanchorResult orphan = ReanchorAnnotation(anchor, "# 原题\n\n正文已彻底改写。\n");
    CHECK_EQ(orphan.status, ReanchorStatus::Orphan);

    const ReanchorResult renamed =
        ReanchorAnnotation(anchor, "# 新标题\n\n正文重要结论。\n");
    CHECK_EQ(renamed.status, ReanchorStatus::Attached);
    const std::string renamedText = "# 新标题\n\n正文重要结论。\n";
    CHECK_EQ(renamed.start, FindOrFail(renamedText, "重要结论"));

    AnnotationAnchor emptyQuote = anchor;
    emptyQuote.quote.clear();
    CHECK_EQ(ReanchorAnnotation(emptyQuote, content).status, ReanchorStatus::Orphan);
}

void TestAmbiguousQuote()
{
    const std::string content = "重复文字\n\n重复文字\n";
    // 构造没有上下文和结构信息的锚点：两处候选分数相同，应判为孤立。
    AnnotationAnchor anchor;
    anchor.quote = "重复文字";
    anchor.startOffset = 0;
    anchor.endOffset = 12;
    anchor.contentHash = "different";
    const ReanchorResult result = ReanchorAnnotation(anchor, content);
    CHECK_EQ(result.status, ReanchorStatus::Orphan);
}

void TestEnclosingBlock()
{
    const std::string content = "# 标题\n\n第一段文字\n\n第二段文字\n";
    const size_t p1 = FindOrFail(content, "第一段文字");
    const size_t p2 = FindOrFail(content, "第二段文字");
    BlockSpan span;
    CHECK(FindEnclosingBlock(content, p1, p1 + 9, &span));
    CHECK(span.start <= p1 && span.end >= p1 + 9);
    CHECK(!FindEnclosingBlock(content, p1, p2 + 5, &span));
}

}  // namespace

int main()
{
    TestNormalizationAndHash();
    TestSimilarity();
    TestSourceRanges();
    TestBuildAnchor();
    TestReanchorUnchangedAndShifted();
    TestReanchorContextAndDistance();
    TestReanchorOrphanAndHeadingRename();
    TestAmbiguousQuote();
    TestEnclosingBlock();
    return TEST_MAIN_RESULT();
}
