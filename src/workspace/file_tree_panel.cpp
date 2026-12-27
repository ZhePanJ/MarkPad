#include "workspace/file_tree_panel.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <system_error>
#include <utility>

#include <wx/dcbuffer.h>
#include <wx/dcgraph.h>
#include <wx/msgdlg.h>
#include <wx/scrolwin.h>
#include <wx/sizer.h>
#include <wx/string.h>

#include "ui/controls.h"
#include "ui/icons.h"
#include "ui/paint_panel.h"
#include "ui/theme.h"

namespace markpad {

namespace {

namespace fs = std::filesystem;

constexpr int kRowHeight = 31;
constexpr int kRowTop = 2;
constexpr int kRowSidePadding = 8;
constexpr int kChildIndent = 14;

std::string NormalizePath(const std::string& path)
{
    std::error_code ec;
    const fs::path input = fs::u8path(path);
    const fs::path canonical = fs::weakly_canonical(input, ec);
    if (ec) {
        return input.lexically_normal().u8string();
    }
    return canonical.u8string();
}

int CountMarkdownFiles(const WorkspaceEntry& entry)
{
    if (!entry.isDirectory) {
        return 1;
    }
    int count = 0;
    for (const WorkspaceEntry& child : entry.children) {
        count += CountMarkdownFiles(child);
    }
    return count;
}

const WorkspaceEntry* FindEntry(const WorkspaceEntry& root, const std::string& key,
                                std::vector<std::string>& ancestorDirs)
{
    for (const WorkspaceEntry& child : root.children) {
        if (NormalizePath(child.path) == key) {
            return &child;
        }
        if (child.isDirectory) {
            ancestorDirs.push_back(child.path);
            if (const WorkspaceEntry* found = FindEntry(child, key, ancestorDirs)) {
                return found;
            }
            ancestorDirs.pop_back();
        }
    }
    return nullptr;
}

void CollectExistingDirectories(const WorkspaceEntry& entry, std::set<std::string>& dirs)
{
    if (!entry.isDirectory) {
        return;
    }
    for (const WorkspaceEntry& child : entry.children) {
        if (child.isDirectory) {
            dirs.insert(NormalizePath(child.path));
            CollectExistingDirectories(child, dirs);
        }
    }
}

void ShowScanError(wxWindow* parent, const std::string& rootDir)
{
    wxMessageBox(wxString::FromUTF8("无法打开工作区：\n" + rootDir),
                 wxString::FromUTF8("MarkPad"), wxOK | wxICON_ERROR, parent);
}

void DrawBrandMark(wxGraphicsContext& gc, wxDC& dc, double x, double y, double size)
{
    wxGraphicsPath path = gc.CreatePath();
    path.AddRoundedRectangle(x, y, size, size, 7.0);
    const wxGraphicsBrush gradient = gc.CreateLinearGradientBrush(
        x, y, x + size, y + size, wxColour(0x1F, 0x3A, 0x93), wxColour(0x63, 0x47, 0xE8));
    gc.SetBrush(gradient);
    gc.SetPen(*wxTRANSPARENT_PEN);
    gc.FillPath(path);
    ui::DrawText(dc, "M", x, y, size, size, ui::UiFont(12.5, wxFONTWEIGHT_BOLD), *wxWHITE,
                 wxALIGN_CENTRE_HORIZONTAL);
}

}  // namespace

class FileTreeView : public wxScrolledWindow {
public:
    explicit FileTreeView(wxWindow* parent)
        : wxScrolledWindow(parent, wxID_ANY, wxDefaultPosition, wxDefaultSize,
                           wxBORDER_NONE | wxVSCROLL)
    {
        SetBackgroundStyle(wxBG_STYLE_PAINT);
        SetBackgroundColour(ui::SidebarBg);
        SetScrollRate(0, 1);
        ShowScrollbars(wxSHOW_SB_NEVER, wxSHOW_SB_DEFAULT);
        SetCursor(wxCursor(wxCURSOR_HAND));

        Bind(wxEVT_PAINT, &FileTreeView::OnPaint, this);
        Bind(wxEVT_SIZE, &FileTreeView::OnSize, this);
        Bind(wxEVT_MOTION, &FileTreeView::OnMotion, this);
        Bind(wxEVT_LEAVE_WINDOW, &FileTreeView::OnLeave, this);
        Bind(wxEVT_LEFT_DOWN, &FileTreeView::OnLeftDown, this);
        Bind(wxEVT_LEFT_DCLICK, &FileTreeView::OnLeftDown, this);
    }

