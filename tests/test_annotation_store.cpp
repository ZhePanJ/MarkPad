#include "test_util.h"

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <unistd.h>

#include "annotations/annotation_store.h"

using markpad::Annotation;
using markpad::AnnotationAnchor;
using markpad::AnnotationLoadResult;
using markpad::LoadAnnotations;
using markpad::ReanchorStatus;
using markpad::ResolveAnnotationSidecarPath;
using markpad::SaveAnnotations;

namespace {

class TempDir {
public:
    TempDir()
    {
        path_ = std::filesystem::temp_directory_path() /
                ("markpad_annotation_store_test_" +
                 std::to_string(static_cast<long>(::getpid())));
        std::error_code ec;
        std::filesystem::remove_all(path_, ec);
        std::filesystem::create_directories(path_);
    }

    ~TempDir()
    {
        std::error_code ec;
        std::filesystem::remove_all(path_, ec);
    }

    TempDir(const TempDir&) = delete;
    TempDir& operator=(const TempDir&) = delete;

    const std::filesystem::path& path() const { return path_; }

private:
    std::filesystem::path path_;
};

Annotation MakeAnnotation()
{
    Annotation annotation;
    annotation.id = "ann-1";
    annotation.comment = "第一行\n第二行 \"引号\" \\ 反斜杠 😀";
    annotation.createdAt = "2026-12-30T10:00:00Z";
    annotation.updatedAt = "2026-12-30T10:05:00Z";
    annotation.anchor.quote = "重要结论";
    annotation.anchor.prefix = "前文";
    annotation.anchor.suffix = "后文";
    annotation.anchor.startOffset = 12;
    annotation.anchor.endOffset = 24;
    annotation.anchor.startLine = 2;
    annotation.anchor.blockIndex = 1;
    annotation.anchor.contentHash = "abcdef0123456789";
    annotation.anchor.headingPath = { "第一章", "背景" };
    annotation.status = ReanchorStatus::Orphan;
    annotation.resolvedStart = 99;
    annotation.resolvedEnd = 111;
    return annotation;
}

void TestRoundTrip()
{
    TempDir dir;
    const std::string path = (dir.path() / "annotations.json").u8string();
    const std::vector<Annotation> original = { MakeAnnotation() };

    CHECK(SaveAnnotations(path, "docs/guide.md", original));
    CHECK(!std::filesystem::exists(path + ".tmp"));

    const AnnotationLoadResult loaded = LoadAnnotations(path);
    CHECK(loaded.exists);
    CHECK(!loaded.corrupted);
    CHECK_EQ(loaded.annotations.size(), static_cast<size_t>(1));
    if (loaded.annotations.empty()) {
        return;
    }
    const Annotation& a = loaded.annotations[0];
    CHECK_EQ(a.id, original[0].id);
    CHECK_EQ(a.comment, original[0].comment);
    CHECK_EQ(a.createdAt, original[0].createdAt);
    CHECK_EQ(a.updatedAt, original[0].updatedAt);
    CHECK_EQ(a.anchor.quote, original[0].anchor.quote);
    CHECK_EQ(a.anchor.startOffset, original[0].anchor.startOffset);
    CHECK_EQ(a.anchor.endOffset, original[0].anchor.endOffset);
    CHECK_EQ(a.anchor.startLine, original[0].anchor.startLine);
    CHECK_EQ(a.anchor.blockIndex, original[0].anchor.blockIndex);
    CHECK_EQ(a.anchor.headingPath.size(), static_cast<size_t>(2));
    if (a.anchor.headingPath.size() == 2) {
        CHECK_EQ(a.anchor.headingPath[1], std::string("背景"));
    }
    // 运行时状态不持久化，加载后默认 Attached 并使用 anchor 偏移。
    CHECK_EQ(a.status, ReanchorStatus::Attached);
    CHECK_EQ(a.resolvedStart, original[0].anchor.startOffset);
    CHECK_EQ(a.resolvedEnd, original[0].anchor.endOffset);

    const std::string raw = [&path]() {
        std::ifstream input(std::filesystem::u8path(path), std::ios::binary);
        return std::string((std::istreambuf_iterator<char>(input)),
                           std::istreambuf_iterator<char>());
    }();
    CHECK(raw.find("\"version\": 1") != std::string::npos);
    CHECK(raw.find("\"document\": \"docs/guide.md\"") != std::string::npos);
    CHECK(raw.find("\\n") != std::string::npos);
}

void TestEmptyAndMissing()
{
    TempDir dir;
    const std::string missing = (dir.path() / "missing.json").u8string();
    const AnnotationLoadResult none = LoadAnnotations(missing);
    CHECK(!none.exists);
    CHECK(!none.corrupted);
    CHECK(none.annotations.empty());

    const std::string path = (dir.path() / "empty.json").u8string();
    CHECK(SaveAnnotations(path, "a.md", {}));
    const AnnotationLoadResult empty = LoadAnnotations(path);
    CHECK(empty.exists);
    CHECK(!empty.corrupted);
    CHECK(empty.annotations.empty());
}

void TestCorrupted()
{
    TempDir dir;
    const std::string path = (dir.path() / "corrupt.json").u8string();
    const std::string bad = "{ not valid json";
    {
        std::ofstream out(std::filesystem::u8path(path), std::ios::binary);
        out << bad;
    }
    const AnnotationLoadResult result = LoadAnnotations(path);
    CHECK(result.exists);
    CHECK(result.corrupted);
    CHECK(result.annotations.empty());

    std::ifstream input(std::filesystem::u8path(path), std::ios::binary);
    const std::string still((std::istreambuf_iterator<char>(input)),
                            std::istreambuf_iterator<char>());
    CHECK_EQ(still, bad);

    const std::string wrongVersion = (dir.path() / "v2.json").u8string();
    {
        std::ofstream out(std::filesystem::u8path(wrongVersion), std::ios::binary);
        out << "{\"version\":2,\"annotations\":[]}";
    }
    CHECK(LoadAnnotations(wrongVersion).corrupted);

    const std::string badField = (dir.path() / "badfield.json").u8string();
    {
        std::ofstream out(std::filesystem::u8path(badField), std::ios::binary);
        out << "{\"version\":1,\"annotations\":[{\"id\":\"x\",\"anchor\":{\"quote\":\"a\","
               "\"prefix\":\"\",\"suffix\":\"\",\"startOffset\":5,\"endOffset\":2,"
               "\"startLine\":0,\"blockIndex\":0,\"contentHash\":\"h\",\"headingPath\":[]}}]}";
    }
    CHECK(LoadAnnotations(badField).corrupted);
}

void TestResolvePaths()
{
    TempDir dir;
    const std::filesystem::path workspace = dir.path() / "ws";
    const std::filesystem::path doc = workspace / "docs" / "guide.md";
    std::error_code ec;
    std::filesystem::create_directories(doc.parent_path(), ec);

    const std::string inWorkspace =
        ResolveAnnotationSidecarPath(doc.u8string(), workspace.u8string(),
                                     (dir.path() / "data").u8string());
    const std::string expected = std::filesystem::weakly_canonical(
        workspace / ".markpad" / "annotations" / "docs" / "guide.md.json").u8string();
    CHECK_EQ(inWorkspace, expected);

    const std::filesystem::path outside = dir.path() / "outside.md";
    const std::string fallback =
        ResolveAnnotationSidecarPath(outside.u8string(), workspace.u8string(),
                                     (dir.path() / "data").u8string());
    CHECK(fallback.find((dir.path() / "data" / "annotations").u8string()) == 0);
    CHECK(fallback.size() > 5 && fallback.substr(fallback.size() - 5) == ".json");

    const std::string sameA =
        ResolveAnnotationSidecarPath(outside.u8string(), "", (dir.path() / "data").u8string());
    const std::string sameB =
        ResolveAnnotationSidecarPath(outside.u8string(), "", (dir.path() / "data").u8string());
    CHECK_EQ(sameA, sameB);
}

}  // namespace

int main()
{
    TestRoundTrip();
    TestEmptyAndMissing();
    TestCorrupted();
    TestResolvePaths();
    return TEST_MAIN_RESULT();
}
