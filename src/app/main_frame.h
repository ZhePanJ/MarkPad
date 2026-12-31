#pragma once

#include <memory>
#include <string>

#include <wx/frame.h>
#include <wx/fswatcher.h>
#include <wx/timer.h>

#include "app/config_store.h"

class wxCloseEvent;
class wxCommandEvent;
class wxMenu;
class wxSplitterWindow;
class wxTimerEvent;

namespace markpad {

class FileTreePanel;
class HistoryPanel;
class OutlinePanel;
class ReaderPanel;
class ThemedStatusBar;

class MainFrame : public wxFrame {
public:
    MainFrame();
    ~MainFrame() override;

private:
    void BuildMenu();
    void CreateLayout();
    void WireModules();
    void RestoreLastWorkspace();

    void ValidateStartupConfig();
    void ApplyWindowGeometry();
    void RefreshChrome();
    void SyncModeMenu();
    void UpdateMenuStates();
    void SetNotice(const std::string& text);
    void SetStatusField(int field, const wxString& text);
    void SyncGitStatus();
    void WatchWorkspace(const std::string& root);
    void ScheduleExternalRefresh();
    void OnFileSystemEvent(wxFileSystemWatcherEvent& event);
    void OnFsDebounceTimer(wxTimerEvent& event);
    void OpenWorkspacePath(const std::string& path);
    void CaptureLayoutIntoConfig();
    void WriteConfig(bool captureLayout);
    void ApplyHistoryVisibility(bool visible);

    void OnOpenFolder(wxCommandEvent& event);
    void OnRefreshFolder(wxCommandEvent& event);
    void OnSave(wxCommandEvent& event);
    void OnCloseDocument(wxCommandEvent& event);
    void OnExit(wxCommandEvent& event);
    void OnSourceMode(wxCommandEvent& event);
    void OnPreviewMode(wxCommandEvent& event);
    void OnSplitMode(wxCommandEvent& event);
    void OnToggleAutoSnapshot(wxCommandEvent& event);
    void OnToggleHistoryVisible(wxCommandEvent& event);
    void OnAddAnnotation(wxCommandEvent& event);
    void OnManageAnnotations(wxCommandEvent& event);
    void OnAbout(wxCommandEvent& event);
    void OnCloseWindow(wxCloseEvent& event);

    ConfigStore m_configStore;
    AppConfig m_config;
    wxSplitterWindow* m_rootSplitter = nullptr;
    wxSplitterWindow* m_outerSplitter = nullptr;
    wxSplitterWindow* m_innerSplitter = nullptr;
    FileTreePanel* m_fileTree = nullptr;
    ReaderPanel* m_reader = nullptr;
    OutlinePanel* m_outline = nullptr;
    HistoryPanel* m_history = nullptr;
    ThemedStatusBar* m_statusBar = nullptr;
    std::unique_ptr<wxFileSystemWatcher> m_fsWatcher;
    wxTimer m_fsDebounceTimer;
    std::string m_watchedRoot;
    bool m_pendingHistoryRefresh = false;
};

}  // namespace markpad