    void SetRows(std::vector<FileTreeRow> rows, const std::string& activePath)
    {
        m_rows = std::move(rows);
        m_activePath = activePath;
        m_hoverIndex = -1;
        UpdateVirtualSize();
        Refresh();
    }

    void ClearHover()
    {
        m_hoverIndex = -1;
        Refresh();
    }

    void EnsureActiveVisible()
    {
        int index = -1;
        for (size_t i = 0; i < m_rows.size(); ++i) {
            if (!m_rows[i].isDirectory && !m_rows[i].placeholder &&
                m_rows[i].path == m_activePath) {
                index = static_cast<int>(i);
                break;
            }
        }
        if (index < 0) {
            return;
        }
        const int top = kRowTop + index * kRowHeight;
        const int bottom = top + kRowHeight;
        const int viewHeight = GetClientSize().y;
        int yStart = 0;
        int yUnit = 0;
        GetViewStart(&yStart, &yUnit);
        const int scrollY = yStart * yUnit;
        if (top < scrollY) {
            Scroll(0, top);
        } else if (bottom > scrollY + viewHeight) {
            Scroll(0, std::max(0, bottom - viewHeight + 4));
        }
    }

    std::function<void(const FileTreeRow&)> onRowActivated;

private:
    void UpdateVirtualSize()
    {
        const int height = kRowTop * 2 + static_cast<int>(m_rows.size()) * kRowHeight + 8;
        const int width = GetClientSize().x;
        SetVirtualSize(std::max(0, width), height);
    }

    int RowIndexAt(const wxPoint& clientPos) const
    {
        const wxPoint logical = CalcUnscrolledPosition(clientPos);
        const int index = (logical.y - kRowTop) / kRowHeight;
        if (index < 0 || static_cast<size_t>(index) >= m_rows.size()) {
            return -1;
        }
        if (logical.y < kRowTop) {
            return -1;
        }
        return index;
    }

    void OnSize(wxSizeEvent& event)
    {
        event.Skip();
        UpdateVirtualSize();
        Refresh();
    }

    void OnMotion(wxMouseEvent& event)
    {
        const int index = RowIndexAt(event.GetPosition());
        if (index != m_hoverIndex) {
            m_hoverIndex = index;
            Refresh();
        }
        event.Skip();
    }

    void OnLeave(wxMouseEvent& event)
    {
        if (m_hoverIndex != -1) {
            m_hoverIndex = -1;
            Refresh();
        }
        event.Skip();
    }

    void OnLeftDown(wxMouseEvent& event)
    {
        const int index = RowIndexAt(event.GetPosition());
        if (index >= 0 && static_cast<size_t>(index) < m_rows.size()) {
            const FileTreeRow row = m_rows[static_cast<size_t>(index)];
            if (!row.placeholder && onRowActivated) {
                onRowActivated(row);
            }
        }
        event.Skip();
    }

