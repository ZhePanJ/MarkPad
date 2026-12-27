#include "git/git_service.h"

#include <cctype>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <system_error>
#include <utility>

namespace markpad::git {

namespace {

namespace fs = std::filesystem;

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

std::string TrimNewlines(const std::string& text)
{
    size_t begin = 0;
    while (begin < text.size() && (text[begin] == '\n' || text[begin] == '\r')) {
        ++begin;
    }
    size_t end = text.size();
    while (end > begin && (text[end - 1] == '\n' || text[end - 1] == '\r')) {
        --end;
    }
    return text.substr(begin, end - begin);
}

void SetError(std::string* error, const std::string& message)
{
    if (error) {
        *error = message;
    }
}

std::string ErrorFromResult(const CommandResult& result, const std::string& fallback)
{
    const std::string stderrText = TrimAscii(result.err);
    if (!stderrText.empty()) {
        return stderrText;
    }
    if (!fallback.empty()) {
        return fallback;
    }
    if (!result.started) {
        return "无法执行 git 命令";
    }
    return "git 命令失败（退出码 " + std::to_string(result.exitCode) + "）";
}

CommandResult MakeErrorResult(const std::string& message)
{
    CommandResult result;
    result.started = false;
    result.exitCode = -1;
    result.err = message;
    return result;
}

std::string NormalizePath(const std::string& path)
{
    std::error_code error;
    fs::path input = fs::u8path(path);
    fs::path absolute = fs::absolute(input, error);
    if (error) {
        absolute = input;
    }
    fs::path canonical = fs::weakly_canonical(absolute, error);
    if (error) {
        return absolute.lexically_normal().u8string();
    }
    return canonical.u8string();
}

bool IsValidCommitHash(const std::string& hash)
{
    if (hash.size() < 4 || hash.size() > 64) {
        return false;
    }
    for (const unsigned char ch : hash) {
        if (std::isxdigit(ch) == 0) {
            return false;
        }
    }
    return true;
}

std::string CurrentLocalTimestamp()
{
    const std::time_t now = std::time(nullptr);
    std::tm localTime{};
    ::localtime_r(&now, &localTime);
    char buffer[32] = {};
    std::strftime(buffer, sizeof(buffer), "%Y-%m-%d %H:%M:%S", &localTime);
    return std::string(buffer);
}

}  // namespace

std::string GitService::FindRepoRoot(const std::string& dir) const
{
    if (dir.empty()) {
        return std::string();
    }
    const CommandResult result = RunGit(dir, {"rev-parse", "--show-toplevel"});
    if (!result.Ok()) {
        return std::string();
    }
    return TrimNewlines(result.out);
}

bool GitService::OpenWorkspace(const std::string& dir)
{
    const std::string root = FindRepoRoot(dir);
    if (root.empty()) {
        m_repoRoot.clear();
        return false;
    }
    m_repoRoot = root;
    return true;
}

bool GitService::InitRepository(const std::string& dir, std::string* error)
{
    if (error) {
        error->clear();
    }
    std::error_code fsError;
    if (dir.empty() || !fs::is_directory(fs::u8path(dir), fsError)) {
        SetError(error, "工作区目录不存在");
        return false;
    }

    std::string root = FindRepoRoot(dir);
    if (root.empty()) {
        const CommandResult init = RunGit(dir, {"init"});
        if (!init.Ok()) {
            SetError(error, ErrorFromResult(init, "初始化 Git 仓库失败"));
            return false;
        }
        root = FindRepoRoot(dir);
        if (root.empty()) {
            SetError(error, "初始化 Git 仓库失败");
            return false;
        }
    }

    const CommandResult head = RunGit(root, {"rev-parse", "--verify", "HEAD"});
    if (!head.started) {
        SetError(error, ErrorFromResult(head, "无法检查仓库状态"));
        return false;
    }
    if (head.exitCode != 0) {
        std::vector<std::string> commitArgs;
        AppendIdentityArgs(root, &commitArgs);
        commitArgs.push_back("commit");
        commitArgs.push_back("--allow-empty");
        commitArgs.push_back("-m");
        commitArgs.push_back("chore: initialize repository");
        const CommandResult commit = RunGit(root, commitArgs);
        if (!commit.Ok()) {
            SetError(error, ErrorFromResult(commit, "创建初始提交失败"));
            return false;
        }
    }

    m_repoRoot = root;
    return true;
}

bool GitService::IsRepo() const
{
    return !m_repoRoot.empty();
}

std::string GitService::RepoRoot() const
{
    return m_repoRoot;
}

std::string GitService::CurrentBranch() const
{
    if (m_repoRoot.empty()) {
        return std::string();
    }
    const CommandResult symbolic =
        RunGit(m_repoRoot, {"symbolic-ref", "--quiet", "--short", "HEAD"});
    if (symbolic.Ok()) {
        return TrimNewlines(symbolic.out);
    }
    const CommandResult detached = RunGit(m_repoRoot, {"rev-parse", "--short", "HEAD"});
    if (detached.Ok()) {
        return TrimNewlines(detached.out);
    }
    return std::string();
}

std::string GitService::RelativePath(const std::string& absPath) const
{
    if (m_repoRoot.empty() || absPath.empty()) {
        return std::string();
    }
    const fs::path root = fs::u8path(NormalizePath(m_repoRoot));
    const fs::path target = fs::u8path(NormalizePath(absPath));
    const fs::path relative = target.lexically_relative(root);
    if (relative.empty() || relative.is_absolute()) {
        return std::string();
    }
    for (const fs::path& component : relative) {
        if (component == "..") {
            return std::string();
        }
    }
    if (relative == ".") {
        return std::string();
    }
    return relative.generic_u8string();
}

bool GitService::HasChanges(const std::string& relPath) const
{
    bool changes = false;
    std::string ignored;
    if (!CheckHasChanges(relPath, &changes, &ignored)) {
        return false;
    }
    return changes;
}

bool GitService::SnapshotFile(const std::string& relPath, std::string* error)
{
    if (error) {
        error->clear();
    }
    if (!RequireRepo(error)) {
        return false;
    }
    if (!ValidateRelPath(relPath, error)) {
        return false;
    }
    bool changes = false;
    if (!CheckHasChanges(relPath, &changes, error)) {
        return false;
    }
    if (!changes) {
        if (error) {
            error->clear();
        }
        return true;
    }
    const std::string message = "snapshot: " + relPath + " @ " + CurrentLocalTimestamp();
    return CommitOnlyFile(relPath, message, error);
}

bool GitService::CommitFile(const std::string& relPath, const std::string& message,
                            std::string* error)
{
    if (error) {
        error->clear();
    }
    if (!RequireRepo(error)) {
        return false;
    }
    if (!ValidateRelPath(relPath, error)) {
        return false;
    }
    const std::string trimmedMessage = TrimAscii(message);
    if (trimmedMessage.empty()) {
        SetError(error, "提交信息不能为空");
        return false;
    }
    bool changes = false;
    if (!CheckHasChanges(relPath, &changes, error)) {
        return false;
    }
    if (!changes) {
        SetError(error, "没有需要提交的修改");
        return false;
    }
    return CommitOnlyFile(relPath, trimmedMessage, error);
}

std::vector<CommitInfo> GitService::FileHistory(const std::string& relPath,
                                                std::string* error) const
{
    if (error) {
        error->clear();
    }
    if (!RequireRepo(error)) {
        return {};
    }
    if (!ValidateRelPath(relPath, error)) {
        return {};
    }
    const CommandResult result = RunGit(
        m_repoRoot,
        {"log", "--follow", "--no-color", "--format=%H%x1f%h%x1f%aI%x1f%s", "--", relPath});
    if (!result.Ok()) {
        SetError(error, ErrorFromResult(result, "读取文件历史失败"));
        return {};
    }

    std::vector<CommitInfo> commits;
    size_t start = 0;
    while (start < result.out.size()) {
        size_t end = result.out.find('\n', start);
        if (end == std::string::npos) {
            end = result.out.size();
        }
        std::string line = result.out.substr(start, end - start);
        start = (end == result.out.size()) ? result.out.size() : end + 1;
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (line.empty()) {
            continue;
        }
        const size_t first = line.find('\x1f');
        const size_t second =
            first == std::string::npos ? std::string::npos : line.find('\x1f', first + 1);
        const size_t third =
            second == std::string::npos ? std::string::npos : line.find('\x1f', second + 1);
        if (first == std::string::npos || second == std::string::npos ||
            third == std::string::npos) {
            continue;
        }
        CommitInfo info;
        info.hash = line.substr(0, first);
        info.shortHash = line.substr(first + 1, second - first - 1);
        info.date = line.substr(second + 1, third - second - 1);
        info.subject = line.substr(third + 1);
        commits.push_back(std::move(info));
    }
    return commits;
}

CommandResult GitService::DiffSince(const std::string& commitHash,
                                    const std::string& relPath) const
{
    if (m_repoRoot.empty()) {
        return MakeErrorResult("未打开 Git 仓库");
    }
    std::string validationError;
    if (!ValidateRelPath(relPath, &validationError)) {
        return MakeErrorResult(validationError);
    }
    if (!IsValidCommitHash(commitHash)) {
        return MakeErrorResult("无效的提交哈希");
    }
    return RunGit(m_repoRoot, {"diff", "--no-color", commitHash, "--", relPath});
}

bool GitService::RestoreFile(const std::string& relPath, const std::string& commitHash,
                             std::string* error)
{
    if (error) {
        error->clear();
    }
    if (!RequireRepo(error)) {
        return false;
    }
    if (!ValidateRelPath(relPath, error)) {
        return false;
    }
    if (!IsValidCommitHash(commitHash)) {
        SetError(error, "无效的提交哈希");
        return false;
    }

    const CommandResult show = RunGit(m_repoRoot, {"show", commitHash + ":" + relPath});
    if (!show.Ok()) {
        SetError(error, ErrorFromResult(show, "读取历史版本失败"));
        return false;
    }

    const fs::path target = fs::u8path(m_repoRoot) / fs::u8path(relPath);
    std::error_code fsError;
    fs::create_directories(target.parent_path(), fsError);
    if (fsError) {
        SetError(error, "无法创建目录：" + fsError.message());
        return false;
    }
    std::ofstream out(target, std::ios::binary | std::ios::trunc);
    if (!out) {
        SetError(error, "无法写入文件：" + relPath);
        return false;
    }
    out.write(show.out.data(), static_cast<std::streamsize>(show.out.size()));
    out.close();
    if (!out) {
        SetError(error, "写入文件失败：" + relPath);
        return false;
    }

    bool changes = false;
    if (!CheckHasChanges(relPath, &changes, error)) {
        return false;
    }
    if (!changes) {
        if (error) {
            error->clear();
        }
        return true;
    }
    const std::string shortHash = ShortHashFor(commitHash);
    return CommitOnlyFile(relPath, "restore: " + relPath + " to " + shortHash, error);
}

bool GitService::RequireRepo(std::string* error) const
{
    if (m_repoRoot.empty()) {
        SetError(error, "未打开 Git 仓库");
        return false;
    }
    return true;
}

bool GitService::ValidateRelPath(const std::string& relPath, std::string* error) const
{
    if (relPath.empty()) {
        SetError(error, "文件路径不能为空");
        return false;
    }
    if (relPath.find('\0') != std::string::npos) {
        SetError(error, "文件路径无效");
        return false;
    }
    fs::path relative = fs::u8path(relPath);
    if (relative.is_absolute()) {
        SetError(error, "文件路径必须位于仓库内");
        return false;
    }
    relative = relative.lexically_normal();
    if (relative.empty() || relative == ".") {
        SetError(error, "文件路径无效");
        return false;
    }
    for (const fs::path& component : relative) {
        if (component == "..") {
            SetError(error, "文件路径必须位于仓库内");
            return false;
        }
    }
    return true;
}

bool GitService::CheckHasChanges(const std::string& relPath, bool* changes,
                                 std::string* error) const
{
    if (changes) {
        *changes = false;
    }
    if (!RequireRepo(error)) {
        return false;
    }
    if (!ValidateRelPath(relPath, error)) {
        return false;
    }

    const CommandResult diff = RunGit(m_repoRoot, {"diff", "--quiet", "HEAD", "--", relPath});
    if (!diff.started) {
        SetError(error, ErrorFromResult(diff, "无法检查文件状态"));
        return false;
    }
    if (diff.exitCode == 1) {
        if (changes) {
            *changes = true;
        }
        return true;
    }
    if (diff.exitCode != 0) {
        const CommandResult head = RunGit(m_repoRoot, {"rev-parse", "--verify", "HEAD"});
        if (!head.started) {
            SetError(error, ErrorFromResult(head, "无法检查仓库状态"));
            return false;
        }
        if (head.exitCode != 0) {
            const CommandResult status = RunGit(
                m_repoRoot,
                {"status", "--porcelain", "--untracked-files=all", "--", relPath});
            if (!status.Ok()) {
                SetError(error, ErrorFromResult(status, "无法检查文件状态"));
                return false;
            }
            if (changes) {
                *changes = !TrimAscii(status.out).empty();
            }
            return true;
        }
        SetError(error, ErrorFromResult(diff, "无法检查文件状态"));
        return false;
    }

    const CommandResult status = RunGit(
        m_repoRoot, {"status", "--porcelain", "--untracked-files=all", "--", relPath});
    if (!status.Ok()) {
        SetError(error, ErrorFromResult(status, "无法检查文件状态"));
        return false;
    }
    const std::string statusText = TrimAscii(status.out);
    if (changes) {
        *changes = statusText.rfind("??", 0) == 0;
    }
    return true;
}

bool GitService::CommitOnlyFile(const std::string& relPath, const std::string& message,
                                std::string* error)
{
    const CommandResult add = RunGit(m_repoRoot, {"add", "--", relPath});
    if (!add.Ok()) {
        SetError(error, ErrorFromResult(add, "暂存文件失败"));
        return false;
    }

    std::vector<std::string> commitArgs;
    AppendIdentityArgs(m_repoRoot, &commitArgs);
    commitArgs.push_back("commit");
    commitArgs.push_back("-m");
    commitArgs.push_back(message);
    commitArgs.push_back("--");
    commitArgs.push_back(relPath);
    const CommandResult commit = RunGit(m_repoRoot, commitArgs);
    if (!commit.Ok()) {
        SetError(error, ErrorFromResult(commit, "提交失败"));
        return false;
    }
    if (error) {
        error->clear();
    }
    return true;
}

void GitService::AppendIdentityArgs(const std::string& repoDir,
                                    std::vector<std::string>* args) const
{
    const auto hasConfig = [&repoDir](const std::string& key) {
        const CommandResult result = RunGit(repoDir, {"config", "--get", key});
        return result.Ok() && !TrimAscii(result.out).empty();
    };
    if (!hasConfig("user.name")) {
        args->push_back("-c");
        args->push_back("user.name=MarkPad");
    }
    if (!hasConfig("user.email")) {
        args->push_back("-c");
        args->push_back("user.email=markpad@localhost");
    }
}

std::string GitService::ShortHashFor(const std::string& commitHash) const
{
    const CommandResult result = RunGit(m_repoRoot, {"rev-parse", "--short", commitHash});
    if (result.Ok()) {
        const std::string shortHash = TrimNewlines(result.out);
        if (!shortHash.empty()) {
            return shortHash;
        }
    }
    return commitHash.substr(0, commitHash.size() < 7 ? commitHash.size() : 7);
}

}  // namespace markpad::git
