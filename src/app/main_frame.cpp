#include "app/main_frame.h"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <string>
#include <system_error>

#include <wx/dcbuffer.h>
#include <wx/dcgraph.h>
#include <wx/dirdlg.h>
#include <wx/display.h>
#include <wx/filename.h>
#include <wx/fswatcher.h>
#include <wx/menu.h>
#include <wx/msgdlg.h>
#include <wx/sizer.h>
#include <wx/splitter.h>
#include <wx/statusbr.h>
#include <wx/stdpaths.h>
#include <wx/string.h>

#include "git/history_panel.h"
#include "outline/outline_panel.h"
#include "reader/reader_panel.h"
#include "ui/styled_splitter.h"
#include "ui/theme.h"
#include "workspace/file_tree_panel.h"

namespace markpad {

namespace {

namespace fs = std::filesystem;

constexpr int ID_OpenFolder = wxID_HIGHEST + 200;
constexpr int ID_RefreshFolder = wxID_HIGHEST + 201;
constexpr int ID_CloseDocument = wxID_HIGHEST + 202;
constexpr int ID_ModeSource = wxID_HIGHEST + 203;
constexpr int ID_ModePreview = wxID_HIGHEST + 204;
constexpr int ID_ModeSplit = wxID_HIGHEST + 205;
constexpr int ID_About = wxID_HIGHEST + 206;
constexpr int ID_ToggleAutoSnapshot = wxID_HIGHEST + 207;
constexpr int ID_ToggleHistoryVisible = wxID_HIGHEST + 208;
constexpr int ID_AddAnnotation = wxID_HIGHEST + 209;
constexpr int ID_ManageAnnotations = wxID_HIGHEST + 210;
constexpr int kFsDebounceTimerId = wxID_HIGHEST + 300;
constexpr int kFsDebounceMs = 300;

constexpr int kMinFrameWidth = 600;
constexpr int kMinFrameHeight = 400;
constexpr int kMaxFrameWidth = 10000;
constexpr int kMaxFrameHeight = 10000;
constexpr int kMinSideWidth = 100;
constexpr int kMaxSideWidth = 800;
constexpr int kMinCenterWidth = 200;
constexpr int kMinHistoryHeight = 50;
constexpr int kMaxHistoryHeight = 2000;

std::string ConfigFilePath()
{
    const wxString dir = wxStandardPaths::Get().GetUserDataDir();
    if (dir.empty()) {
        return "config.ini";
    }
    return wxFileName(dir, wxString("config.ini")).GetFullPath().utf8_string();
}

std::string FileDisplayName(const std::string& path)
{
    if (path.empty()) {
        return std::string();
    }
    const std::string name = fs::u8path(path).filename().u8string();
    return name.empty() ? path : name;
}

const char* ModeLabel(ReaderMode mode)
{
    switch (mode) {
    case ReaderMode::Source: return "源码";
    case ReaderMode::Preview: return "预览";
    case ReaderMode::Split: return "分栏";
    }
    return "预览";
}

}  // namespace

class ThemedStatusBar : public wxStatusBar {
public:
    explicit ThemedStatusBar(wxWindow* parent)
        : wxStatusBar(parent, wxID_ANY, wxSTB_DEFAULT_STYLE)
    {
        SetFieldsCount(3);
        SetBackgroundStyle(wxBG_STYLE_PAINT);
        SetMinHeight(28);
        Bind(wxEVT_PAINT, &ThemedStatusBar::OnPaint, this);
        Bind(wxEVT_SIZE, [this](wxSizeEvent& event) {
            event.Skip();
            Refresh();
        });
    }

    void SetFieldText(int field, const wxString& text)
    {
        if (field < 0 || field >= 3) {
            return;
        }
        if (m_fields[static_cast<size_t>(field)] == text) {
            return;
        }
        m_fields[static_cast<size_t>(field)] = text;
        Refresh();
    }

private:
    static bool IsWarningText(const wxString& text)
    {
        return text.Contains(wxString::FromUTF8("失败")) ||
               text.Contains(wxString::FromUTF8("不能")) ||
               text.Contains(wxString::FromUTF8("无法")) ||
               text.Contains(wxString::FromUTF8("错误")) ||
               text.Contains(wxString::FromUTF8("不可用")) ||
               text.Contains(wxString::FromUTF8("无效"));
    }