    void OnPaint(wxPaintEvent&)
    {
        wxAutoBufferedPaintDC bdc(this);
        PrepareDC(bdc);
        bdc.SetBackground(wxBrush(ui::SidebarBg));
        bdc.Clear();
        wxGCDC dc(bdc);
        wxGraphicsContext& gc = *dc.GetGraphicsContext();
        const wxSize client = GetClientSize();
        const int logicalWidth = client.x;

        if (m_rows.empty()) {
            return;
        }

        const wxFont folderFont = ui::UiFont(12.5, wxFONTWEIGHT_MEDIUM);
        const wxFont fileFont = ui::UiFont(12.5);
        const wxFont activeFont = ui::UiFont(12.5, wxFONTWEIGHT_SEMIBOLD);
        const wxFont countFont = ui::UiFont(10.5, wxFONTWEIGHT_MEDIUM);
        const wxFont placeholderFont = ui::UiFont(12.0);

        for (size_t i = 0; i < m_rows.size(); ++i) {
            const FileTreeRow& row = m_rows[i];
            const double y = kRowTop + static_cast<double>(i) * kRowHeight;
            const double x = kRowSidePadding + static_cast<double>(row.depth) * kChildIndent;
            const double w = std::max(0.0, logicalWidth - x - kRowSidePadding);
            const double h = kRowHeight;
            const bool hovered = static_cast<int>(i) == m_hoverIndex;

            if (row.placeholder) {
                ui::DrawText(dc, wxString::FromUTF8(row.name), x + 15, y, w - 23, h,
                             placeholderFont, ui::TextMuted, wxALIGN_LEFT, true);
                continue;
            }

            if (row.isDirectory) {
                if (hovered) {
                    ui::FillRounded(gc, x, y, w, h, 7.0, ui::SurfaceHover);
                }
                const double iconY = y + (h - 12.0) / 2.0;
                if (!row.expanded) {
                    const double cx = x + 9.0 + 6.0;
                    const double cy = y + h / 2.0;
                    gc.PushState();
                    gc.Translate(cx, cy);
                    gc.Rotate(-3.14159265358979323846 / 2.0);
                    gc.Translate(-cx, -cy);
                    ui::DrawIcon(gc, ui::Icon::Chevron, x + 9.0, iconY, 12.0,
                                 wxColour(0x9A, 0xA5, 0xB6), 1.8);
                    gc.PopState();
                } else {
                    ui::DrawIcon(gc, ui::Icon::Chevron, x + 9.0, iconY, 12.0,
                                 wxColour(0x9A, 0xA5, 0xB6), 1.8);
                }

                const double folderX = x + 9.0 + 12.0 + 6.0;
                ui::DrawIcon(gc, ui::Icon::Folder, folderX, y + (h - 16.0) / 2.0, 16.0,
                             wxColour(0x83, 0x96, 0xB0), 1.65);

                const wxString count = wxString::Format("%d", row.fileCount);
                const double countWidth = ui::TextWidth(dc, count, countFont);
                const double labelX = folderX + 16.0 + 6.0;
                const double labelWidth = std::max(0.0, w - (labelX - x) - countWidth - 12.0);
                ui::DrawText(dc, wxString::FromUTF8(row.name), labelX, y, labelWidth, h,
                             folderFont, wxColour(0x46, 0x54, 0x69), wxALIGN_LEFT, true);
                ui::DrawText(dc, count, x + w - countWidth - 9.0, y, countWidth, h, countFont,
                             wxColour(0xA0, 0xAB, 0xBA));
                continue;
            }

            const bool active = row.path == m_activePath;
            if (active) {
                ui::FillRounded(gc, x, y, w, h, 7.0, ui::SurfaceActive);
            } else if (hovered) {
                ui::FillRounded(gc, x, y, w, h, 7.0, ui::SurfaceHover);
            }
            const double iconX = x + 15.0;
            ui::DrawIcon(gc, ui::Icon::File, iconX, y + (h - 16.0) / 2.0, 16.0,
                         active ? ui::Accent : wxColour(0x9A, 0xA8, 0xBB), 1.65);
            const double labelX = iconX + 16.0 + 6.0;
            ui::DrawText(dc, wxString::FromUTF8(row.name), labelX, y,
                         std::max(0.0, w - (labelX - x) - 9.0), h,
                         active ? activeFont : fileFont,
                         active ? wxColour(0x24, 0x57, 0xC5) : ui::TextSecondary,
                         wxALIGN_LEFT, true);
        }
    }

