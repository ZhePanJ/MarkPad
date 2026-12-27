#include "test_util.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include <sys/stat.h>
#include <unistd.h>

#include "git/git_client.h"
#include "git/git_service.h"

using markpad::git::CommandResult;
using markpad::git::CommitInfo;
using markpad::git::GitService;
using markpad::git::RunGit;

namespace {

namespace fs = std::filesystem;

class TempDir {
public:
    TempDir()
    {
        static int counter = 0;
        ++counter;
        path_ = fs::temp_directory_path() /
                ("markpad_git_test_" + std::to_string(static_cast<long>(::getpid())) + "_" +
                 std::to_string(counter));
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
        std::ofstream out(filePath, std::ios::binary | std::ios::trunc);
        out.write(content.data(), static_cast<std::streamsize>(content.size()));
        out.close();
        return filePath.u8string();
    }

private:
    fs::path path_;
};

std::string ReadFile(const fs::path& path)
{
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return std::string();
    }
    std::string content((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    return content;
}

std::string TrimAscii(const std::string& text)
{
    size_t begin = 0;
    while (begin < text.size() &&
           std::isspace(static_cast<unsigned char>(text[begin])) != 0) {
        ++begin;
    }
    size_t end = text.size();
    while (end > begin &&
           std::isspace(static_cast<unsigned char>(text[end - 1])) != 0) {
        --end;
    }
    return text.substr(begin, end - begin);
}

std::string CanonicalPath(const std::string& path)
{
    std::error_code error;
    const fs::path canonical = fs::weakly_canonical(fs::u8path(path), error);
    if (error) {
        return fs::u8path(path).lexically_normal().u8string();
    }
    return canonical.u8string();
}

std::string RepoPath(const fs::path& repo)
{
    return repo.u8string();
}

void ConfigureIdentity(const fs::path& repo)
{
    CHECK(RunGit(RepoPath(repo), {"config", "--local", "user.name", "Tester"}).Ok());
    CHECK(RunGit(RepoPath(repo), {"config", "--local", "user.email", "tester@example.com"}).Ok());
}

bool InitPlainRepo(const fs::path& repo, bool withIdentity)
{
    std::error_code error;
    fs::create_directories(repo, error);
    const CommandResult init = RunGit(RepoPath(repo), {"init"});
    if (!init.Ok()) {
        return false;
    }
    if (withIdentity) {
        ConfigureIdentity(repo);
    }
    return true;
}


std::string CommitCount(const fs::path& repo)
{
    const CommandResult result = RunGit(RepoPath(repo), {"rev-list", "--count", "HEAD"});
    return TrimAscii(result.out);
}

std::string LatestSubject(const fs::path& repo)
{
    const CommandResult result = RunGit(RepoPath(repo), {"log", "-1", "--format=%s"});
    return TrimAscii(result.out);
}

std::string HeadHash(const fs::path& repo)
{
    const CommandResult result = RunGit(RepoPath(repo), {"rev-parse", "HEAD"});
    return TrimAscii(result.out);
}


bool Contains(const std::string& text, const std::string& needle)
{
    return text.find(needle) != std::string::npos;
}

bool IsHexString(const std::string& text)
{
    if (text.empty()) {
        return false;
    }
    for (const unsigned char ch : text) {
        if (std::isxdigit(ch) == 0) {
            return false;
        }
    }
    return true;
}

bool LooksLikeSnapshotSubject(const std::string& subject, const std::string& relPath)
{
    const std::string prefix = "snapshot: " + relPath + " @ ";
    if (subject.rfind(prefix, 0) != 0) {
        return false;
    }
    const std::string timestamp = subject.substr(prefix.size());
    if (timestamp.size() != 19) {
        return false;
    }
    for (size_t i = 0; i < timestamp.size(); ++i) {
        const unsigned char ch = static_cast<unsigned char>(timestamp[i]);
        if (i == 4 || i == 7) {
            if (ch != '-') {
                return false;
            }
        } else if (i == 10) {
            if (ch != ' ') {
                return false;
            }
        } else if (i == 13 || i == 16) {
            if (ch != ':') {
                return false;
            }
        } else if (std::isdigit(ch) == 0) {
            return false;
        }
    }
    return true;
}

void TestRunGit()
{
    TempDir temp;
    const std::string dir = temp.path().u8string();

    const CommandResult version = RunGit(dir, {"--version"});
    CHECK(version.started);
    CHECK(version.Ok());
    CHECK_EQ(version.exitCode, 0);
    CHECK(Contains(version.out, "git version"));
    CHECK(version.err.empty());

    const CommandResult invalid = RunGit(dir, {"not-a-valid-command"});
    CHECK(invalid.started);
    CHECK(!invalid.Ok());
    CHECK(invalid.exitCode != 0);
    CHECK(!invalid.err.empty());

    const char* pathEnv = std::getenv("PATH");
    const std::string originalPath = pathEnv ? pathEnv : "";
    ::setenv("PATH", "/nonexistent-markpad-git-path", 1);
    const CommandResult missing = RunGit(dir, {"--version"});
    ::setenv("PATH", originalPath.c_str(), 1);
    CHECK(!missing.started);
    CHECK(!missing.Ok());
    CHECK_EQ(missing.exitCode, -1);
    CHECK(!missing.err.empty());
}

void TestMissingGitInService()
{
    TempDir temp;
    const fs::path dir = temp.CreateDir("workspace");
    const char* pathEnv = std::getenv("PATH");
    const std::string originalPath = pathEnv ? pathEnv : "";
    ::setenv("PATH", "/nonexistent-markpad-git-path", 1);
    GitService service;
    const bool opened = service.OpenWorkspace(dir.u8string());
    std::string error;
    const bool initialized = service.InitRepository(dir.u8string(), &error);
    ::setenv("PATH", originalPath.c_str(), 1);
    CHECK(!opened);
    CHECK(!initialized);
    CHECK(!error.empty());
    CHECK(!service.IsRepo());
}

void TestFindRepoRootAndOpenWorkspace()
{
    TempDir temp;
    const fs::path repo = temp.CreateDir("repo");
    CHECK(InitPlainRepo(repo, true));
    const fs::path subdir = temp.CreateDir("repo/docs/sub");
    const fs::path outside = temp.CreateDir("outside");

    GitService service;
    CHECK_EQ(CanonicalPath(service.FindRepoRoot(RepoPath(repo))), CanonicalPath(RepoPath(repo)));
    CHECK_EQ(CanonicalPath(service.FindRepoRoot(RepoPath(subdir))), CanonicalPath(RepoPath(repo)));
    CHECK_EQ(service.FindRepoRoot(RepoPath(outside)), "");
    CHECK_EQ(service.FindRepoRoot((temp.path() / "missing").u8string()), "");

    CHECK(service.OpenWorkspace(RepoPath(subdir)));
    CHECK(service.IsRepo());
    CHECK_EQ(CanonicalPath(service.RepoRoot()), CanonicalPath(RepoPath(repo)));

    CHECK(!service.OpenWorkspace(RepoPath(outside)));
    CHECK(!service.IsRepo());
    CHECK_EQ(service.RepoRoot(), "");
    CHECK_EQ(service.FindRepoRoot(""), "");
    CHECK(!service.OpenWorkspace((temp.path() / "missing").u8string()));
}

void TestInitRepository()
{
    TempDir temp;
    const fs::path repo = temp.CreateDir("init_repo");
    GitService service;
    std::string error = "sentinel";

    CHECK(service.InitRepository(RepoPath(repo), &error));
    CHECK(error.empty());
    CHECK(fs::exists(repo / ".git"));
    CHECK(service.IsRepo());
    CHECK_EQ(CanonicalPath(service.RepoRoot()), CanonicalPath(RepoPath(repo)));
    CHECK_EQ(CommitCount(repo), "1");
    CHECK_EQ(LatestSubject(repo), "chore: initialize repository");

    const CommandResult identity = RunGit(RepoPath(repo), {"log", "-1", "--format=%an%x1f%ae"});
    CHECK(identity.Ok());
    const std::string identityText = TrimAscii(identity.out);
    const size_t separator = identityText.find('\x1f');
    CHECK(separator != std::string::npos);
    if (separator != std::string::npos) {
        CHECK_EQ(identityText.substr(0, separator), "MarkPad");
        CHECK_EQ(identityText.substr(separator + 1), "markpad@localhost");
    }

    error = "sentinel";
    CHECK(service.InitRepository(RepoPath(repo), &error));
    CHECK(error.empty());
    CHECK_EQ(CommitCount(repo), "1");

    const fs::path missing = temp.path() / "missing";
    CHECK(!service.InitRepository(missing.u8string(), &error));
    CHECK(!error.empty());

    const std::string filePath = temp.WriteFile("plain.txt", "not a directory");
    CHECK(!service.InitRepository(filePath, &error));
    CHECK(!error.empty());
}

void TestRelativePath()
{
    TempDir temp;
    const fs::path repo = temp.CreateDir("repo");
    CHECK(InitPlainRepo(repo, true));
    const std::string rootFile = temp.WriteFile("repo/note.md", "# note");
    const std::string nestedFile =
        temp.WriteFile("repo/docs/中文 笔记=1.md", "# nested");
    const std::string outsideFile = temp.WriteFile("outside.md", "# outside");
    temp.CreateDir("repo-other");
    const std::string siblingPrefixFile = temp.WriteFile("repo-other/other.md", "# other");

    GitService service;
    CHECK_EQ(service.RelativePath(rootFile), "");
    CHECK(service.OpenWorkspace(RepoPath(repo)));
    CHECK_EQ(service.RelativePath(rootFile), "note.md");
    CHECK_EQ(service.RelativePath(nestedFile), "docs/中文 笔记=1.md");
    CHECK_EQ(service.RelativePath((repo / "new" / "future.md").u8string()), "new/future.md");
    CHECK_EQ(service.RelativePath(RepoPath(repo)), "");
    CHECK_EQ(service.RelativePath(outsideFile), "");
    CHECK_EQ(service.RelativePath(siblingPrefixFile), "");
    CHECK_EQ(service.RelativePath(""), "");
}

void TestSnapshotFile()
{
    TempDir temp;
    const fs::path repo = temp.CreateDir("repo");
    CHECK(InitPlainRepo(repo, true));
    temp.WriteFile("repo/base.md", "base\n");
    temp.WriteFile("repo/other.md", "other base\n");
    CHECK(RunGit(RepoPath(repo), {"add", "--", "base.md", "other.md"}).Ok());
    CHECK(RunGit(RepoPath(repo), {"commit", "-m", "initial"}).Ok());

    temp.WriteFile("repo/staged.md", "staged content\n");
    CHECK(RunGit(RepoPath(repo), {"add", "--", "staged.md"}).Ok());
    temp.WriteFile("repo/other.md", "other modified\n");
    const std::string notePath = temp.WriteFile("repo/note.md", "hello snapshot\n");

    GitService service;
    CHECK(service.OpenWorkspace(RepoPath(repo)));
    CHECK_EQ(service.RelativePath(notePath), "note.md");
    CHECK(service.HasChanges("note.md"));
    CHECK(service.HasChanges("other.md"));
    CHECK_EQ(CommitCount(repo), "1");

    std::string error = "sentinel";
    CHECK(service.SnapshotFile("note.md", &error));
    CHECK(error.empty());
    CHECK_EQ(CommitCount(repo), "2");
    const std::string subject = LatestSubject(repo);
    CHECK(LooksLikeSnapshotSubject(subject, "note.md"));

    const CommandResult names = RunGit(RepoPath(repo), {"diff-tree", "--no-commit-id", "--name-only", "-r", "HEAD"});
    CHECK(names.Ok());
    CHECK_EQ(TrimAscii(names.out), "note.md");

    const std::string status = RunGit(RepoPath(repo), {"status", "--porcelain"}).out;
    CHECK(Contains(status, "staged.md"));
    CHECK(Contains(status, "other.md"));
    CHECK(!Contains(status, "note.md"));

    const std::string stagedNames = RunGit(RepoPath(repo), {"diff", "--cached", "--name-only"}).out;
    CHECK(Contains(stagedNames, "staged.md"));
    CHECK(!Contains(stagedNames, "note.md"));
    const std::string unstagedNames = RunGit(RepoPath(repo), {"diff", "--name-only"}).out;
    CHECK(Contains(unstagedNames, "other.md"));
    CHECK(!Contains(unstagedNames, "staged.md"));
    CHECK(!Contains(unstagedNames, "note.md"));

    error = "sentinel";
    CHECK(service.SnapshotFile("note.md", &error));
    CHECK(error.empty());
    CHECK_EQ(CommitCount(repo), "2");

    temp.WriteFile("repo/note.md", "hello v2\n");
    CHECK(service.HasChanges("note.md"));
    error = "sentinel";
    CHECK(service.SnapshotFile("note.md", &error));
    CHECK(error.empty());
    CHECK_EQ(CommitCount(repo), "3");
    CHECK(LooksLikeSnapshotSubject(LatestSubject(repo), "note.md"));

    CHECK(!service.SnapshotFile("", &error));
    CHECK(!error.empty());
    CHECK(!service.SnapshotFile("../outside.md", &error));
    CHECK(!error.empty());
    CHECK(!service.SnapshotFile((repo / "note.md").u8string(), &error));
    CHECK(!error.empty());
    CHECK(!service.HasChanges("../outside.md"));
}

void TestSnapshotWithoutHead()
{
    TempDir temp;
    const fs::path repo = temp.CreateDir("repo");
    CHECK(InitPlainRepo(repo, true));
    temp.WriteFile("repo/first.md", "first\n");

    GitService service;
    CHECK(service.OpenWorkspace(RepoPath(repo)));
    CHECK(service.HasChanges("first.md"));
    std::string error = "sentinel";
    CHECK(service.SnapshotFile("first.md", &error));
    CHECK(error.empty());
    CHECK_EQ(CommitCount(repo), "1");
    CHECK(LooksLikeSnapshotSubject(LatestSubject(repo), "first.md"));
    CHECK(!service.HasChanges("first.md"));
}

void TestCommitFile()
{
    TempDir temp;
    const fs::path repo = temp.CreateDir("repo");
    CHECK(InitPlainRepo(repo, true));
    temp.WriteFile("repo/other.md", "other\n");
    CHECK(RunGit(RepoPath(repo), {"add", "--", "other.md"}).Ok());
    CHECK(RunGit(RepoPath(repo), {"commit", "-m", "initial"}).Ok());
    temp.WriteFile("repo/doc.md", "v1\n");
    temp.WriteFile("repo/staged.md", "staged\n");
    CHECK(RunGit(RepoPath(repo), {"add", "--", "staged.md"}).Ok());
    temp.WriteFile("repo/other.md", "other modified\n");

    GitService service;
    CHECK(service.OpenWorkspace(RepoPath(repo)));

    std::string error = "sentinel";
    CHECK(!service.CommitFile("doc.md", "", &error));
    CHECK_EQ(error, "提交信息不能为空");
    error = "sentinel";
    CHECK(!service.CommitFile("doc.md", " \t\n ", &error));
    CHECK_EQ(error, "提交信息不能为空");
    CHECK_EQ(CommitCount(repo), "1");

    error = "sentinel";
    CHECK(service.CommitFile("doc.md", "  自定义提交：中文  ", &error));
    CHECK(error.empty());
    CHECK_EQ(CommitCount(repo), "2");
    CHECK_EQ(LatestSubject(repo), "自定义提交：中文");
    const CommandResult names = RunGit(RepoPath(repo), {"diff-tree", "--no-commit-id", "--name-only", "-r", "HEAD"});
    CHECK_EQ(TrimAscii(names.out), "doc.md");
    const std::string stagedNames = RunGit(RepoPath(repo), {"diff", "--cached", "--name-only"}).out;
    CHECK(Contains(stagedNames, "staged.md"));
    CHECK(!Contains(stagedNames, "doc.md"));
    const std::string unstagedNames = RunGit(RepoPath(repo), {"diff", "--name-only"}).out;
    CHECK(Contains(unstagedNames, "other.md"));
    CHECK(!Contains(unstagedNames, "doc.md"));

    error = "sentinel";
    CHECK(!service.CommitFile("doc.md", "again", &error));
    CHECK_EQ(error, "没有需要提交的修改");
    CHECK_EQ(CommitCount(repo), "2");

    CHECK(!service.CommitFile("../outside.md", "msg", &error));
    CHECK(!error.empty());
    CHECK(!service.CommitFile("", "msg", &error));
    CHECK(!error.empty());
}

void TestIdentityFallback()
{
    TempDir temp;
    const fs::path repo = temp.CreateDir("repo");
    CHECK(InitPlainRepo(repo, false));
    temp.WriteFile("repo/fallback.md", "v1\n");

    GitService service;
    CHECK(service.OpenWorkspace(RepoPath(repo)));
    std::string error;
    CHECK(service.SnapshotFile("fallback.md", &error));
    CHECK(error.empty());

    const auto checkAuthor = [&repo]() {
        const CommandResult identity =
            RunGit(RepoPath(repo), {"log", "-1", "--format=%an%x1f%ae"});
        CHECK(identity.Ok());
        const std::string text = TrimAscii(identity.out);
        const size_t separator = text.find('\x1f');
        CHECK(separator != std::string::npos);
        if (separator != std::string::npos) {
            CHECK_EQ(text.substr(0, separator), "MarkPad");
            CHECK_EQ(text.substr(separator + 1), "markpad@localhost");
        }
        const CommandResult localName = RunGit(RepoPath(repo), {"config", "--local", "--get", "user.name"});
        CHECK(!localName.Ok());
        const CommandResult localEmail = RunGit(RepoPath(repo), {"config", "--local", "--get", "user.email"});
        CHECK(!localEmail.Ok());
    };
    checkAuthor();

    temp.WriteFile("repo/fallback.md", "v2\n");
    CHECK(service.CommitFile("fallback.md", "manual fallback", &error));
    CHECK(error.empty());
    CHECK_EQ(LatestSubject(repo), "manual fallback");
    checkAuthor();
}

void TestFileHistory()
{
    TempDir temp;
    const fs::path repo = temp.CreateDir("repo");
    CHECK(InitPlainRepo(repo, true));
    CHECK(RunGit(RepoPath(repo), {"commit", "--allow-empty", "-m", "initial"}).Ok());

    const std::string firstPath = temp.WriteFile("repo/文档/笔记.md", "v1\n");
    CHECK(RunGit(RepoPath(repo), {"add", "--", "文档/笔记.md"}).Ok());
    CHECK(RunGit(RepoPath(repo), {"commit", "-m", "初始提交：创建中文文件"}).Ok());
    temp.WriteFile("repo/文档/笔记.md", "v2\n");
    CHECK(RunGit(RepoPath(repo), {"add", "--", "文档/笔记.md"}).Ok());
    CHECK(RunGit(RepoPath(repo), {"commit", "-m", "更新：中文提交信息"}).Ok());
    temp.WriteFile("repo/文档/笔记.md", "v3\n");
    CHECK(RunGit(RepoPath(repo), {"add", "--", "文档/笔记.md"}).Ok());
    CHECK(RunGit(RepoPath(repo), {"commit", "-m", "第三次提交"}).Ok());

    GitService service;
    CHECK(service.OpenWorkspace(RepoPath(repo)));
    const std::string rel = service.RelativePath(firstPath);
    CHECK_EQ(rel, "文档/笔记.md");

    const CommandResult lsFiles = RunGit(RepoPath(repo), {"ls-files"});
    CHECK(lsFiles.Ok());
    CHECK(Contains(lsFiles.out, "文档/笔记.md"));

    std::string error = "sentinel";
    std::vector<CommitInfo> history = service.FileHistory(rel, &error);
    CHECK(error.empty());
    CHECK_EQ(history.size(), static_cast<size_t>(3));
    if (history.size() == 3) {
        CHECK_EQ(history[0].subject, "第三次提交");
        CHECK_EQ(history[1].subject, "更新：中文提交信息");
        CHECK_EQ(history[2].subject, "初始提交：创建中文文件");
        for (size_t i = 0; i < history.size(); ++i) {
            CHECK_EQ(history[i].hash.size(), static_cast<size_t>(40));
            CHECK(IsHexString(history[i].hash));
            CHECK(!history[i].shortHash.empty());
            CHECK(history[i].hash.rfind(history[i].shortHash, 0) == 0);
            CHECK(!history[i].date.empty());
            CHECK(Contains(history[i].date, "T"));
            if (i > 0) {
                CHECK(history[i - 1].hash != history[i].hash);
            }
        }
    }

    CHECK(RunGit(RepoPath(repo), {"mv", "--", "文档/笔记.md", "文档/重命名.md"}).Ok());
    CHECK(RunGit(RepoPath(repo), {"commit", "-m", "重命名文件"}).Ok());
    error = "sentinel";
    const std::vector<CommitInfo> renamedHistory = service.FileHistory("文档/重命名.md", &error);
    CHECK(error.empty());
    CHECK_EQ(renamedHistory.size(), static_cast<size_t>(4));
    if (!renamedHistory.empty()) {
        CHECK_EQ(renamedHistory[0].subject, "重命名文件");
        CHECK_EQ(renamedHistory[1].subject, "第三次提交");
    }

    temp.WriteFile("repo/文档/未提交.md", "# new\n");
    error = "sentinel";
    const std::vector<CommitInfo> emptyHistory = service.FileHistory("文档/未提交.md", &error);
    CHECK(error.empty());
    CHECK(emptyHistory.empty());

    error = "sentinel";
    CHECK(service.FileHistory("../outside.md", &error).empty());
    CHECK(!error.empty());

    GitService nonRepo;
    error = "sentinel";
    CHECK(nonRepo.FileHistory("note.md", &error).empty());
    CHECK(!error.empty());
}

void TestDiffSince()
{
    TempDir temp;
    const fs::path repo = temp.CreateDir("repo");
    CHECK(InitPlainRepo(repo, true));
    temp.WriteFile("repo/diff.md", "line1\n");
    CHECK(RunGit(RepoPath(repo), {"add", "--", "diff.md"}).Ok());
    CHECK(RunGit(RepoPath(repo), {"commit", "-m", "v1"}).Ok());
    const std::string hash1 = HeadHash(repo);

    temp.WriteFile("repo/diff.md", "line1\nline2\n");
    GitService service;
    CHECK(service.OpenWorkspace(RepoPath(repo)));

    const CommandResult diff = service.DiffSince(hash1, "diff.md");
    CHECK(diff.started);
    CHECK(diff.Ok());
    CHECK(Contains(diff.out, "+line2"));
    CHECK(Contains(diff.out, "--- a/diff.md"));
    CHECK(Contains(diff.out, "+++ b/diff.md"));

    CHECK(service.CommitFile("diff.md", "v2", nullptr));
    const std::string hash2 = HeadHash(repo);
    const CommandResult noDiff = service.DiffSince(hash2, "diff.md");
    CHECK(noDiff.Ok());
    CHECK_EQ(noDiff.out, "");
    CHECK_EQ(noDiff.err, "");

    const CommandResult oldDiff = service.DiffSince(hash1, "diff.md");
    CHECK(oldDiff.Ok());
    CHECK(Contains(oldDiff.out, "+line2"));

    const CommandResult invalidHash = service.DiffSince("not-a-hash", "diff.md");
    CHECK(!invalidHash.Ok());
    CHECK(!invalidHash.err.empty());
    const CommandResult optionHash = service.DiffSince("--exit-code", "diff.md");
    CHECK(!optionHash.Ok());
    CHECK(!optionHash.err.empty());
    const CommandResult missingHash =
        service.DiffSince("0000000000000000000000000000000000000000", "diff.md");
    CHECK(!missingHash.Ok());
    CHECK(!missingHash.err.empty());

    const CommandResult invalidPath = service.DiffSince(hash1, "");
    CHECK(!invalidPath.Ok());
    CHECK(!invalidPath.err.empty());
    const CommandResult outsidePath = service.DiffSince(hash1, "../outside.md");
    CHECK(!outsidePath.Ok());
    CHECK(!outsidePath.err.empty());

    GitService nonRepo;
    const CommandResult noRepo = nonRepo.DiffSince(hash1, "diff.md");
    CHECK(!noRepo.Ok());
    CHECK(!noRepo.err.empty());
}

void TestRestoreFile()
{
    TempDir temp;
    const fs::path repo = temp.CreateDir("repo");
    CHECK(InitPlainRepo(repo, true));
    CHECK(RunGit(RepoPath(repo), {"commit", "--allow-empty", "-m", "initial"}).Ok());
    const std::string initialHash = HeadHash(repo);

    const std::string filePath = temp.WriteFile("repo/restore.md", "v1\n");
    CHECK(RunGit(RepoPath(repo), {"add", "--", "restore.md"}).Ok());
    CHECK(RunGit(RepoPath(repo), {"commit", "-m", "v1"}).Ok());
    const std::string hash1 = HeadHash(repo);

    temp.WriteFile("repo/restore.md", "v2\n");
    CHECK(RunGit(RepoPath(repo), {"add", "--", "restore.md"}).Ok());
    CHECK(RunGit(RepoPath(repo), {"commit", "-m", "v2"}).Ok());
    const std::string hash2 = HeadHash(repo);

    temp.WriteFile("repo/staged.md", "staged\n");
    CHECK(RunGit(RepoPath(repo), {"add", "--", "staged.md"}).Ok());

    GitService service;
    CHECK(service.OpenWorkspace(RepoPath(repo)));
    CHECK_EQ(service.RelativePath(filePath), "restore.md");

    std::string error = "sentinel";
    CHECK(service.RestoreFile("restore.md", hash1, &error));
    CHECK(error.empty());
    CHECK_EQ(ReadFile(fs::u8path(filePath)), "v1\n");

    std::vector<CommitInfo> history = service.FileHistory("restore.md", &error);
    CHECK(error.empty());
    CHECK_EQ(history.size(), static_cast<size_t>(3));
    if (history.size() == 3) {
        CHECK(history[0].hash != hash2);
        CHECK_EQ(history[1].hash, hash2);
        CHECK_EQ(history[2].hash, hash1);
        CHECK_EQ(history[0].subject, "restore: restore.md to " + history[2].shortHash);
    }
    CHECK_EQ(TrimAscii(RunGit(RepoPath(repo), {"rev-parse", "HEAD^"}).out), hash2);
    const CommandResult restoreNames =
        RunGit(RepoPath(repo), {"diff-tree", "--no-commit-id", "--name-only", "-r", "HEAD"});
    CHECK_EQ(TrimAscii(restoreNames.out), "restore.md");
    const std::string stagedNames = RunGit(RepoPath(repo), {"diff", "--cached", "--name-only"}).out;
    CHECK(Contains(stagedNames, "staged.md"));
    CHECK(!Contains(stagedNames, "restore.md"));

    error = "sentinel";
    CHECK(service.RestoreFile("restore.md", hash1, &error));
    CHECK(error.empty());
    CHECK_EQ(ReadFile(fs::u8path(filePath)), "v1\n");
    history = service.FileHistory("restore.md", &error);
    CHECK(error.empty());
    CHECK_EQ(history.size(), static_cast<size_t>(3));

    temp.WriteFile("repo/restore.md", "dirty local\n");
    error = "sentinel";
    CHECK(!service.RestoreFile("restore.md", "not-a-hash", &error));
    CHECK(!error.empty());
    CHECK_EQ(ReadFile(fs::u8path(filePath)), "dirty local\n");
    error = "sentinel";
    CHECK(!service.RestoreFile("restore.md", "0000000000000000000000000000000000000000", &error));
    CHECK(!error.empty());
    CHECK_EQ(ReadFile(fs::u8path(filePath)), "dirty local\n");
    error = "sentinel";
    CHECK(!service.RestoreFile("restore.md", initialHash, &error));
    CHECK(!error.empty());
    CHECK_EQ(ReadFile(fs::u8path(filePath)), "dirty local\n");
    history = service.FileHistory("restore.md", &error);
    CHECK(error.empty());
    CHECK_EQ(history.size(), static_cast<size_t>(3));

    error = "sentinel";
    CHECK(service.RestoreFile("restore.md", hash2, &error));
    CHECK(error.empty());
    CHECK_EQ(ReadFile(fs::u8path(filePath)), "v2\n");
    history = service.FileHistory("restore.md", &error);
    CHECK(error.empty());
    CHECK_EQ(history.size(), static_cast<size_t>(4));
    if (history.size() == 4) {
        const std::string expectedShort = history[2].shortHash;
        CHECK_EQ(history[2].hash, hash2);
        CHECK_EQ(history[0].subject, "restore: restore.md to " + expectedShort);
    }

    error = "sentinel";
    CHECK(!service.RestoreFile("../outside.md", hash1, &error));
    CHECK(!error.empty());

    GitService nonRepo;
    error = "sentinel";
    CHECK(!nonRepo.RestoreFile("restore.md", hash1, &error));
    CHECK(!error.empty());
}

void TestNonRepoOperations()
{
    TempDir temp;
    const fs::path dir = temp.CreateDir("not_repo");
    GitService service;
    std::string error = "sentinel";

    CHECK(!service.IsRepo());
    CHECK(!service.HasChanges("note.md"));
    CHECK(!service.SnapshotFile("note.md", &error));
    CHECK(!error.empty());
    error = "sentinel";
    CHECK(!service.CommitFile("note.md", "msg", &error));
    CHECK(!error.empty());
    error = "sentinel";
    CHECK(service.FileHistory("note.md", &error).empty());
    CHECK(!error.empty());
    CHECK(!service.DiffSince("deadbeef", "note.md").Ok());
    error = "sentinel";
    CHECK(!service.RestoreFile("note.md", "deadbeef", &error));
    CHECK(!error.empty());
    CHECK_EQ(service.RelativePath((dir / "note.md").u8string()), "");
}

}  // namespace

int main()
{
    ::setenv("GIT_CONFIG_NOSYSTEM", "1", 1);
    ::setenv("GIT_CONFIG_GLOBAL", "/dev/null", 1);
    ::unsetenv("GIT_AUTHOR_NAME");
    ::unsetenv("GIT_AUTHOR_EMAIL");
    ::unsetenv("GIT_COMMITTER_NAME");
    ::unsetenv("GIT_COMMITTER_EMAIL");
    ::unsetenv("EMAIL");

    TestRunGit();
    TestMissingGitInService();
    TestFindRepoRootAndOpenWorkspace();
    TestInitRepository();
    TestRelativePath();
    TestSnapshotFile();
    TestSnapshotWithoutHead();
    TestCommitFile();
    TestIdentityFallback();
    TestFileHistory();
    TestDiffSince();
    TestRestoreFile();
    TestNonRepoOperations();
    return TEST_MAIN_RESULT();
}