    void OnPaint(wxPaintEvent&)
    {
        wxAutoBufferedPaintDC dc(this);
        dc.SetBackground(wxBrush(ui::HeaderBg));
        dc.Clear();
        wxGCDC gcdc(dc);
        const wxSize size = GetClientSize();
        gcdc.SetPen(wxPen(ui::Border, 1));
        gcdc.DrawLine(0, 0, size.x, 0);

        const wxFont normalFont = ui::UiFont(11.0);
        const wxFont centerFont = ui::UiFont(11.0, wxFONTWEIGHT_MEDIUM);
        const wxString centerText = m_fields[1];
        const double centerWidth =
            std::max(150.0, ui::TextWidth(gcdc, centerText, centerFont) + 16.0);
        const double centerX = (size.x - centerWidth) / 2.0;
        const double gap = 7.0;
        const double leftX = 14.0;
        const double leftWidth = std::max(0.0, centerX - gap - leftX);
        const double rightX = centerX + centerWidth + gap;
        const double rightWidth = std::max(0.0, size.x - 14.0 - rightX);

        ui::DrawText(gcdc, m_fields[0], leftX, 0, leftWidth, size.y, normalFont,
                     wxColour(0x7C, 0x88, 0x9B), wxALIGN_LEFT, true);
        ui::DrawText(gcdc, centerText, centerX, 0, centerWidth, size.y, centerFont,
                     wxColour(0x5E, 0x6C, 0x82), wxALIGN_CENTRE_HORIZONTAL, true);

        const wxString notice = m_fields[2];
        if (!notice.empty() && rightWidth > 16.0) {
            const bool warning = IsWarningText(notice);
            const double available = std::max(0.0, rightWidth - 14.0);
            const wxString shown = ui::Ellipsize(gcdc, notice, normalFont, available);
            const double textWidth = std::min(ui::TextWidth(gcdc, shown, normalFont), available);
            const double textX = rightX + rightWidth - textWidth;
            const double centerY = size.y / 2.0;
            wxGraphicsContext* gc = gcdc.GetGraphicsContext();
            if (gc) {
                gc->SetBrush(wxBrush(warning ? ui::Warning : ui::Success));
                gc->SetPen(*wxTRANSPARENT_PEN);
                gc->DrawEllipse(textX - 11.0, centerY - 3.0, 6.0, 6.0);
            }
            ui::DrawText(gcdc, shown, textX, 0, textWidth + 1.0, size.y, normalFont,
                         warning ? ui::Warning : wxColour(0x7C, 0x88, 0x9B), wxALIGN_LEFT, false);
        }
    }