    std::vector<FileTreeRow> m_rows;
    std::string m_activePath;
    int m_hoverIndex = -1;
};

FileTreePanel::FileTreePanel(wxWindow* parent)
    : wxWindow(parent, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxBORDER_NONE)
{
    SetBackgroundColour(ui::SidebarBg);
    auto* sizer = new wxBoxSizer(wxVERTICAL);

    m_header = new ui::PaintPanel(this, 52, ui::SidebarBg);
    m_header->SetPaintFunction([this](wxGCDC& dc, wxGraphicsContext& gc, const wxSize& size) {
        DrawBrandMark(gc, dc, 14.0, (size.y - 25.0) / 2.0, 25.0);
        ui::DrawText(dc, "MarkPad", 48.0, 0, size.x - 48.0 - 48.0, size.y,
                     ui::UiFont(14.0, wxFONTWEIGHT_BOLD), wxColour(0x1A, 0x22, 0x30),
                     wxALIGN_LEFT, true);
    });
    auto* headerSizer = new wxBoxSizer(wxHORIZONTAL);
    auto* openButton = new ui::IconButton(m_header, wxID_ANY, ui::Icon::Folder,
                                          wxString::FromUTF8("打开文件夹"), 28);
    openButton->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
        if (onOpenFolderRequested) {
            onOpenFolderRequested();
        }
    });
    headerSizer->AddStretchSpacer(1);
    headerSizer->Add(openButton, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 10);
    m_header->SetSizer(headerSizer);

    m_workspaceRow = new ui::PaintPanel(this, 36, ui::SidebarBg);
    m_workspaceRow->SetPaintFunction([this](wxGCDC& dc, wxGraphicsContext& gc,
                                            const wxSize& size) {
        const double cy = size.y / 2.0;
        ui::DrawIcon(gc, ui::Icon::Folder, 16.0, cy - 7.0, 14.0, wxColour(0x7B, 0x8A, 0xA1),
                     1.65);
        wxString label = wxString::FromUTF8("未打开工作区");
        wxColour colour = ui::TextMuted;
        if (!m_workspaceRoot.empty()) {
            const std::string name = fs::u8path(m_workspaceRoot).filename().u8string();
            label = wxString::FromUTF8(name.empty() ? m_workspaceRoot : name);
            colour = ui::TextSecondary;
        }
        const double labelX = 16.0 + 14.0 + 7.0;
        ui::DrawText(dc, label, labelX, 0, std::max(0.0, size.x - labelX - 42.0), size.y,
                     ui::UiFont(12.5, wxFONTWEIGHT_MEDIUM), colour, wxALIGN_LEFT, true);
    });
    auto* workspaceSizer = new wxBoxSizer(wxHORIZONTAL);
    m_refreshButton = new ui::IconButton(m_workspaceRow, wxID_ANY, ui::Icon::Refresh,
                                         wxString::FromUTF8("刷新目录"), 28);
    m_refreshButton->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
        if (onRefreshRequested) {
            onRefreshRequested();
        }
    });
    workspaceSizer->AddStretchSpacer(1);
    workspaceSizer->Add(m_refreshButton, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 8);
    m_workspaceRow->SetSizer(workspaceSizer);
    // Two-pixel breathing room under the workspace row.
    auto* workspaceSpacer = new wxPanel(this, wxID_ANY, wxDefaultPosition, wxSize(-1, 2),
                                        wxBORDER_NONE);
    workspaceSpacer->SetBackgroundColour(ui::SidebarBg);

    m_view = new FileTreeView(this);
    m_view->onRowActivated = [this](const FileTreeRow& row) { HandleRowClick(row); };

    m_footer = new ui::PaintPanel(this, 36, ui::SidebarBg);
    m_footer->SetPaintFunction([this](wxGCDC& dc, wxGraphicsContext& gc, const wxSize& size) {
        dc.SetPen(wxPen(ui::BorderSoft, 1));
        dc.DrawLine(0, 0, size.x, 0);
        const double cy = size.y / 2.0;
        const wxColour dotColour = m_gitConnected ? ui::Success : ui::TextMuted;
        ui::FillRounded(gc, 16.0, cy - 3.0, 6.0, 6.0, 3.0, dotColour);
        const wxString text = wxString::FromUTF8(m_gitConnected ? "Git 已连接" : "未启用 Git");
        ui::DrawText(dc, text, 28.0, 0, size.x - 28.0 - 16.0 - 70.0, size.y, ui::UiFont(11.0),
                     ui::TextMuted, wxALIGN_LEFT, true);
        if (m_gitConnected && !m_gitBranch.empty()) {
            const wxFont font = ui::MonoFont(10.0, wxFONTWEIGHT_MEDIUM);
            const wxString branch = wxString::FromUTF8(m_gitBranch);
            const double textWidth = ui::TextWidth(dc, branch, font);
            const double pillWidth = textWidth + 12.0;
            const double pillX = size.x - 14.0 - pillWidth;
            ui::FillRounded(gc, pillX, cy - 9.0, pillWidth, 18.0, 5.0, ui::SurfaceSoft);
            ui::DrawText(dc, branch, pillX, cy - 9.0, pillWidth, 18.0, font,
                         wxColour(0x7E, 0x8B, 0x9F), wxALIGN_CENTRE_HORIZONTAL);
        }
    });

    sizer->Add(m_header, 0, wxEXPAND);
    sizer->Add(m_workspaceRow, 0, wxEXPAND);
    sizer->Add(workspaceSpacer, 0, wxEXPAND);
    sizer->Add(m_view, 1, wxEXPAND);
    sizer->Add(m_footer, 0, wxEXPAND);
    SetSizer(sizer);

    m_refreshButton->Enable(false);
    UpdateChrome();
}

