#pragma once

#include <functional>
#include <string>
#include <vector>

#include <wx/window.h>

#include "git/git_service.h"

class wxBoxSizer;
class wxCommandEvent;
class wxPanel;
class wxStyledTextCtrl;
class wxTextCtrl;

namespace markpad::ui {
class IconButton;
class PaintPanel;
class StyledButton;
class ToggleSwitch;
}

namespace markpad {

class HistoryListView;

class HistoryPanel : public wxWindow {
public:
    explicit HistoryPanel(wxWindow* parent);

    void SetWorkspace(const std::string& rootDir);
    void SetDocument(const std::string& absPath);
    void SetAutoSnapshotEnabled(bool enabled);
    bool IsAutoSnapshotEnabled() const;
    void OnDocumentSaved(const std::string& absPath);
    void Refresh();
    void InitRepositoryAndEnable();

    bool IsRepositoryReady() const;
    std::string CurrentBranch() const { return m_branch; }

    std::function<bool()> confirmDiscardUnsaved;
    std::function<void()> onRestoreCompleted;
    std::function<void(const std::string& text)> onStatusMessage;
    std::function<void(bool)> onAutoSnapshotToggled;
    std::function<void()> onHistoryCollapseRequested;
    std::function<void()> onRepositoryStateChanged;

private:
    enum class PanelState { NoWorkspace, Enabled, Disabled, Unavailable };
    enum class DiffMode { None, View, Empty };

    void ConfigureDiffView();
    void PopulateList();
    void UpdateControls();
    void UpdateDiff();
    void SetDiffPlain(const std::string& text);
    void SetDiffStyled(const std::string& diffText);
    void SetDiffEmpty();
    void RefreshDiffStats();
    void ShowDiffViews(bool showView, bool showEmpty);
    void ShowState(const std::string& message, bool showInitButton);
    void ShowContent();
    void SetErrorBanner(const std::string& message);
    void ClearErrorBanner();
    void Notify(const std::string& text);
    void UpdateBranchAndNotify();
    void CommitFromInput();
    bool CanCommitCurrent() const;
    bool CanRestoreSelected() const;
    long FindCommitIndex(const std::string& hash) const;

    void OnCommit(wxCommandEvent& event);
    void OnRestore(wxCommandEvent& event);
    void OnInitRepository(wxCommandEvent& event);
    void OnHistorySelected(const std::string& hash);

    markpad::git::GitService m_git;
    PanelState m_state = PanelState::NoWorkspace;
    std::string m_workspaceDir;
    std::string m_unavailableReason;
    std::string m_currentDocument;
    std::string m_relPath;
    std::string m_selectedHash;
    std::string m_branch;
    std::vector<markpad::git::CommitInfo> m_commits;
    bool m_autoSnapshotEnabled = true;
    bool m_updating = false;
    bool m_lastReportedReady = false;
    std::string m_lastReportedBranch;

    std::string m_errorMessage;
    std::string m_stateMessage;
    bool m_stateShowInit = false;
    int m_addedLines = 0;
    int m_removedLines = 0;
    DiffMode m_diffMode = DiffMode::None;

    wxBoxSizer* m_outerSizer = nullptr;
    wxBoxSizer* m_contentSizer = nullptr;
    ui::PaintPanel* m_header = nullptr;
    ui::PaintPanel* m_commitInputWrap = nullptr;
    wxTextCtrl* m_commitInput = nullptr;
    ui::StyledButton* m_commitButton = nullptr;
    ui::ToggleSwitch* m_autoToggle = nullptr;
    ui::IconButton* m_collapseButton = nullptr;
    ui::PaintPanel* m_errorBar = nullptr;
    ui::PaintPanel* m_statePanel = nullptr;
    ui::StyledButton* m_initButton = nullptr;
    ui::PaintPanel* m_listHeader = nullptr;
    HistoryListView* m_historyList = nullptr;
    ui::PaintPanel* m_diffPanel = nullptr;
    ui::PaintPanel* m_diffHeader = nullptr;
    ui::StyledButton* m_restoreButton = nullptr;
    ui::PaintPanel* m_diffBody = nullptr;
    ui::PaintPanel* m_diffEmpty = nullptr;
    wxStyledTextCtrl* m_diffView = nullptr;
};

}  // namespace markpad
