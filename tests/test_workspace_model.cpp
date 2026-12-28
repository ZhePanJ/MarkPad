#include "test_util.h"

#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include <sys/stat.h>
#include <unistd.h>

#include "workspace/workspace_model.h"

using markpad::ScanWorkspace;
using markpad::WorkspaceEntry;

namespace {

namespace fs = std::filesystem;

class TempDir {
public:
    TempDir()
    {
        path_ = fs::temp_directory_path() /
                ("markpad_workspace_test_" + std::to_string(static_cast<long>(::getpid())));
        std::error_code error;
        fs::remove_all(path_, error);
        fs::create_directories(path_);
    }

    ~TempDir()
    {
        std::error_code error;
        fs::remove_all(path_, error);
    }

    TempDir(const TempDir&) = delete;
    TempDir& operator=(const TempDir&) = delete;

    const fs::path& path() const { return path_; }

    fs::path CreateDir(const std::string& relativePath) const
    {
        const fs::path dirPath = path_ / fs::u8path(relativePath);
        std::error_code error;
        fs::create_directories(dirPath, error);
        return dirPath;
    }

    std::string WriteFile(const std::string& relativePath, const std::string& content) const
    {
        const fs::path filePath = path_ / fs::u8path(relativePath);
        std::error_code error;
        fs::create_directories(filePath.parent_path(), error);
        std::ofstream out(filePath, std::ios::binary);
        out.write(content.data(), static_cast<std::streamsize>(content.size()));
        out.close();
        return filePath.string();
    }

private:
    fs::path path_;
};

std::string CanonicalUtf8(const fs::path& path)
{
    std::error_code error;
    const fs::path canonical = fs::weakly_canonical(path, error);
    if (error) {
        return path.u8string();
    }
    return canonical.u8string();
}

const WorkspaceEntry* FindChild(const WorkspaceEntry& parent, const std::string& name)
{
    for (const WorkspaceEntry& child : parent.children) {
        if (child.name == name) {
            return &child;
        }
    }
    return nullptr;
}

std::vector<std::string> ChildNames(const WorkspaceEntry& parent)
{
    std::vector<std::string> names;
    for (const WorkspaceEntry& child : parent.children) {
        names.push_back(child.name);
    }
    return names;
}

void CheckNames(const std::vector<std::string>& actual,
                const std::vector<std::string>& expected)
{
    CHECK_EQ(actual.size(), expected.size());
    const size_t count = actual.size() < expected.size() ? actual.size() : expected.size();
    for (size_t i = 0; i < count; ++i) {
        CHECK_EQ(actual[i], expected[i]);
    }
}

void TestFilteringAndSorting()
{
    TempDir temp;
    temp.CreateDir("ws");
    temp.WriteFile("ws/Alpha.Markdown", "# a");
    temp.WriteFile("ws/beta.MD", "# b");
    temp.WriteFile("ws/zeta.md", "# z");
    temp.WriteFile("ws/readme.txt", "txt");
    temp.WriteFile("ws/image.png", "png");
    temp.WriteFile("ws/.hidden.md", "# hidden");
    temp.WriteFile("ws/.git/config.md", "# git");
    temp.WriteFile("ws/.notes/todo.md", "# notes");
    temp.WriteFile("ws/empty/notes.txt", "no markdown");
    temp.WriteFile("ws/apple/note.md", "# apple");
    temp.WriteFile("ws/docs/guide.md", "# guide");
    temp.WriteFile("ws/docs/ignored.txt", "ignored");
    temp.WriteFile("ws/docs/sub/deep.markdown", "# deep");
    temp.WriteFile("ws/docs/nested-empty/skip.txt", "skip");
    temp.WriteFile("ws/docs/only-nested-no-md/inner/data.txt", "data");
    temp.WriteFile("ws/zzz/inside.md", "# zzz");

    const std::string rootInput = (temp.path() / "ws").string();
    const auto rootOpt = ScanWorkspace(rootInput);
    CHECK(rootOpt.has_value());
    if (!rootOpt) {
        return;
    }
    const WorkspaceEntry& root = *rootOpt;
    CHECK(root.isDirectory);
    CHECK_EQ(root.name, std::string("ws"));
    CHECK_EQ(root.path, CanonicalUtf8(temp.path() / "ws"));

    // 目录在前、文件在后；同组按名称不区分大小写升序。
    CheckNames(ChildNames(root),
               {"apple", "docs", "zzz", "Alpha.Markdown", "beta.MD", "zeta.md"});
    CHECK(FindChild(root, ".git") == nullptr);
    CHECK(FindChild(root, ".notes") == nullptr);
    CHECK(FindChild(root, ".hidden.md") == nullptr);
    CHECK(FindChild(root, "readme.txt") == nullptr);
    CHECK(FindChild(root, "image.png") == nullptr);
    CHECK(FindChild(root, "empty") == nullptr);

    const WorkspaceEntry* apple = FindChild(root, "apple");
    CHECK(apple != nullptr);
    if (apple) {
        CHECK(apple->isDirectory);
        CHECK_EQ(apple->path, CanonicalUtf8(temp.path() / "ws/apple"));
        CheckNames(ChildNames(*apple), {"note.md"});
        CHECK(FindChild(*apple, "note.md") != nullptr);
        if (const WorkspaceEntry* note = FindChild(*apple, "note.md")) {
            CHECK(!note->isDirectory);
            CHECK_EQ(note->path, CanonicalUtf8(temp.path() / "ws/apple/note.md"));
        }
    }

    const WorkspaceEntry* docs = FindChild(root, "docs");
    CHECK(docs != nullptr);
    if (docs) {
        CHECK(docs->isDirectory);
        CheckNames(ChildNames(*docs), {"sub", "guide.md"});
        CHECK(FindChild(*docs, "ignored.txt") == nullptr);
        CHECK(FindChild(*docs, "nested-empty") == nullptr);
        CHECK(FindChild(*docs, "only-nested-no-md") == nullptr);

        const WorkspaceEntry* sub = FindChild(*docs, "sub");
        CHECK(sub != nullptr);
        if (sub) {
            CHECK(sub->isDirectory);
            CHECK_EQ(sub->path, CanonicalUtf8(temp.path() / "ws/docs/sub"));
            CheckNames(ChildNames(*sub), {"deep.markdown"});
        }
        const WorkspaceEntry* guide = FindChild(*docs, "guide.md");
        CHECK(guide != nullptr);
        if (guide) {
            CHECK(!guide->isDirectory);
            CHECK_EQ(guide->path, CanonicalUtf8(temp.path() / "ws/docs/guide.md"));
        }
    }
}

void TestEmptyWorkspace()
{
    TempDir temp;
    temp.CreateDir("empty_ws");
    temp.WriteFile("empty_ws/notes.txt", "text");
    temp.WriteFile("empty_ws/assets/data.json", "{}");

    const auto rootOpt = ScanWorkspace((temp.path() / "empty_ws").string());
    CHECK(rootOpt.has_value());
    if (!rootOpt) {
        return;
    }
    CHECK(rootOpt->isDirectory);
    CHECK_EQ(rootOpt->name, std::string("empty_ws"));
    CHECK_EQ(rootOpt->path, CanonicalUtf8(temp.path() / "empty_ws"));
    CHECK(rootOpt->children.empty());
}

void TestEmptyDirectoriesShown()
{
    TempDir temp;
    temp.CreateDir("ws/empty");
    temp.CreateDir("ws/parent/child");
    temp.WriteFile("ws/only-txt/a.txt", "txt");
    temp.WriteFile("ws/with-md/note.md", "# note");

    const auto rootOpt = ScanWorkspace((temp.path() / "ws").string());
    CHECK(rootOpt.has_value());
    if (!rootOpt) {
        return;
    }
    CheckNames(ChildNames(*rootOpt), {"empty", "parent", "with-md"});
    const WorkspaceEntry* empty = FindChild(*rootOpt, "empty");
    CHECK(empty != nullptr);
    if (empty) {
        CHECK(empty->isDirectory);
        CHECK(empty->children.empty());
    }
    const WorkspaceEntry* parent = FindChild(*rootOpt, "parent");
    CHECK(parent != nullptr);
    if (parent) {
        CheckNames(ChildNames(*parent), {"child"});
    }
    CHECK(FindChild(*rootOpt, "only-txt") == nullptr);
}

void TestInvalidRoots()
{
    TempDir temp;
    const std::string missing = (temp.path() / "does-not-exist").string();
    CHECK(!ScanWorkspace(missing).has_value());
    CHECK(!ScanWorkspace("").has_value());

    const std::string filePath = temp.WriteFile("plain.md", "# file");
    CHECK(!ScanWorkspace(filePath).has_value());
}

void TestSymlinksSkipped()
{
    TempDir temp;
    temp.WriteFile("ws/real/inside.md", "# inside");
    const std::string actualFile = temp.WriteFile("ws/actual.md", "# actual");
    temp.WriteFile("outside/ext.md", "# ext");

    std::error_code ec;
    fs::create_directory_symlink(temp.path() / "ws/real", temp.path() / "ws/linkdir", ec);
    if (ec) {
        return;  // 平台不支持符号链接时跳过
    }
    fs::create_symlink(fs::u8path(actualFile), temp.path() / "ws/linkfile.md", ec);
    if (ec) {
        return;
    }
    fs::create_directory_symlink(temp.path() / "outside", temp.path() / "ws/outlink", ec);
    if (ec) {
        return;
    }

    const auto rootOpt = ScanWorkspace((temp.path() / "ws").string());
    CHECK(rootOpt.has_value());
    if (!rootOpt) {
        return;
    }
    CheckNames(ChildNames(*rootOpt), {"real", "actual.md"});
    CHECK(FindChild(*rootOpt, "linkdir") == nullptr);
    CHECK(FindChild(*rootOpt, "outlink") == nullptr);
    CHECK(FindChild(*rootOpt, "linkfile.md") == nullptr);
}

void TestUnreadableSubdirectorySkipped()
{
    TempDir temp;
    temp.WriteFile("ws/blocked/inside.md", "# blocked");
    temp.WriteFile("ws/ok/ok.md", "# ok");
    const fs::path blockedDir = temp.path() / "ws/blocked";

    const bool changed = (::chmod(blockedDir.c_str(), 0) == 0);
    const auto rootOpt = ScanWorkspace((temp.path() / "ws").string());
    if (changed) {
        ::chmod(blockedDir.c_str(), S_IRWXU);
    }

    CHECK(rootOpt.has_value());
    if (!rootOpt) {
        return;
    }
    CHECK(FindChild(*rootOpt, "ok") != nullptr);
    if (changed && ::geteuid() != 0) {
        CHECK(FindChild(*rootOpt, "blocked") == nullptr);
    }
}

void TestUnicodeNames()
{
    TempDir temp;
    temp.WriteFile("ws/中文目录/笔记.md", "# 笔记");
    temp.WriteFile("ws/中文.md", "# 根文件");
    temp.WriteFile("ws/with space/my doc.MARKDOWN", "# space");

    const auto rootOpt = ScanWorkspace((temp.path() / "ws").string());
    CHECK(rootOpt.has_value());
    if (!rootOpt) {
        return;
    }
    CheckNames(ChildNames(*rootOpt), {"with space", "中文目录", "中文.md"});
    const WorkspaceEntry* chineseDir = FindChild(*rootOpt, "中文目录");
    CHECK(chineseDir != nullptr);
    if (chineseDir) {
        CHECK_EQ(chineseDir->path, CanonicalUtf8(temp.path() / "ws/中文目录"));
        CheckNames(ChildNames(*chineseDir), {"笔记.md"});
        const WorkspaceEntry* note = FindChild(*chineseDir, "笔记.md");
        CHECK(note != nullptr);
        if (note) {
            CHECK_EQ(note->path, CanonicalUtf8(temp.path() / "ws/中文目录/笔记.md"));
        }
    }
    const WorkspaceEntry* spacedDir = FindChild(*rootOpt, "with space");
    CHECK(spacedDir != nullptr);
    if (spacedDir) {
        CheckNames(ChildNames(*spacedDir), {"my doc.MARKDOWN"});
    }
}

}  // namespace

int main()
{
    TestFilteringAndSorting();
    TestEmptyWorkspace();
    TestEmptyDirectoriesShown();
    TestInvalidRoots();
    TestSymlinksSkipped();
    TestUnreadableSubdirectorySkipped();
    TestUnicodeNames();
    return TEST_MAIN_RESULT();
}