bool FileTreePanel::OpenWorkspace(const std::string& rootDir)
{
    auto scanned = ScanWorkspace(rootDir);
    if (!scanned) {
        ShowScanError(this, rootDir);
        return false;
    }
    m_workspace = std::move(*scanned);
    m_workspaceRoot = m_workspace->path;
    m_activeFile.clear();
    m_expandedDirs.clear();
    CollectExistingDirectories(*m_workspace, m_expandedDirs);
    RebuildRows();
    m_view->Scroll(0, 0);
    UpdateChrome();
    return true;
}

void FileTreePanel::Refresh()
{
    if (!m_workspace || m_workspaceRoot.empty()) {
        return;
    }
    auto rescanned = ScanWorkspace(m_workspaceRoot);
    if (!rescanned) {
        ShowScanError(this, m_workspaceRoot);
        return;
    }
    m_workspace = std::move(*rescanned);
    m_workspaceRoot = m_workspace->path;

    std::set<std::string> existingDirs;
    CollectExistingDirectories(*m_workspace, existingDirs);
    for (auto it = m_expandedDirs.begin(); it != m_expandedDirs.end();) {
        if (existingDirs.count(*it) == 0) {
            it = m_expandedDirs.erase(it);
        } else {
            ++it;
        }
    }

    if (!m_activeFile.empty()) {
        std::string canonical;
        std::set<std::string> ancestors;
        if (LocateMarkdownFile(m_activeFile, canonical, ancestors)) {
            m_activeFile = canonical;
        } else {
            m_activeFile.clear();
        }
    }
    RebuildRows();
    EnsureActiveVisible();
    UpdateChrome();
}

std::string FileTreePanel::WorkspaceRoot() const
{
    if (!m_workspace) {
        return std::string();
    }
    return m_workspaceRoot;
}

