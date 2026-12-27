#pragma once

#include <string>
#include <vector>

#include "git/git_client.h"

namespace markpad::git {

struct CommitInfo {
    std::string hash;
    std::string shortHash;
    std::string date;     // ISO 8601
    std::string subject;  // 提交信息首行
};

class GitService {
public:
    // 仓库
    std::string FindRepoRoot(const std::string& dir) const;  // 空串 = 不在仓库中
    bool OpenWorkspace(const std::string& dir);              // 设置当前仓库根目录，返回是否找到仓库
    bool InitRepository(const std::string& dir, std::string* error);  // git init + 空初始提交
    bool IsRepo() const;
    std::string RepoRoot() const;
    std::string CurrentBranch() const;  // 当前分支或分离头指针短哈希；无仓库返回 ""
    std::string RelativePath(const std::string& absPath) const;  // 相对仓库根；不在仓库内返回 ""

    // 针对单个文件的提交/历史/对比/还原（relPath 为相对仓库根路径）
    bool HasChanges(const std::string& relPath) const;
    bool SnapshotFile(const std::string& relPath, std::string* error);  // 内容无变化时视为成功且不提交
    bool CommitFile(const std::string& relPath, const std::string& message, std::string* error);
    std::vector<CommitInfo> FileHistory(const std::string& relPath, std::string* error) const;
    CommandResult DiffSince(const std::string& commitHash, const std::string& relPath) const;
    bool RestoreFile(const std::string& relPath, const std::string& commitHash, std::string* error);

private:
    bool RequireRepo(std::string* error) const;
    bool ValidateRelPath(const std::string& relPath, std::string* error) const;
    bool CheckHasChanges(const std::string& relPath, bool* changes, std::string* error) const;
    bool CommitOnlyFile(const std::string& relPath, const std::string& message,
                        std::string* error);
    void AppendIdentityArgs(const std::string& repoDir, std::vector<std::string>* args) const;
    std::string ShortHashFor(const std::string& commitHash) const;

    std::string m_repoRoot;
};

}  // namespace markpad::git
