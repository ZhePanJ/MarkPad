#pragma once

#include <functional>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include <wx/window.h>

#include "workspace/workspace_model.h"

class wxBoxSizer;

namespace markpad::ui {
class IconButton;
class PaintPanel;
}

namespace markpad {

struct FileTreeRow {
    std::string path;
    std::string name;
    bool isDirectory = false;
    bool placeholder = false;
    bool expanded = false;
    int depth = 0;
    int fileCount = 0;
};

class FileTreeView;

class FileTreePanel : public wxWindow {
public:
    explicit FileTreePanel(wxWindow* parent);

    bool OpenWorkspace(const std::string& rootDir); // 扫描失败弹错误并返回 false
    void Refresh();                                  // 重新扫描当前工作区，尽量保留展开状态
    bool RefreshFromExternalChange();                // 静默重扫；仅在工作区结构变化时返回 true
    std::string WorkspaceRoot() const;               // 无工作区返回 ""
    void SetActiveFile(const std::string& path);     // 选中并展开到指定 Markdown 文件；不在工作区内则忽略
    void SetGitStatus(bool connected, const std::string& branch);

    std::function<void(const std::string& path)> onFileSelected; // 用户点击 Markdown 文件
    std::function<void(const std::string& text)> onStatusMessage;
    std::function<void()> onOpenFolderRequested;
    std::function<void()> onRefreshRequested;

private:
    bool RescanWorkspace(bool showError);
    void RebuildRows();
    void AppendRows(const WorkspaceEntry& entry, int depth);
    void HandleRowClick(const FileTreeRow& row);
    void ToggleDirectory(const std::string& path);
    void PromptNewMarkdownFile();
    void PromptNewFolder();
    bool CreateFolder(const std::string& parentDir, const std::string& name,
                      std::string& createdPath, std::string& error);
    bool CreateMarkdownFile(const std::string& parentDir, const std::string& name,
                            std::string& createdPath, std::string& error);
    std::string CurrentTargetDirectory();
    void SetTargetDirectory(const std::string& path);
    void ExpandDirectory(const std::string& path);
    bool LocateMarkdownFile(const std::string& path, std::string& canonicalPath,
                            std::set<std::string>& ancestorDirs) const;
    void UpdateChrome();
    void EnsureActiveVisible();

    FileTreeView* m_view = nullptr;
    ui::PaintPanel* m_header = nullptr;
    ui::PaintPanel* m_workspaceRow = nullptr;
    ui::PaintPanel* m_footer = nullptr;
    ui::IconButton* m_newFileButton = nullptr;
    ui::IconButton* m_newFolderButton = nullptr;
    ui::IconButton* m_refreshButton = nullptr;

    std::optional<WorkspaceEntry> m_workspace;
    std::string m_workspaceRoot;
    std::string m_activeFile;
    std::string m_targetDir;
    std::set<std::string> m_expandedDirs;
    std::vector<FileTreeRow> m_rows;
    bool m_gitConnected = false;
    std::string m_gitBranch;
};

}  // namespace markpad