void FileTreePanel::SetActiveFile(const std::string& path)
{
    if (!m_workspace) {
        return;
    }
    if (path.empty()) {
        m_activeFile.clear();
        RebuildRows();
        return;
    }
    std::string canonical;
    std::set<std::string> ancestors;
    if (!LocateMarkdownFile(path, canonical, ancestors)) {
        return;
    }
    for (const std::string& dir : ancestors) {
        m_expandedDirs.insert(NormalizePath(dir));
    }
    m_activeFile = canonical;
    RebuildRows();
    EnsureActiveVisible();
}

void FileTreePanel::SetGitStatus(bool connected, const std::string& branch)
{
    if (m_gitConnected == connected && m_gitBranch == branch) {
        return;
    }
    m_gitConnected = connected;
    m_gitBranch = connected ? branch : std::string();
    if (m_footer) {
        m_footer->Refresh();
    }
}

void FileTreePanel::RebuildRows()
{
    m_rows.clear();
    if (!m_workspace) {
        m_view->SetRows({}, m_activeFile);
        return;
    }
    const WorkspaceEntry& root = *m_workspace;
    if (root.children.empty()) {
        FileTreeRow row;
        row.name = "（没有 Markdown 文件）";
        row.placeholder = true;
        m_rows.push_back(std::move(row));
    } else {
        for (const WorkspaceEntry& child : root.children) {
            AppendRows(child, 0);
        }
    }
    m_view->SetRows(m_rows, m_activeFile);
}

void FileTreePanel::AppendRows(const WorkspaceEntry& entry, int depth)
{
    FileTreeRow row;
    row.path = entry.path;
    row.name = entry.name;
    row.isDirectory = entry.isDirectory;
    row.depth = depth;
    if (entry.isDirectory) {
        row.fileCount = CountMarkdownFiles(entry);
        row.expanded = m_expandedDirs.count(NormalizePath(entry.path)) > 0;
    }
    m_rows.push_back(std::move(row));
    if (entry.isDirectory) {
        const bool expanded = m_expandedDirs.count(NormalizePath(entry.path)) > 0;
        if (expanded) {
            for (const WorkspaceEntry& child : entry.children) {
                AppendRows(child, depth + 1);
            }
        }
    }
}

void FileTreePanel::HandleRowClick(const FileTreeRow& row)
{
    if (row.placeholder) {
        return;
    }
    if (row.isDirectory) {
        ToggleDirectory(row.path);
        return;
    }
    const std::string canonical = NormalizePath(row.path);
    if (canonical == m_activeFile) {
        return;
    }
    m_activeFile = canonical;
    RebuildRows();
    EnsureActiveVisible();
    if (onFileSelected) {
        onFileSelected(m_activeFile);
    }
}

void FileTreePanel::ToggleDirectory(const std::string& path)
{
    const std::string key = NormalizePath(path);
    auto it = m_expandedDirs.find(key);
    if (it == m_expandedDirs.end()) {
        m_expandedDirs.insert(key);
    } else {
        m_expandedDirs.erase(it);
    }
    RebuildRows();
    m_view->ClearHover();
}

bool FileTreePanel::LocateMarkdownFile(const std::string& path, std::string& canonicalPath,
                                       std::set<std::string>& ancestorDirs) const
{
    if (!m_workspace) {
        return false;
    }
    const std::string key = NormalizePath(path);
    std::vector<std::string> ancestors;
    const WorkspaceEntry* entry = FindEntry(*m_workspace, key, ancestors);
    if (!entry || entry->isDirectory) {
        return false;
    }
    canonicalPath = NormalizePath(entry->path);
    ancestorDirs.clear();
    ancestorDirs.insert(ancestors.begin(), ancestors.end());
    return true;
}

void FileTreePanel::UpdateChrome()
{
    if (m_refreshButton) {
        m_refreshButton->Enable(m_workspace.has_value());
    }
    if (m_workspaceRow) {
        m_workspaceRow->Refresh();
    }
}

void FileTreePanel::EnsureActiveVisible()
{
    if (m_view) {
        m_view->EnsureActiveVisible();
    }
}

}  // namespace markpad