    std::array<wxString, 3> m_fields;
};

MainFrame::MainFrame()
    : wxFrame(nullptr, wxID_ANY, wxString("MarkPad"), wxDefaultPosition, wxDefaultSize)
    , m_configStore(ConfigFilePath())
    , m_fsDebounceTimer(this, kFsDebounceTimerId)
{
    m_config = m_configStore.Load();
    ValidateStartupConfig();
    ApplyWindowGeometry();

    BuildMenu();
    m_statusBar = new ThemedStatusBar(this);
    SetStatusBar(m_statusBar);
    int widths[3] = {-3, 150, -2};
    SetStatusWidths(3, widths);

    CreateLayout();
    WireModules();

    Bind(wxEVT_FSWATCHER, &MainFrame::OnFileSystemEvent, this);
    Bind(wxEVT_TIMER, &MainFrame::OnFsDebounceTimer, this, kFsDebounceTimerId);

    Bind(wxEVT_MENU, &MainFrame::OnOpenFolder, this, ID_OpenFolder);
    Bind(wxEVT_MENU, &MainFrame::OnRefreshFolder, this, ID_RefreshFolder);
    Bind(wxEVT_MENU, &MainFrame::OnSave, this, wxID_SAVE);
    Bind(wxEVT_MENU, &MainFrame::OnCloseDocument, this, ID_CloseDocument);
    Bind(wxEVT_MENU, &MainFrame::OnExit, this, wxID_EXIT);
    Bind(wxEVT_MENU, &MainFrame::OnSourceMode, this, ID_ModeSource);
    Bind(wxEVT_MENU, &MainFrame::OnPreviewMode, this, ID_ModePreview);
    Bind(wxEVT_MENU, &MainFrame::OnSplitMode, this, ID_ModeSplit);
    Bind(wxEVT_MENU, &MainFrame::OnToggleAutoSnapshot, this, ID_ToggleAutoSnapshot);
    Bind(wxEVT_MENU, &MainFrame::OnToggleHistoryVisible, this, ID_ToggleHistoryVisible);
    Bind(wxEVT_MENU, &MainFrame::OnAddAnnotation, this, ID_AddAnnotation);
    Bind(wxEVT_MENU, &MainFrame::OnManageAnnotations, this, ID_ManageAnnotations);
    Bind(wxEVT_MENU, &MainFrame::OnAbout, this, ID_About);
    Bind(wxEVT_MENU, &MainFrame::OnAbout, this, wxID_ABOUT);
    Bind(wxEVT_CLOSE_WINDOW, &MainFrame::OnCloseWindow, this);

    m_history->SetAutoSnapshotEnabled(m_config.autoSnapshot);
    m_reader->SetMode(ReaderMode::Preview);
    RefreshChrome();
    CallAfter([this]() {
        m_fsWatcher = std::make_unique<wxFileSystemWatcher>();
        m_fsWatcher->SetOwner(this);
        RestoreLastWorkspace();
    });
}

MainFrame::~MainFrame()
{
    m_fsDebounceTimer.Stop();
    if (m_fsWatcher) {
        m_fsWatcher->SetOwner(nullptr);
        m_fsWatcher->RemoveAll();
        m_fsWatcher.reset();
    }
}

void MainFrame::BuildMenu()
{
    auto* menuBar = new wxMenuBar();

    auto* fileMenu = new wxMenu();
    fileMenu->Append(ID_OpenFolder, wxString::FromUTF8("打开文件夹…\tCtrl+O"));
    fileMenu->Append(ID_RefreshFolder, wxString::FromUTF8("刷新目录"));
    fileMenu->AppendSeparator();
    fileMenu->Append(wxID_SAVE, wxString::FromUTF8("保存\tCtrl+S"));
    fileMenu->Append(ID_CloseDocument, wxString::FromUTF8("关闭文档\tCtrl+Shift+W"));
    fileMenu->AppendSeparator();
    fileMenu->Append(wxID_EXIT, wxString::FromUTF8("退出\tCtrl+Q"));
    menuBar->Append(fileMenu, wxString::FromUTF8("文件"));

    auto* viewMenu = new wxMenu();
    viewMenu->AppendRadioItem(ID_ModeSource, wxString::FromUTF8("源码模式\tCtrl+1"));
    viewMenu->AppendRadioItem(ID_ModePreview, wxString::FromUTF8("预览模式\tCtrl+2"));
    viewMenu->AppendRadioItem(ID_ModeSplit, wxString::FromUTF8("分栏模式\tCtrl+3"));
    viewMenu->Check(ID_ModePreview, true);
    menuBar->Append(viewMenu, wxString::FromUTF8("视图"));

    auto* annotationMenu = new wxMenu();
    annotationMenu->Append(ID_AddAnnotation, wxString::FromUTF8("添加标注…\tCtrl+Shift+A"));
    annotationMenu->Append(ID_ManageAnnotations, wxString::FromUTF8("查看标注…"));
    menuBar->Append(annotationMenu, wxString::FromUTF8("标注"));

    auto* versionMenu = new wxMenu();
    versionMenu->AppendCheckItem(ID_ToggleAutoSnapshot, wxString::FromUTF8("保存时自动快照"));
    versionMenu->AppendCheckItem(ID_ToggleHistoryVisible, wxString::FromUTF8("显示版本历史"));
    versionMenu->Check(ID_ToggleAutoSnapshot, m_config.autoSnapshot);
    versionMenu->Check(ID_ToggleHistoryVisible, m_config.historyVisible);
    menuBar->Append(versionMenu, wxString::FromUTF8("版本管理"));

    auto* helpMenu = new wxMenu();
    helpMenu->Append(ID_About, wxString::FromUTF8("关于 MarkPad"));
    menuBar->Append(helpMenu, wxString::FromUTF8("帮助"));

    SetMenuBar(menuBar);
}

void MainFrame::CreateLayout()
{
    m_rootSplitter = new ui::StyledSplitter(this);
    m_outerSplitter = new ui::StyledSplitter(m_rootSplitter);
    m_fileTree = new FileTreePanel(m_outerSplitter);
    m_innerSplitter = new ui::StyledSplitter(m_outerSplitter);
    m_reader = new ReaderPanel(m_innerSplitter);
    m_outline = new OutlinePanel(m_innerSplitter);
    m_history = new HistoryPanel(m_rootSplitter);

    auto* sizer = new wxBoxSizer(wxVERTICAL);
    sizer->Add(m_rootSplitter, 1, wxEXPAND);
    SetSizer(sizer);

    m_outerSplitter->SetMinimumPaneSize(kMinSideWidth);
    m_innerSplitter->SetMinimumPaneSize(kMinSideWidth);
    m_outerSplitter->SplitVertically(m_fileTree, m_innerSplitter, m_config.leftWidth);
    m_innerSplitter->SplitVertically(m_reader, m_outline, -m_config.rightWidth);
    m_outerSplitter->SetSashGravity(0.0);
    m_innerSplitter->SetSashGravity(1.0);

    m_rootSplitter->SetMinimumPaneSize(kMinHistoryHeight);
    m_rootSplitter->SetSashGravity(1.0);
    if (m_config.historyVisible) {
        m_history->Show();
        m_rootSplitter->SplitHorizontally(m_outerSplitter, m_history, -m_config.historyHeight);
    } else {
        m_rootSplitter->Initialize(m_outerSplitter);
        m_history->Hide();
    }
    Layout();
}

void MainFrame::WireModules()
{
    m_fileTree->onOpenFolderRequested = [this]() {
        wxCommandEvent event;
        OnOpenFolder(event);
    };
    m_fileTree->onRefreshRequested = [this]() {
        wxCommandEvent event;
        OnRefreshFolder(event);
    };
    m_fileTree->onFileSelected = [this](const std::string& path) {
        if (!m_reader->OpenDocument(path)) {
            m_fileTree->SetActiveFile(m_reader->CurrentPath());
        }
    };
    m_fileTree->onStatusMessage = [this](const std::string& text) {
        SetNotice(text);
    };

    m_reader->onDocumentOpened = [this](const std::string& path) {
        if (path.empty()) {
            m_fileTree->SetActiveFile("");
        } else {
            m_fileTree->SetActiveFile(path);
            SetNotice("已打开文档：" + FileDisplayName(path));
        }
        m_history->SetDocument(path);
        RefreshChrome();
    };

    m_reader->onDocumentSaved = [this](const std::string& path) {
        SetNotice("已保存：" + FileDisplayName(path));
        RefreshChrome();
        m_history->OnDocumentSaved(path);
    };

    m_reader->onDirtyChanged = [this](bool) { RefreshChrome(); };

    m_reader->onOutlineChanged = [this](const std::vector<Heading>& outline) {
        m_outline->SetOutline(outline);
    };

    m_reader->onActiveHeadingChanged = [this](const std::string& id) {
        m_outline->SetActiveHeading(id);
    };

    m_reader->onModeChanged = [this](ReaderMode) { RefreshChrome(); };

    m_outline->onHeadingSelected = [this](const std::string& id) {
        m_reader->ScrollToHeading(id);
    };

    m_history->confirmDiscardUnsaved = [this]() {
        if (!m_reader->HasUnsavedChanges()) {
            return true;
        }
        wxMessageDialog dialog(
            this, wxString::FromUTF8("当前文档有未保存的修改，还原将放弃这些修改，是否继续？"),
            wxString::FromUTF8("还原版本"), wxYES_NO | wxICON_WARNING);
        dialog.SetYesNoLabels(wxString::FromUTF8("放弃修改"), wxString::FromUTF8("取消"));
        return dialog.ShowModal() == wxID_YES;
    };
    m_history->onRestoreCompleted = [this]() {
        m_reader->ReloadFromDisk();
        RefreshChrome();
    };
    m_history->onStatusMessage = [this](const std::string& text) { SetNotice(text); };
    m_history->onAutoSnapshotToggled = [this](bool enabled) {
        m_config.autoSnapshot = enabled;
        WriteConfig(false);
        UpdateMenuStates();
    };
    m_history->onHistoryCollapseRequested = [this]() {
        ApplyHistoryVisibility(false);
        WriteConfig(false);
        UpdateMenuStates();
    };
    m_history->onRepositoryStateChanged = [this]() { SyncGitStatus(); };
    SyncGitStatus();
}

void MainFrame::RestoreLastWorkspace()
{
    if (m_config.lastWorkspace.empty()) {
        return;
    }
    const std::string workspace = m_config.lastWorkspace;
    std::error_code ec;
    if (!fs::is_directory(fs::u8path(workspace), ec) || ec) {
        m_config.lastWorkspace.clear();
        WriteConfig(false);
        return;
    }
    if (!m_fileTree->OpenWorkspace(workspace)) {
        m_config.lastWorkspace.clear();
        WriteConfig(false);
        return;
    }
    m_config.lastWorkspace = m_fileTree->WorkspaceRoot();
    m_reader->SetWorkspaceRoot(m_config.lastWorkspace);
    WatchWorkspace(m_config.lastWorkspace);
    SetNotice("已打开工作区：" + m_config.lastWorkspace);
    m_history->SetWorkspace(m_config.lastWorkspace);
    SyncGitStatus();
    RefreshChrome();
}

void MainFrame::ValidateStartupConfig()
{
    const AppConfig defaults;

    const unsigned int displayCount = wxDisplay::GetCount();
    const wxRect primaryClient = displayCount > 0 ? wxDisplay().GetClientArea() : wxRect();

    bool widthValid =
        m_config.frameWidth >= kMinFrameWidth && m_config.frameWidth <= kMaxFrameWidth;
    bool heightValid =
        m_config.frameHeight >= kMinFrameHeight && m_config.frameHeight <= kMaxFrameHeight;
    if (!widthValid) {
        m_config.frameWidth = defaults.frameWidth;
    }
    if (!heightValid) {
        m_config.frameHeight = defaults.frameHeight;
    }

    wxRect targetClient = primaryClient;
    if (m_config.frameX == -1 || m_config.frameY == -1) {
        m_config.frameX = -1;
        m_config.frameY = -1;
    } else if (displayCount > 0) {
        bool titleBarAccessible = false;
        const wxRect frameRect(m_config.frameX, m_config.frameY, m_config.frameWidth,
                               m_config.frameHeight);
        const wxRect titleRect(frameRect.x, frameRect.y, frameRect.width,
                               std::min(32, frameRect.height));
        for (unsigned int i = 0; i < displayCount; ++i) {
            const wxRect clientArea = wxDisplay(i).GetClientArea();
            const wxRect overlap = titleRect.Intersect(clientArea);
            if (overlap.GetWidth() >= 80 && overlap.GetHeight() >= 16) {
                titleBarAccessible = true;
                targetClient = clientArea;
                break;
            }
        }
        if (!titleBarAccessible) {
            m_config.frameX = -1;
            m_config.frameY = -1;
        }
    }

    if (targetClient.GetWidth() > 0 && m_config.frameWidth > targetClient.GetWidth()) {
        m_config.frameWidth =
            std::max(kMinFrameWidth, std::min(defaults.frameWidth, targetClient.GetWidth()));
    }
    if (targetClient.GetHeight() > 0 && m_config.frameHeight > targetClient.GetHeight()) {
        m_config.frameHeight =
            std::max(kMinFrameHeight, std::min(defaults.frameHeight, targetClient.GetHeight()));
    }

    if (m_config.leftWidth < kMinSideWidth || m_config.leftWidth > kMaxSideWidth) {
        m_config.leftWidth = defaults.leftWidth;
    }
    if (m_config.rightWidth < kMinSideWidth || m_config.rightWidth > kMaxSideWidth) {
        m_config.rightWidth = defaults.rightWidth;
    }
    if (m_config.leftWidth + m_config.rightWidth > m_config.frameWidth - kMinCenterWidth) {
        m_config.leftWidth = defaults.leftWidth;
        m_config.rightWidth = defaults.rightWidth;
    }

    if (m_config.historyHeight < kMinHistoryHeight || m_config.historyHeight > kMaxHistoryHeight) {
        m_config.historyHeight = defaults.historyHeight;
    }
    if (m_config.historyHeight > m_config.frameHeight - kMinHistoryHeight) {
        m_config.historyHeight = defaults.historyHeight;
    }
}

void MainFrame::ApplyWindowGeometry()
{
    const wxSize size(m_config.frameWidth, m_config.frameHeight);
    if (m_config.frameX == -1 && m_config.frameY == -1) {
        SetSize(size);
        Centre();
    } else {
        SetSize(m_config.frameX, m_config.frameY, m_config.frameWidth, m_config.frameHeight);
    }
}

void MainFrame::RefreshChrome()
{
    const std::string path = m_reader ? m_reader->CurrentPath() : std::string();
    const bool dirty = m_reader && m_reader->HasUnsavedChanges();
    if (path.empty()) {
        SetTitle(wxString("MarkPad"));
        SetStatusField(0, wxString::FromUTF8("未打开文档"));
    } else {
        const std::string name = FileDisplayName(path);
        wxString title = wxString::FromUTF8(("MarkPad — " + name).c_str());
        if (dirty) {
            title += "*";
        }
        SetTitle(title);

        wxString docStatus = wxString::FromUTF8(("当前文档：" + name).c_str());
        if (dirty) {
            docStatus += wxString::FromUTF8("（● 未保存）");
        }
        SetStatusField(0, docStatus);
    }

    if (m_reader) {
        SetStatusField(1, wxString::FromUTF8(
                             (std::string("模式：") + ModeLabel(m_reader->GetMode())).c_str()));
    }
    SyncModeMenu();
    UpdateMenuStates();
}

void MainFrame::SyncModeMenu()
{
    wxMenuBar* menuBar = GetMenuBar();
    if (!menuBar || !m_reader) {
        return;
    }
    const ReaderMode mode = m_reader->GetMode();
    menuBar->Check(ID_ModeSource, mode == ReaderMode::Source);
    menuBar->Check(ID_ModePreview, mode == ReaderMode::Preview);
    menuBar->Check(ID_ModeSplit, mode == ReaderMode::Split);
}

void MainFrame::UpdateMenuStates()
{
    wxMenuBar* menuBar = GetMenuBar();
    if (!menuBar) {
        return;
    }
    const bool hasDocument = m_reader && !m_reader->CurrentPath().empty();
    const bool hasWorkspace = m_fileTree && !m_fileTree->WorkspaceRoot().empty();
    if (wxMenuItem* item = menuBar->FindItem(wxID_SAVE)) {
        item->Enable(hasDocument);
    }
    if (wxMenuItem* item = menuBar->FindItem(ID_CloseDocument)) {
        item->Enable(hasDocument);
    }
    if (wxMenuItem* item = menuBar->FindItem(ID_AddAnnotation)) {
        item->Enable(hasDocument && m_reader->GetMode() != ReaderMode::Source);
    }
    if (wxMenuItem* item = menuBar->FindItem(ID_ManageAnnotations)) {
        item->Enable(hasDocument);
    }
    if (wxMenuItem* item = menuBar->FindItem(ID_RefreshFolder)) {
        item->Enable(hasWorkspace);
    }
    if (wxMenuItem* item = menuBar->FindItem(ID_ToggleAutoSnapshot)) {
        item->Check(m_config.autoSnapshot);
    }
    if (wxMenuItem* item = menuBar->FindItem(ID_ToggleHistoryVisible)) {
        item->Check(m_config.historyVisible);
    }
}

void MainFrame::SetNotice(const std::string& text)
{
    SetStatusField(2, wxString::FromUTF8(text));
}

void MainFrame::SetStatusField(int field, const wxString& text)
{
    wxFrame::SetStatusText(text, field);
    if (m_statusBar) {
        m_statusBar->SetFieldText(field, text);
    }
}

void MainFrame::SyncGitStatus()
{
    if (!m_fileTree || !m_history) {
        return;
    }
    m_fileTree->SetGitStatus(m_history->IsRepositoryReady(), m_history->CurrentBranch());
}

void MainFrame::WatchWorkspace(const std::string& root)
{
    if (!m_fsWatcher) {
        return;
    }
    m_fsDebounceTimer.Stop();
    m_fsWatcher->RemoveAll();
    m_watchedRoot.clear();
    m_pendingHistoryRefresh = false;
    if (root.empty()) {
        return;
    }
    const wxString rootPath = wxString::FromUTF8(root.data(), root.size());
    const int events = wxFSW_EVENT_CREATE | wxFSW_EVENT_DELETE | wxFSW_EVENT_RENAME |
                       wxFSW_EVENT_MODIFY | wxFSW_EVENT_WARNING;
    if (m_fsWatcher->AddTree(wxFileName(rootPath), events)) {
        m_watchedRoot = root;
    }
}

void MainFrame::ScheduleExternalRefresh()
{
    if (!m_watchedRoot.empty()) {
        m_fsDebounceTimer.StartOnce(kFsDebounceMs);
    }
}

void MainFrame::OnFileSystemEvent(wxFileSystemWatcherEvent& event)
{
    if (event.IsError()) {
        if (event.GetWarningType() == wxFSW_WARNING_OVERFLOW) {
            ScheduleExternalRefresh();
        }
        return;
    }
    if (!m_watchedRoot.empty()) {
        const std::string gitDir = m_watchedRoot + "/.git";
        const std::string path = event.GetPath().GetFullPath().utf8_string();
        const std::string newPath = event.GetNewPath().GetFullPath().utf8_string();
        const auto isGitMetadata = [&gitDir](const std::string& value) {
            return value == gitDir || value.compare(0, gitDir.size() + 1, gitDir + "/") == 0;
        };
        if (isGitMetadata(path) || isGitMetadata(newPath)) {
            m_pendingHistoryRefresh = true;
        }
    }
    ScheduleExternalRefresh();
}

void MainFrame::OnFsDebounceTimer(wxTimerEvent&)
{
    if (!m_fileTree || !m_reader || !m_history || m_fileTree->WorkspaceRoot().empty()) {
        return;
    }
    const bool treeChanged = m_fileTree->RefreshFromExternalChange();
    const ReaderPanel::ExternalReloadResult docResult =
        m_reader->ReloadIfChangedFromDisk();
    const bool docChanged = docResult != ReaderPanel::ExternalReloadResult::NoChange;
    const bool refreshHistory = treeChanged || docChanged || m_pendingHistoryRefresh;
    m_pendingHistoryRefresh = false;
    if (refreshHistory) {
        m_history->Refresh();
        SyncGitStatus();
    }

    if (docResult == ReaderPanel::ExternalReloadResult::Reloaded) {
        SetNotice("检测到外部修改，已自动刷新：" + FileDisplayName(m_reader->CurrentPath()));
        RefreshChrome();
    } else if (docResult == ReaderPanel::ExternalReloadResult::UnsavedLocalEdits) {
        SetNotice("文档已被外部修改，已保留未保存的编辑");
    } else if (docResult == ReaderPanel::ExternalReloadResult::ReadFailed) {
        SetNotice("当前文档已被删除或无法从磁盘读取");
    } else if (treeChanged) {
        SetNotice("检测到外部文件变更，目录已刷新");
        RefreshChrome();
    }
}

void MainFrame::OpenWorkspacePath(const std::string& path)
{
    if (!m_reader->CloseDocument()) {
        return;
    }
    if (!m_fileTree->OpenWorkspace(path)) {
        RefreshChrome();
        return;
    }
    m_config.lastWorkspace = m_fileTree->WorkspaceRoot();
    m_reader->SetWorkspaceRoot(m_config.lastWorkspace);
    WatchWorkspace(m_config.lastWorkspace);
    WriteConfig(false);
    SetNotice("已打开工作区：" + m_config.lastWorkspace);
    m_history->SetWorkspace(m_config.lastWorkspace);
    SyncGitStatus();
    RefreshChrome();
}

void MainFrame::CaptureLayoutIntoConfig()
{
    if (!IsIconized() && !IsMaximized() && !IsFullScreen()) {
        const wxPoint position = GetPosition();
        const wxSize size = GetSize();
        if (size.GetWidth() > 0 && size.GetHeight() > 0) {
            m_config.frameX = position.x;
            m_config.frameY = position.y;
            m_config.frameWidth = size.GetWidth();
            m_config.frameHeight = size.GetHeight();
        }
    }
    if (m_outerSplitter && m_outerSplitter->IsSplit()) {
        const int leftSash = m_outerSplitter->GetSashPosition();
        if (leftSash > 0) {
            m_config.leftWidth = leftSash;
        }
    }
    if (m_innerSplitter && m_innerSplitter->IsSplit()) {
        const int innerWidth = m_innerSplitter->GetSize().GetWidth();
        const int innerSash = m_innerSplitter->GetSashPosition();
        const int rightWidth = innerWidth - innerSash;
        if (innerWidth > 0 && innerSash > 0 && rightWidth > 0) {
            m_config.rightWidth = rightWidth;
        }
    }
    if (m_rootSplitter && m_rootSplitter->IsSplit() && m_history && m_history->IsShown()) {
        int historyHeight = m_history->GetSize().GetHeight();
        if (historyHeight <= 0) {
            const int totalHeight = m_rootSplitter->GetSize().GetHeight();
            const int sash = m_rootSplitter->GetSashPosition();
            if (totalHeight > 0 && sash > 0) {
                historyHeight = totalHeight - sash;
            }
        }
        if (historyHeight > 0) {
            m_config.historyHeight = historyHeight;
        }
    }
    if (m_history) {
        m_config.historyVisible = m_history->IsShown();
    }
    if (m_fileTree) {
        m_config.lastWorkspace = m_fileTree->WorkspaceRoot();
    }
}

void MainFrame::ApplyHistoryVisibility(bool visible)
{
    if (!m_rootSplitter || !m_history) {
        return;
    }
    if (visible) {
        if (!m_rootSplitter->IsSplit()) {
            int height = m_config.historyHeight;
            if (height < kMinHistoryHeight) {
                height = kMinHistoryHeight;
            }
            const int totalHeight = m_rootSplitter->GetSize().GetHeight();
            if (totalHeight > kMinHistoryHeight * 2) {
                const int maxHeight = totalHeight - kMinHistoryHeight;
                if (height > maxHeight) {
                    height = maxHeight;
                }
            }
            m_history->Show();
            m_rootSplitter->SplitHorizontally(m_outerSplitter, m_history, -height);
            m_rootSplitter->SetMinimumPaneSize(kMinHistoryHeight);
            m_rootSplitter->SetSashGravity(1.0);
            m_rootSplitter->UpdateSize();
        } else {
            m_history->Show();
        }
    } else {
        if (m_rootSplitter->IsSplit()) {
            int currentHeight = m_history->GetSize().GetHeight();
            if (currentHeight <= 0) {
                const int totalHeight = m_rootSplitter->GetSize().GetHeight();
                const int sash = m_rootSplitter->GetSashPosition();
                if (totalHeight > 0 && sash > 0) {
                    currentHeight = totalHeight - sash;
                }
            }
            if (currentHeight >= kMinHistoryHeight && currentHeight <= kMaxHistoryHeight) {
                m_config.historyHeight = currentHeight;
            }
            m_rootSplitter->Unsplit(m_history);
        }
        m_history->Hide();
    }
    m_config.historyVisible = visible;
    Layout();
}

void MainFrame::WriteConfig(bool captureLayout)
{
    if (captureLayout) {
        CaptureLayoutIntoConfig();
    }
    if (!m_configStore.Save(m_config)) {
        std::cerr << "MarkPad: failed to write config file: " << ConfigFilePath() << std::endl;
    }
}

void MainFrame::OnOpenFolder(wxCommandEvent&)
{
    wxDirDialog dialog(this, wxString::FromUTF8("选择工作区文件夹"), wxEmptyString,
                       wxDD_DEFAULT_STYLE | wxDD_DIR_MUST_EXIST);
    if (dialog.ShowModal() != wxID_OK) {
        return;
    }
    OpenWorkspacePath(dialog.GetPath().utf8_string());
}

void MainFrame::OnRefreshFolder(wxCommandEvent&)
{
    if (!m_fileTree || m_fileTree->WorkspaceRoot().empty()) {
        return;
    }
    m_fileTree->Refresh();
    const ReaderPanel::ExternalReloadResult docResult =
        m_reader->ReloadIfChangedFromDisk();
    if (docResult == ReaderPanel::ExternalReloadResult::Reloaded) {
        m_history->Refresh();
        SetNotice("目录与文档已刷新");
    } else if (docResult == ReaderPanel::ExternalReloadResult::UnsavedLocalEdits) {
        SetNotice("目录已刷新；当前文档有未保存的修改，未载入外部变更");
    } else if (docResult == ReaderPanel::ExternalReloadResult::ReadFailed) {
        SetNotice("目录已刷新；当前文档已被删除或无法从磁盘读取");
    } else {
        SetNotice("目录已刷新");
    }
    RefreshChrome();
}

void MainFrame::OnSave(wxCommandEvent&)
{
    m_reader->Save();
}

void MainFrame::OnCloseDocument(wxCommandEvent&)
{
    if (m_reader->CloseDocument()) {
        SetNotice("已关闭文档");
    }
}

void MainFrame::OnExit(wxCommandEvent&)
{
    Close();
}

void MainFrame::OnSourceMode(wxCommandEvent&)
{
    m_reader->SetMode(ReaderMode::Source);
    RefreshChrome();
}

void MainFrame::OnPreviewMode(wxCommandEvent&)
{
    m_reader->SetMode(ReaderMode::Preview);
    RefreshChrome();
}

void MainFrame::OnSplitMode(wxCommandEvent&)
{
    m_reader->SetMode(ReaderMode::Split);
    RefreshChrome();
}

void MainFrame::OnToggleAutoSnapshot(wxCommandEvent&)
{
    const bool enabled = !m_config.autoSnapshot;
    m_config.autoSnapshot = enabled;
    if (m_history) {
        m_history->SetAutoSnapshotEnabled(enabled);
    }
    WriteConfig(false);
    UpdateMenuStates();
}

void MainFrame::OnToggleHistoryVisible(wxCommandEvent&)
{
    const bool visible = !m_config.historyVisible;
    ApplyHistoryVisibility(visible);
    WriteConfig(false);
    UpdateMenuStates();
}

void MainFrame::OnAddAnnotation(wxCommandEvent&)
{
    m_reader->AddAnnotationFromSelection();
}

void MainFrame::OnManageAnnotations(wxCommandEvent&)
{
    m_reader->ShowAnnotationsDialog();
}

void MainFrame::OnAbout(wxCommandEvent&)
{
    wxMessageBox(wxString::FromUTF8("MarkPad V1\n\nMarkdown 阅读与轻量编辑工具\n版本 0.1.0"),
                 wxString::FromUTF8("关于 MarkPad"), wxOK | wxICON_INFORMATION, this);
}

void MainFrame::OnCloseWindow(wxCloseEvent& event)
{
    if (!m_reader->CloseDocument()) {
        event.Veto();
        return;
    }
    WriteConfig(true);
    event.Skip();
}

}  // namespace markpad
