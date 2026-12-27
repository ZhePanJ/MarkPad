#include "git/history_panel.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string_view>
#include <system_error>
#include <utility>

#include <wx/dcbuffer.h>
#include <wx/dcgraph.h>
#include <wx/font.h>
#include <wx/msgdlg.h>
#include <wx/scrolwin.h>
#include <wx/sizer.h>
#include <wx/stc/stc.h>
#include <wx/string.h>
#include <wx/textctrl.h>

#include "ui/controls.h"
#include "ui/icons.h"
#include "ui/paint_panel.h"
#include "ui/theme.h"

namespace markpad {

namespace {

namespace fs = std::filesystem;

constexpr int kDiffAddedStyle = 1;
constexpr int kDiffRemovedStyle = 2;
constexpr int kDiffMetaStyle = 3;

constexpr int kRowHeight = 37;
constexpr int kRowTop = 2;
constexpr int kHistSide = 10;
constexpr int kHistPadX = 10;
constexpr int kHistTimeW = 86;
constexpr int kHistHashW = 66;
constexpr int kHistGap = 8;

const char* const kNoDocumentMessage = "打开一个 Markdown 文件查看版本历史";
const char* const kNoHistoryMessage = "该文档暂无版本记录";
const char* const kDisabledMessage = "当前文件夹未启用 Git 版本管理";
const char* const kOutsideRepoMessage = "当前文档不在 Git 仓库内";

struct CommitRow {
    std::string hash;
    std::string shortHash;
    std::string time;
    std::string subject;
};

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

std::string ErrorFromCommand(const markpad::git::CommandResult& result)
{
    const std::string err = TrimAscii(result.err);
    if (!err.empty()) {
        return err;
    }
    if (!result.started) {
        return "无法执行 git 命令";
    }
    return "git 命令失败（退出码 " + std::to_string(result.exitCode) + "）";
}

std::string ReadAllBytes(const std::string& path)
{
    std::ifstream input(fs::u8path(path), std::ios::binary);
    if (!input.is_open()) {
        return std::string();
    }
    return std::string((std::istreambuf_iterator<char>(input)),
                       std::istreambuf_iterator<char>());
}

std::string FileName(const std::string& path)
{
    std::string name = fs::u8path(path).filename().u8string();
    if (name.empty()) {
        name = path;
    }
    return name;
}

std::string ReplacePathSeparators(std::string text)
{
    std::string out;
    out.reserve(text.size() + 8);
    for (char c : text) {
        if (c == '/' || c == '\\') {
            out += " / ";
        } else {
            out.push_back(c);
        }
    }
    return out;
}

bool SameDate(const std::tm& a, int year, int month, int day)
{
    return a.tm_year + 1900 == year && a.tm_mon + 1 == month && a.tm_mday == day;
}

std::string FormatCommitTime(const std::string& iso)
{
    if (iso.size() < 16 || iso[4] != '-' || iso[7] != '-' || iso[10] != 'T') {
        return iso;
    }
    const int year = std::atoi(iso.substr(0, 4).c_str());
    const int month = std::atoi(iso.substr(5, 2).c_str());
    const int day = std::atoi(iso.substr(8, 2).c_str());
    const std::string clock = iso.substr(11, 5);
    if (year <= 0 || month <= 0 || day <= 0) {
        return iso;
    }

    const std::time_t now = std::time(nullptr);
    std::tm todayTm{};
    std::tm yesterdayTm{};
    localtime_r(&now, &todayTm);
    const std::time_t yesterday = now - 24 * 60 * 60;
    localtime_r(&yesterday, &yesterdayTm);

    if (SameDate(todayTm, year, month, day)) {
        return "今天 " + clock;
    }
    if (SameDate(yesterdayTm, year, month, day)) {
        return "昨天 " + clock;
    }
    char buffer[32];
    std::snprintf(buffer, sizeof(buffer), "%02d-%02d %s", month, day, clock.c_str());
    return buffer;
}

}  // namespace

class HistoryListView : public wxScrolledWindow {
public:
    explicit HistoryListView(wxWindow* parent)
        : wxScrolledWindow(parent, wxID_ANY, wxDefaultPosition, wxDefaultSize,
                           wxBORDER_NONE | wxVSCROLL)
    {
        SetBackgroundStyle(wxBG_STYLE_PAINT);
        SetBackgroundColour(ui::Window);
        SetScrollRate(0, 1);
        ShowScrollbars(wxSHOW_SB_NEVER, wxSHOW_SB_DEFAULT);
        SetCursor(wxCursor(wxCURSOR_HAND));

        Bind(wxEVT_PAINT, &HistoryListView::OnPaint, this);
        Bind(wxEVT_SIZE, &HistoryListView::OnSize, this);
        Bind(wxEVT_MOTION, &HistoryListView::OnMotion, this);
        Bind(wxEVT_LEAVE_WINDOW, &HistoryListView::OnLeave, this);
        Bind(wxEVT_LEFT_DOWN, &HistoryListView::OnLeftDown, this);
        Bind(wxEVT_LEFT_DCLICK, &HistoryListView::OnLeftDown, this);
    }

    void SetRows(std::vector<CommitRow> rows)
    {
        m_rows = std::move(rows);
        m_hoverIndex = -1;
        UpdateVirtualSize();
        Refresh();
    }

    void SetSelectedHash(const std::string& hash)
    {
        m_selectedHash = hash;
        Refresh();
        EnsureSelectedVisible();
    }

    std::function<void(const std::string& hash)> onRowSelected;

private:
    void UpdateVirtualSize()
    {
        const int height = kRowTop * 2 + static_cast<int>(m_rows.size()) * kRowHeight + 8;
        SetVirtualSize(std::max(0, GetClientSize().x), height);
    }

    int RowIndexAt(const wxPoint& clientPos) const
    {
        const wxPoint logical = CalcUnscrolledPosition(clientPos);
        if (logical.y < kRowTop) {
            return -1;
        }
        const int index = (logical.y - kRowTop) / kRowHeight;
        if (index < 0 || static_cast<size_t>(index) >= m_rows.size()) {
            return -1;
        }
        return index;
    }

    void EnsureSelectedVisible()
    {
        int index = -1;
        for (size_t i = 0; i < m_rows.size(); ++i) {
            if (m_rows[i].hash == m_selectedHash) {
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
            const std::string hash = m_rows[static_cast<size_t>(index)].hash;
            if (hash != m_selectedHash) {
                m_selectedHash = hash;
                Refresh();
                if (onRowSelected) {
                    onRowSelected(hash);
                }
            }
        }
        event.Skip();
    }

    void OnPaint(wxPaintEvent&)
    {
        wxAutoBufferedPaintDC bdc(this);
        PrepareDC(bdc);
        bdc.SetBackground(wxBrush(ui::Window));
        bdc.Clear();
        wxGCDC dc(bdc);
        wxGraphicsContext& gc = *dc.GetGraphicsContext();
        const int logicalWidth = GetClientSize().x;

        const double timeX = kHistSide + kHistPadX;
        const double hashX = timeX + kHistTimeW + kHistGap;
        const double subjectX = hashX + kHistHashW + kHistGap;
        const double subjectW = std::max(0.0, logicalWidth - subjectX - kHistPadX);
        const wxFont timeFont = ui::UiFont(11.0);
        const wxFont hashFont = ui::MonoFont(11.0);
        const wxFont subjectFont = ui::UiFont(12.0);
        const wxFont subjectActiveFont = ui::UiFont(12.0, wxFONTWEIGHT_SEMIBOLD);

        for (size_t i = 0; i < m_rows.size(); ++i) {
            const CommitRow& row = m_rows[i];
            const double y = kRowTop + static_cast<double>(i) * kRowHeight;
            const double w = std::max(0.0, logicalWidth - kHistSide * 2.0);
            const bool selected = !m_selectedHash.empty() && row.hash == m_selectedHash;
            const bool hovered = static_cast<int>(i) == m_hoverIndex;
            if (selected) {
                ui::FillRounded(gc, kHistSide, y + 1.0, w, kRowHeight - 2.0, 6.0,
                                ui::SurfaceActive);
                ui::FillRounded(gc, kHistSide + 2.5, y + 8.0, 2.0, kRowHeight - 16.0, 1.0,
                                ui::Accent);
            } else if (hovered) {
                ui::FillRounded(gc, kHistSide, y + 1.0, w, kRowHeight - 2.0, 6.0,
                                ui::SurfaceHover);
            }

            ui::DrawText(dc, wxString::FromUTF8(row.time), timeX, y, kHistTimeW, kRowHeight,
                         timeFont, ui::TextMuted, wxALIGN_LEFT, true);
            ui::DrawText(dc, wxString::FromUTF8(row.shortHash), hashX, y, kHistHashW, kRowHeight,
                         hashFont, selected ? ui::AccentStrong : ui::TextSecondary,
                         wxALIGN_LEFT, true);
            ui::DrawText(dc, wxString::FromUTF8(row.subject), subjectX, y, subjectW, kRowHeight,
                         selected ? subjectActiveFont : subjectFont,
                         selected ? ui::Text : wxColour(0x3A, 0x47, 0x5B), wxALIGN_LEFT, true);
        }
    }

    std::vector<CommitRow> m_rows;
    std::string m_selectedHash;
    int m_hoverIndex = -1;
};

HistoryPanel::HistoryPanel(wxWindow* parent)
    : wxWindow(parent, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxBORDER_NONE)
{
    SetBackgroundColour(ui::Window);
    m_outerSizer = new wxBoxSizer(wxVERTICAL);

    m_header = new ui::PaintPanel(this, 46, ui::HeaderBg);
    m_header->SetPaintFunction([this](wxGCDC& dc, wxGraphicsContext& gc, const wxSize& size) {
        dc.SetPen(wxPen(ui::Border, 1));
        dc.DrawLine(0, size.y - 1, size.x, size.y - 1);

        const double collapseW = m_collapseButton ? m_collapseButton->GetBestSize().x : 28.0;
        const double toggleW = m_autoToggle ? m_autoToggle->GetBestSize().x : 0.0;
        const double commitW = m_commitButton ? m_commitButton->GetBestSize().x : 0.0;
        const double controlsLeft = size.x - 8.0 - collapseW - 10.0 - toggleW - 8.0 - commitW -
                                    8.0 - 228.0;
        const double maxLeft = std::max(60.0, controlsLeft - 12.0);
        const double centerY = size.y / 2.0;

        ui::DrawIcon(gc, ui::Icon::History, 16.0, centerY - 7.5, 15.0, ui::TextSecondary, 1.6);
        double x = 38.0;
        const wxFont titleFont = ui::UiFont(12.5, wxFONTWEIGHT_SEMIBOLD);
        const wxString title = wxString::FromUTF8("版本历史");
        ui::DrawText(dc, title, x, 0, std::max(0.0, maxLeft - x), size.y, titleFont, ui::Text,
                     wxALIGN_LEFT, true);
        x += ui::TextWidth(dc, title, titleFont) + 8.0;

        const wxString countText =
            wxString::FromUTF8(std::to_string(m_commits.size()) + " 个版本");
        const wxFont pillFont = ui::UiFont(10.5, wxFONTWEIGHT_MEDIUM);
        const double countWidth = ui::TextWidth(dc, countText, pillFont) + 16.0;
        if (x + countWidth <= maxLeft) {
            x += ui::DrawPill(dc, gc, countText, x, centerY, pillFont, ui::SurfaceSoft,
                              ui::TextSecondary, 20.0, 8.0) +
                 6.0;
        } else {
            x = maxLeft;
        }

        if (IsRepositoryReady() && !m_branch.empty()) {
            const wxFont branchFont = ui::UiFont(10.5, wxFONTWEIGHT_MEDIUM);
            const wxString branchText = wxString::FromUTF8(m_branch);
            const double textW = ui::TextWidth(dc, branchText, branchFont);
            const double pillW = 8.0 + 11.0 + 4.0 + textW + 9.0;
            if (x + pillW <= maxLeft) {
                ui::FillRounded(gc, x, centerY - 10.0, pillW, 20.0, 10.0, ui::Window, &ui::Border,
                                1.0);
                ui::DrawIcon(gc, ui::Icon::Branch, x + 8.0, centerY - 5.5, 11.0,
                             ui::TextSecondary, 1.5);
                ui::DrawText(dc, branchText, x + 23.0, centerY - 10.0, textW + 1.0, 20.0,
                             branchFont, ui::TextSecondary, wxALIGN_LEFT, false);
            }
        }
    });

    m_commitInputWrap = new ui::PaintPanel(m_header, 29, ui::Window);
    m_commitInputWrap->SetMinSize(wxSize(228, 29));
    m_commitInputWrap->SetMaxSize(wxSize(228, 29));
    m_commitInputWrap->SetPaintFunction([this](wxGCDC&, wxGraphicsContext& gc,
                                               const wxSize& size) {
        const bool enabled = m_commitInput && m_commitInput->IsEnabled();
        const bool focused = enabled && m_commitInput && m_commitInput->HasFocus();
        const wxColour bg = enabled ? ui::Window : ui::SurfaceSubtle;
        const wxColour border =
            !enabled ? ui::Border : (focused ? ui::Accent : ui::BorderStrong);
        ui::FillRounded(gc, 0.5, 0.5, std::max(0.0, size.x - 1.0),
                        std::max(0.0, size.y - 1.0), 7.0, bg, &border, focused ? 1.4 : 1.0);
    });
    m_commitInput = new wxTextCtrl(m_commitInputWrap, wxID_ANY, wxEmptyString,
                                   wxDefaultPosition, wxDefaultSize,
                                   wxTE_PROCESS_ENTER | wxBORDER_NONE);
    m_commitInput->SetHint(wxString::FromUTF8("提交信息（手动提交当前文档）"));
    m_commitInput->SetFont(ui::UiFont(11.5));
    m_commitInput->SetBackgroundColour(ui::Window);
    m_commitInput->SetForegroundColour(ui::Text);
    auto* inputSizer = new wxBoxSizer(wxVERTICAL);
    inputSizer->AddSpacer(3);
    inputSizer->Add(m_commitInput, 1, wxEXPAND | wxLEFT | wxRIGHT, 9);
    inputSizer->AddSpacer(3);
    m_commitInputWrap->SetSizer(inputSizer);
    m_commitInput->Bind(wxEVT_SET_FOCUS, [this](wxFocusEvent& event) {
        event.Skip();
        if (m_commitInputWrap) {
            m_commitInputWrap->Refresh();
        }
    });
    m_commitInput->Bind(wxEVT_KILL_FOCUS, [this](wxFocusEvent& event) {
        event.Skip();
        if (m_commitInputWrap) {
            m_commitInputWrap->Refresh();
        }
    });
    m_commitInputWrap->Bind(wxEVT_LEFT_DOWN, [this](wxMouseEvent& event) {
        if (m_commitInput && m_commitInput->IsEnabled()) {
            m_commitInput->SetFocus();
        }
        event.Skip();
    });

    m_commitButton = new ui::StyledButton(m_header, wxID_ANY,
                                          wxString::FromUTF8("提交当前文档"),
                                          ui::StyledButton::Kind::Primary, 29);
    m_autoToggle = new ui::ToggleSwitch(m_header, wxID_ANY,
                                        wxString::FromUTF8("保存时自动快照"),
                                        m_autoSnapshotEnabled);
    m_autoToggle->onToggle = [this](bool value) {
        if (m_autoSnapshotEnabled == value) {
            return;
        }
        m_autoSnapshotEnabled = value;
        if (onAutoSnapshotToggled) {
            onAutoSnapshotToggled(value);
        }
    };
    m_collapseButton = new ui::IconButton(m_header, wxID_ANY, ui::Icon::Chevron,
                                          wxString::FromUTF8("收起版本历史"), 28);
    m_collapseButton->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
        if (onHistoryCollapseRequested) {
            onHistoryCollapseRequested();
        }
    });

    auto* headerSizer = new wxBoxSizer(wxHORIZONTAL);
    headerSizer->AddStretchSpacer(1);
    headerSizer->Add(m_commitInputWrap, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 8);
    headerSizer->Add(m_commitButton, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 8);
    headerSizer->Add(m_autoToggle, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 10);
    headerSizer->Add(m_collapseButton, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 8);
    m_header->SetSizer(headerSizer);
    m_outerSizer->Add(m_header, 0, wxEXPAND);

    m_errorBar = new ui::PaintPanel(this, 28, ui::DangerSoft);
    m_errorBar->SetPaintFunction([this](wxGCDC& dc, wxGraphicsContext&, const wxSize& size) {
        ui::DrawText(dc, wxString::FromUTF8(m_errorMessage), 14.0, 0,
                     std::max(0.0, static_cast<double>(size.x) - 28.0), size.y,
                     ui::UiFont(11.5), ui::Danger, wxALIGN_LEFT, true);
    });
    m_outerSizer->Add(m_errorBar, 0, wxEXPAND);
    m_errorBar->Hide();
    m_outerSizer->Show(m_errorBar, false);

    m_contentSizer = new wxBoxSizer(wxHORIZONTAL);

    auto* listWrap = new ui::PaintPanel(this, ui::Window);
    m_listHeader = new ui::PaintPanel(listWrap, 24, ui::HeaderBg);
    m_listHeader->SetPaintFunction([](wxGCDC& dc, wxGraphicsContext&, const wxSize& size) {
        dc.SetPen(wxPen(ui::BorderSoft, 1));
        dc.DrawLine(0, size.y - 1, size.x, size.y - 1);
        const double timeX = kHistSide + kHistPadX;
        const double hashX = timeX + kHistTimeW + kHistGap;
        const double subjectX = hashX + kHistHashW + kHistGap;
        const wxFont font = ui::UiFont(10.5, wxFONTWEIGHT_MEDIUM);
        ui::DrawText(dc, wxString::FromUTF8("时间"), timeX, 0, kHistTimeW, size.y, font,
                     ui::TextMuted, wxALIGN_LEFT, true);
        ui::DrawText(dc, wxString::FromUTF8("版本"), hashX, 0, kHistHashW, size.y, font,
                     ui::TextMuted, wxALIGN_LEFT, true);
        ui::DrawText(dc, wxString::FromUTF8("提交信息"), subjectX, 0,
                     std::max(0.0, static_cast<double>(size.x) - subjectX - kHistPadX), size.y,
                     font, ui::TextMuted, wxALIGN_LEFT, true);
    });
    m_historyList = new HistoryListView(listWrap);
    m_historyList->onRowSelected = [this](const std::string& hash) {
        OnHistorySelected(hash);
    };
    auto* listSizer = new wxBoxSizer(wxVERTICAL);
    listSizer->Add(m_listHeader, 0, wxEXPAND);
    listSizer->Add(m_historyList, 1, wxEXPAND);
    listWrap->SetSizer(listSizer);

    m_diffPanel = new ui::PaintPanel(this, ui::Window);
    m_diffHeader = new ui::PaintPanel(m_diffPanel, 32, ui::Window);
    m_diffHeader->SetPaintFunction([this](wxGCDC& dc, wxGraphicsContext& gc,
                                          const wxSize& size) {
        dc.SetPen(wxPen(ui::BorderSoft, 1));
        dc.DrawLine(0, size.y - 1, size.x, size.y - 1);

        const double buttonW = m_restoreButton ? m_restoreButton->GetBestSize().x : 0.0;
        const double statsRight = size.x - 12.0 - buttonW - 10.0;
        double pathRight = statsRight;

        if (m_diffMode == DiffMode::View) {
            const wxFont statFont = ui::MonoFont(11.0, wxFONTWEIGHT_SEMIBOLD);
            const wxString added = "+" + wxString::Format("%d", m_addedLines);
            const wxString removed = wxString::FromUTF8("−") + wxString::Format("%d", m_removedLines);
            const double addedW = ui::TextWidth(dc, added, statFont);
            const double removedW = ui::TextWidth(dc, removed, statFont);
            const double removedX = statsRight - removedW;
            const double addedX = removedX - 7.0 - addedW;
            ui::DrawText(dc, added, addedX, 0, addedW + 1.0, size.y, statFont,
                         ui::DiffAddText, wxALIGN_LEFT, false);
            ui::DrawText(dc, removed, removedX, 0, removedW + 1.0, size.y, statFont,
                         ui::DiffDelText, wxALIGN_LEFT, false);
            pathRight = addedX - 10.0;
        }

        ui::DrawIcon(gc, ui::Icon::File, 14.0, size.y / 2.0 - 6.5, 13.0, ui::TextMuted, 1.5);
        const wxString pathText = wxString::FromUTF8(ReplacePathSeparators(m_relPath));
        ui::DrawText(dc, pathText, 33.0, 0, std::max(0.0, pathRight - 33.0), size.y,
                     ui::MonoFont(11.0), ui::TextSecondary, wxALIGN_LEFT, true);
    });
    m_restoreButton = new ui::StyledButton(m_diffHeader, wxID_ANY,
                                           wxString::FromUTF8("还原到此版本"),
                                           ui::StyledButton::Kind::Ghost, 27);
    auto* diffHeaderSizer = new wxBoxSizer(wxHORIZONTAL);
    diffHeaderSizer->AddStretchSpacer(1);
    diffHeaderSizer->Add(m_restoreButton, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 12);
    m_diffHeader->SetSizer(diffHeaderSizer);

    m_diffBody = new ui::PaintPanel(m_diffPanel, ui::Window);
    m_diffBody->SetPaintFunction([](wxGCDC&, wxGraphicsContext& gc, const wxSize& size) {
        ui::FillRounded(gc, 10.0, 4.0, std::max(0.0, size.x - 20.0),
                        std::max(0.0, size.y - 8.0), 9.0, ui::DiffBg, &ui::Border, 1.0);
    });
    m_diffView = new wxStyledTextCtrl(m_diffBody, wxID_ANY, wxDefaultPosition, wxDefaultSize,
                                      wxBORDER_NONE);
    ConfigureDiffView();
    auto* diffBodySizer = new wxBoxSizer(wxVERTICAL);
    diffBodySizer->AddSpacer(5);
    diffBodySizer->Add(m_diffView, 1, wxEXPAND | wxLEFT | wxRIGHT, 11);
    diffBodySizer->AddSpacer(5);
    m_diffBody->SetSizer(diffBodySizer);

    m_diffEmpty = new ui::PaintPanel(m_diffPanel, ui::Window);
    m_diffEmpty->SetPaintFunction([](wxGCDC& dc, wxGraphicsContext& gc, const wxSize& size) {
        const double cx = size.x / 2.0;
        const double cy = size.y / 2.0;
        ui::FillRounded(gc, cx - 19.0, cy - 48.0, 38.0, 38.0, 19.0, ui::SuccessSoft);
        ui::DrawIcon(gc, ui::Icon::Check, cx - 9.0, cy - 38.0, 18.0, ui::Success, 1.8);
        ui::DrawText(dc, wxString::FromUTF8("与当前内容无差异"), cx - 260.0, cy + 2.0, 520.0,
                     22.0, ui::UiFont(12.5), ui::TextSecondary, wxALIGN_CENTRE_HORIZONTAL, true);
    });

    auto* diffPanelSizer = new wxBoxSizer(wxVERTICAL);
    diffPanelSizer->Add(m_diffHeader, 0, wxEXPAND);
    diffPanelSizer->Add(m_diffBody, 1, wxEXPAND);
    diffPanelSizer->Add(m_diffEmpty, 1, wxEXPAND);
    m_diffPanel->SetSizer(diffPanelSizer);
    m_diffBody->Hide();
    m_diffEmpty->Hide();

    auto* divider = new ui::PaintPanel(this, ui::Border);
    divider->SetMinSize(wxSize(1, -1));
    m_contentSizer->Add(listWrap, 54, wxEXPAND);
    m_contentSizer->Add(divider, 0, wxEXPAND);
    m_contentSizer->Add(m_diffPanel, 46, wxEXPAND);
    m_outerSizer->Add(m_contentSizer, 1, wxEXPAND);
    m_outerSizer->Show(m_contentSizer, false);

    m_statePanel = new ui::PaintPanel(this, ui::Window);
    m_statePanel->SetPaintFunction([this](wxGCDC& dc, wxGraphicsContext& gc,
                                          const wxSize& size) {
        const double cx = size.x / 2.0;
        const double cy = size.y / 2.0;
        const double shift = m_stateShowInit ? 42.0 : 0.0;
        ui::FillRounded(gc, cx - 23.0, cy - shift - 72.0, 46.0, 46.0, 12.0,
                        ui::SurfaceSubtle, &ui::Border, 1.0);
        ui::DrawIcon(gc, ui::Icon::History, cx - 9.0, cy - shift - 54.0, 18.0,
                     ui::TextMuted, 1.6);
        ui::DrawText(dc, wxString::FromUTF8(m_stateMessage), cx - 280.0, cy - shift - 12.0,
                     560.0, 24.0, ui::UiFont(13.0, wxFONTWEIGHT_MEDIUM), ui::TextSecondary,
                     wxALIGN_CENTRE_HORIZONTAL, true);
    });
    m_initButton = new ui::StyledButton(m_statePanel, wxID_ANY,
                                        wxString::FromUTF8("初始化 Git 仓库"),
                                        ui::StyledButton::Kind::Primary, 30);
    auto* stateSizer = new wxBoxSizer(wxVERTICAL);
    stateSizer->AddStretchSpacer(1);
    stateSizer->Add(m_initButton, 0, wxALIGN_CENTER_HORIZONTAL | wxTOP, 28);
    stateSizer->AddStretchSpacer(1);
    m_statePanel->SetSizer(stateSizer);
    m_outerSizer->Add(m_statePanel, 1, wxEXPAND);

    SetSizer(m_outerSizer);

    m_commitInput->Bind(wxEVT_TEXT_ENTER, &HistoryPanel::OnCommit, this);
    m_commitButton->Bind(wxEVT_BUTTON, &HistoryPanel::OnCommit, this);
    m_restoreButton->Bind(wxEVT_BUTTON, &HistoryPanel::OnRestore, this);
    m_initButton->Bind(wxEVT_BUTTON, &HistoryPanel::OnInitRepository, this);

    ShowState(kNoDocumentMessage, false);
    UpdateControls();
}

void HistoryPanel::ConfigureDiffView()
{
    m_diffView->SetCodePage(wxSTC_CP_UTF8);
    m_diffView->SetEOLMode(wxSTC_EOL_LF);
    m_diffView->SetWrapMode(wxSTC_WRAP_NONE);
    m_diffView->SetMarginWidth(0, 0);
    m_diffView->SetMarginLeft(0);
    m_diffView->SetBackgroundColour(ui::DiffBg);

    const wxFont font = ui::MonoFont(11.5);
    m_diffView->StyleSetFont(wxSTC_STYLE_DEFAULT, font);
    m_diffView->StyleSetForeground(wxSTC_STYLE_DEFAULT, wxColour(0x4E, 0x5C, 0x71));
    m_diffView->StyleSetBackground(wxSTC_STYLE_DEFAULT, ui::DiffBg);
    m_diffView->StyleClearAll();
    m_diffView->StyleSetFont(wxSTC_STYLE_DEFAULT, font);
    m_diffView->StyleSetForeground(wxSTC_STYLE_DEFAULT, wxColour(0x4E, 0x5C, 0x71));
    m_diffView->StyleSetBackground(wxSTC_STYLE_DEFAULT, ui::DiffBg);
    m_diffView->StyleSetEOLFilled(wxSTC_STYLE_DEFAULT, true);

    m_diffView->StyleSetFont(kDiffAddedStyle, font);
    m_diffView->StyleSetForeground(kDiffAddedStyle, ui::DiffAddText);
    m_diffView->StyleSetBackground(kDiffAddedStyle, ui::DiffAddBg);
    m_diffView->StyleSetEOLFilled(kDiffAddedStyle, true);

    m_diffView->StyleSetFont(kDiffRemovedStyle, font);
    m_diffView->StyleSetForeground(kDiffRemovedStyle, ui::DiffDelText);
    m_diffView->StyleSetBackground(kDiffRemovedStyle, ui::DiffDelBg);
    m_diffView->StyleSetEOLFilled(kDiffRemovedStyle, true);

    m_diffView->StyleSetFont(kDiffMetaStyle, font);
    m_diffView->StyleSetForeground(kDiffMetaStyle, wxColour(0x78, 0x87, 0x9C));
    m_diffView->StyleSetBackground(kDiffMetaStyle, wxColour(0xF3, 0xF6, 0xFB));
    m_diffView->StyleSetEOLFilled(kDiffMetaStyle, true);

    m_diffView->SetExtraAscent(3);
    m_diffView->SetExtraDescent(3);
    m_diffView->SetCaretLineVisible(false);
    m_diffView->SetReadOnly(true);
}

void HistoryPanel::SetWorkspace(const std::string& rootDir)
{
    m_workspaceDir = rootDir;
    m_unavailableReason.clear();
    m_relPath.clear();
    m_commits.clear();
    m_selectedHash.clear();
    m_commitInput->Clear();
    m_git = markpad::git::GitService();
    m_state = PanelState::NoWorkspace;

    if (rootDir.empty()) {
        Refresh();
        return;
    }
    std::error_code ec;
    if (!fs::is_directory(fs::u8path(rootDir), ec) || ec) {
        Refresh();
        return;
    }

    const markpad::git::CommandResult version = markpad::git::RunGit("", {"--version"});
    if (!version.Ok()) {
        m_state = PanelState::Unavailable;
        m_unavailableReason = ErrorFromCommand(version);
        Refresh();
        Notify("Git 不可用：" + m_unavailableReason);
        return;
    }

    if (m_git.OpenWorkspace(rootDir)) {
        m_state = PanelState::Enabled;
        Refresh();
        return;
    }

    m_state = PanelState::Disabled;
    wxMessageDialog dialog(this,
                           wxString::FromUTF8("是否为该文件夹初始化 Git 仓库以启用版本管理？"),
                           wxString::FromUTF8("MarkPad"),
                           wxYES_NO | wxICON_QUESTION);
    dialog.SetYesNoLabels(wxString::FromUTF8("初始化"), wxString::FromUTF8("暂不"));
    if (dialog.ShowModal() == wxID_YES) {
        InitRepositoryAndEnable();
    } else {
        Refresh();
    }
}

void HistoryPanel::SetDocument(const std::string& absPath)
{
    if (absPath != m_currentDocument) {
        m_selectedHash.clear();
    }
    m_currentDocument = absPath;
    m_relPath.clear();
    Refresh();
}

void HistoryPanel::SetAutoSnapshotEnabled(bool enabled)
{
    m_autoSnapshotEnabled = enabled;
    if (m_autoToggle) {
        m_autoToggle->SetValue(enabled);
    }
}

bool HistoryPanel::IsAutoSnapshotEnabled() const
{
    return m_autoSnapshotEnabled;
}

bool HistoryPanel::IsRepositoryReady() const
{
    return m_state == PanelState::Enabled && m_git.IsRepo();
}

void HistoryPanel::UpdateBranchAndNotify()
{
    std::string branch;
    if (m_state == PanelState::Enabled && m_git.IsRepo()) {
        branch = m_git.CurrentBranch();
    }
    m_branch = branch;
    const bool ready = IsRepositoryReady();
    if (ready != m_lastReportedReady || branch != m_lastReportedBranch) {
        m_lastReportedReady = ready;
        m_lastReportedBranch = branch;
        if (onRepositoryStateChanged) {
            onRepositoryStateChanged();
        }
    }
}

void HistoryPanel::InitRepositoryAndEnable()
{
    if (m_workspaceDir.empty()) {
        Notify("请先打开工作区");
        return;
    }
    if (m_git.IsRepo()) {
        m_state = PanelState::Enabled;
        Refresh();
        return;
    }
    std::string error;
    if (!m_git.InitRepository(m_workspaceDir, &error)) {
        const std::string detail = error.empty() ? std::string("未知错误") : error;
        const std::string message = "初始化 Git 仓库失败：" + detail;
        m_state = PanelState::Disabled;
        Refresh();
        SetErrorBanner(message);
        Notify(message);
        return;
    }
    m_workspaceDir = m_git.RepoRoot();
    m_state = PanelState::Enabled;
    Notify("已初始化 Git 仓库");
    Refresh();
}

void HistoryPanel::OnDocumentSaved(const std::string& absPath)
{
    if (m_state != PanelState::Enabled || !m_git.IsRepo()) {
        Refresh();
        return;
    }
    if (!m_autoSnapshotEnabled || absPath.empty()) {
        Refresh();
        return;
    }
    const std::string relPath = m_git.RelativePath(absPath);
    if (relPath.empty()) {
        Refresh();
        return;
    }

    const bool hadChanges = m_git.HasChanges(relPath);
    std::string error;
    if (!m_git.SnapshotFile(relPath, &error)) {
        Refresh();
        const std::string detail = error.empty() ? std::string("未知错误") : error;
        const std::string message = "快照失败：" + detail;
        SetErrorBanner(message);
        Notify(message);
        return;
    }

    std::string shortHash;
    if (hadChanges) {
        std::string historyError;
        const std::vector<markpad::git::CommitInfo> commits =
            m_git.FileHistory(relPath, &historyError);
        if (!commits.empty()) {
            shortHash = commits.front().shortHash;
        }
    }
    Refresh();
    if (hadChanges) {
        Notify(shortHash.empty() ? std::string("已创建快照")
                                 : ("已创建快照 " + shortHash));
    }
}

void HistoryPanel::Refresh()
{
    ClearErrorBanner();
    UpdateBranchAndNotify();
    const std::string previousSelection = m_selectedHash;

    if (m_state == PanelState::Unavailable) {
        m_relPath.clear();
        m_commits.clear();
        m_selectedHash.clear();
        PopulateList();
        SetDiffPlain("");
        UpdateControls();
        ShowState("Git 不可用：" + m_unavailableReason, false);
        return;
    }
    if (m_state == PanelState::Disabled) {
        m_relPath.clear();
        m_commits.clear();
        m_selectedHash.clear();
        PopulateList();
        SetDiffPlain("");
        UpdateControls();
        ShowState(kDisabledMessage, true);
        return;
    }
    if (m_state != PanelState::Enabled || !m_git.IsRepo() || m_currentDocument.empty()) {
        m_relPath.clear();
        m_commits.clear();
        m_selectedHash.clear();
        PopulateList();
        SetDiffPlain("");
        UpdateControls();
        ShowState(kNoDocumentMessage, false);
        return;
    }

    m_relPath = m_git.RelativePath(m_currentDocument);
    if (m_relPath.empty()) {
        m_commits.clear();
        m_selectedHash.clear();
        PopulateList();
        SetDiffPlain("");
        UpdateControls();
        ShowState(kOutsideRepoMessage, false);
        return;
    }

    std::string error;
    std::vector<markpad::git::CommitInfo> commits = m_git.FileHistory(m_relPath, &error);
    if (!error.empty()) {
        m_commits.clear();
        m_selectedHash.clear();
        PopulateList();
        SetDiffPlain("");
        UpdateControls();
        const std::string message = "读取版本历史失败：" + error;
        ShowState(message, false);
        SetErrorBanner(message);
        Notify(message);
        return;
    }
    m_commits = std::move(commits);
    if (m_commits.empty()) {
        m_selectedHash.clear();
        PopulateList();
        SetDiffPlain("");
        UpdateControls();
        ShowState(kNoHistoryMessage, false);
        return;
    }

    long keepIndex = FindCommitIndex(previousSelection);
    if (keepIndex < 0) {
        keepIndex = 0;
    }
    m_selectedHash = m_commits[static_cast<size_t>(keepIndex)].hash;
    PopulateList();
    ShowContent();
    UpdateDiff();
    UpdateControls();
}

void HistoryPanel::PopulateList()
{
    if (!m_historyList) {
        return;
    }
    std::vector<CommitRow> rows;
    rows.reserve(m_commits.size());
    for (const markpad::git::CommitInfo& info : m_commits) {
        CommitRow row;
        row.hash = info.hash;
        row.shortHash = info.shortHash;
        row.time = FormatCommitTime(info.date);
        row.subject = info.subject;
        rows.push_back(std::move(row));
    }
    m_historyList->SetRows(std::move(rows));
    m_historyList->SetSelectedHash(m_selectedHash);
}

void HistoryPanel::UpdateControls()
{
    const bool canCommit = CanCommitCurrent();
    if (m_commitInput) {
        m_commitInput->Enable(canCommit);
    }
    if (m_commitInputWrap) {
        m_commitInputWrap->Refresh();
    }
    if (m_commitButton) {
        m_commitButton->Enable(canCommit);
    }
    if (m_restoreButton) {
        m_restoreButton->Enable(CanRestoreSelected());
    }
    if (m_header) {
        m_header->Refresh();
    }
    if (m_diffHeader) {
        m_diffHeader->Refresh();
    }
}

bool HistoryPanel::CanCommitCurrent() const
{
    return m_state == PanelState::Enabled && m_git.IsRepo() &&
           !m_currentDocument.empty() && !m_relPath.empty();
}

bool HistoryPanel::CanRestoreSelected() const
{
    return CanCommitCurrent() && !m_selectedHash.empty() &&
           FindCommitIndex(m_selectedHash) >= 0;
}

long HistoryPanel::FindCommitIndex(const std::string& hash) const
{
    if (hash.empty()) {
        return -1;
    }
    for (size_t i = 0; i < m_commits.size(); ++i) {
        if (m_commits[i].hash == hash) {
            return static_cast<long>(i);
        }
    }
    return -1;
}

void HistoryPanel::UpdateDiff()
{
    ClearErrorBanner();
    if (m_state != PanelState::Enabled || m_selectedHash.empty() || m_relPath.empty()) {
        SetDiffPlain("");
        return;
    }
    const markpad::git::CommandResult result = m_git.DiffSince(m_selectedHash, m_relPath);
    if (!result.Ok()) {
        const std::string message = "读取差异失败：" + ErrorFromCommand(result);
        SetDiffPlain("");
        SetErrorBanner(message);
        Notify(message);
        return;
    }
    if (result.out.empty()) {
        SetDiffPlain("与当前内容无差异");
    } else {
        SetDiffStyled(result.out);
    }
}

void HistoryPanel::SetDiffPlain(const std::string& text)
{
    if (text == "与当前内容无差异") {
        SetDiffEmpty();
        return;
    }
    m_diffView->SetReadOnly(false);
    m_diffView->SetText(wxString::FromUTF8(text.data(), text.size()));
    if (!text.empty()) {
        m_diffView->StartStyling(0);
        m_diffView->SetStyling(static_cast<int>(text.size()), wxSTC_STYLE_DEFAULT);
    }
    m_diffView->EmptyUndoBuffer();
    m_diffView->SetReadOnly(true);
    m_diffView->GotoPos(0);
    m_addedLines = 0;
    m_removedLines = 0;
    m_diffMode = text.empty() ? DiffMode::None : DiffMode::View;
    RefreshDiffStats();
    ShowDiffViews(m_diffMode == DiffMode::View, false);
}

void HistoryPanel::SetDiffEmpty()
{
    m_diffView->SetReadOnly(false);
    m_diffView->SetText(wxString());
    m_diffView->EmptyUndoBuffer();
    m_diffView->SetReadOnly(true);
    m_addedLines = 0;
    m_removedLines = 0;
    m_diffMode = DiffMode::Empty;
    RefreshDiffStats();
    ShowDiffViews(false, true);
}

void HistoryPanel::SetDiffStyled(const std::string& diffText)
{
    m_diffView->SetReadOnly(false);
    m_diffView->SetText(wxString::FromUTF8(diffText.data(), diffText.size()));
    m_diffView->EmptyUndoBuffer();
    int added = 0;
    int removed = 0;
    if (!diffText.empty()) {
        m_diffView->StartStyling(0);
        bool inHunk = false;
        size_t pos = 0;
        while (pos < diffText.size()) {
            const size_t newline = diffText.find('\n', pos);
            const size_t contentEnd =
                newline == std::string::npos ? diffText.size() : newline;
            const size_t segmentEnd =
                newline == std::string::npos ? diffText.size() : newline + 1;
            const std::string_view line(diffText.data() + pos, contentEnd - pos);
            const bool header = line.rfind("diff --git ", 0) == 0 ||
                                line.rfind("index ", 0) == 0 || line.rfind("--- ", 0) == 0 ||
                                line.rfind("+++ ", 0) == 0 || line.rfind("@@", 0) == 0;
            if (line.rfind("@@", 0) == 0) {
                inHunk = true;
            }
            int style = wxSTC_STYLE_DEFAULT;
            if (header) {
                style = kDiffMetaStyle;
            } else if (inHunk && !line.empty() && line[0] == '+') {
                style = kDiffAddedStyle;
                ++added;
            } else if (inHunk && !line.empty() && line[0] == '-') {
                style = kDiffRemovedStyle;
                ++removed;
            } else if (inHunk && line.rfind("\\", 0) == 0) {
                style = kDiffMetaStyle;
            }
            m_diffView->SetStyling(static_cast<int>(segmentEnd - pos), style);
            pos = segmentEnd;
        }
    }
    m_diffView->SetReadOnly(true);
    m_diffView->GotoPos(0);
    m_addedLines = added;
    m_removedLines = removed;
    m_diffMode = DiffMode::View;
    RefreshDiffStats();
    ShowDiffViews(true, false);
}

void HistoryPanel::RefreshDiffStats()
{
    if (m_diffHeader) {
        m_diffHeader->Refresh();
    }
}

void HistoryPanel::ShowDiffViews(bool showView, bool showEmpty)
{
    if (m_diffBody) {
        m_diffBody->Show(showView);
    }
    if (m_diffEmpty) {
        m_diffEmpty->Show(showEmpty);
    }
    if (m_diffPanel) {
        if (m_diffPanel->GetSizer()) {
            m_diffPanel->GetSizer()->Layout();
        }
        m_diffPanel->Layout();
    }
}

void HistoryPanel::ShowState(const std::string& message, bool showInitButton)
{
    m_stateMessage = message;
    m_stateShowInit = showInitButton;
    m_statePanel->Show();
    m_initButton->Show(showInitButton);
    m_statePanel->GetSizer()->Show(m_initButton, showInitButton);
    m_statePanel->Layout();
    m_statePanel->Refresh();
    m_outerSizer->Show(m_statePanel, true);
    m_outerSizer->Show(m_contentSizer, false);
    m_contentSizer->Show(false);
    Layout();
}

void HistoryPanel::ShowContent()
{
    m_statePanel->Hide();
    m_outerSizer->Show(m_statePanel, false);
    m_outerSizer->Show(m_contentSizer, true);
    m_contentSizer->Show(true);
    ShowDiffViews(m_diffMode == DiffMode::View, m_diffMode == DiffMode::Empty);
    Layout();
}

void HistoryPanel::SetErrorBanner(const std::string& message)
{
    if (!m_errorBar) {
        return;
    }
    m_errorMessage = message;
    m_errorBar->Show();
    m_outerSizer->Show(m_errorBar, true);
    m_errorBar->Refresh();
    Layout();
}

void HistoryPanel::ClearErrorBanner()
{
    if (!m_errorBar || !m_errorBar->IsShown()) {
        return;
    }
    m_errorMessage.clear();
    m_errorBar->Hide();
    m_outerSizer->Show(m_errorBar, false);
    Layout();
}

void HistoryPanel::Notify(const std::string& text)
{
    if (onStatusMessage) {
        onStatusMessage(text);
    }
}

void HistoryPanel::CommitFromInput()
{
    if (!CanCommitCurrent()) {
        return;
    }
    const std::string message = TrimAscii(m_commitInput->GetValue().utf8_string());
    if (message.empty()) {
        SetErrorBanner("提交信息不能为空");
        Notify("提交信息不能为空");
        return;
    }
    std::string error;
    if (!m_git.CommitFile(m_relPath, message, &error)) {
        if (error == "没有需要提交的修改") {
            SetErrorBanner(error);
            Notify(error);
            return;
        }
        const std::string detail = error.empty() ? std::string("未知错误") : error;
        const std::string banner = "提交失败：" + detail;
        SetErrorBanner(banner);
        Notify(banner);
        wxMessageBox(wxString::FromUTF8(banner), wxString::FromUTF8("提交失败"),
                     wxOK | wxICON_ERROR, this);
        return;
    }
    m_commitInput->Clear();
    Refresh();
    std::string shortHash;
    if (!m_commits.empty()) {
        shortHash = m_commits.front().shortHash;
    }
    Notify(shortHash.empty() ? std::string("已提交") : ("已提交 " + shortHash));
}

void HistoryPanel::OnCommit(wxCommandEvent&)
{
    CommitFromInput();
}

void HistoryPanel::OnRestore(wxCommandEvent&)
{
    if (!CanRestoreSelected()) {
        return;
    }
    const long index = FindCommitIndex(m_selectedHash);
    if (index < 0) {
        return;
    }
    const markpad::git::CommitInfo info = m_commits[static_cast<size_t>(index)];

    wxMessageDialog dialog(
        this,
        wxString::FromUTF8("将 " + FileName(m_currentDocument) + " 还原到 " +
                            info.shortHash + " 并创建新提交？"),
        wxString::FromUTF8("还原版本"), wxYES_NO | wxICON_QUESTION);
    dialog.SetYesNoLabels(wxString::FromUTF8("还原"), wxString::FromUTF8("取消"));
    if (dialog.ShowModal() != wxID_YES) {
        return;
    }
    if (confirmDiscardUnsaved && !confirmDiscardUnsaved()) {
        return;
    }

    std::error_code ec;
    const bool beforeExists = fs::exists(fs::u8path(m_currentDocument), ec);
    const std::string beforeBytes = ReadAllBytes(m_currentDocument);

    std::string error;
    if (!m_git.RestoreFile(m_relPath, m_selectedHash, &error)) {
        ec.clear();
        const bool afterExists = fs::exists(fs::u8path(m_currentDocument), ec);
        const std::string afterBytes = ReadAllBytes(m_currentDocument);
        const bool fileChanged =
            (beforeExists != afterExists) || (beforeBytes != afterBytes);
        if (fileChanged) {
            if (onRestoreCompleted) {
                onRestoreCompleted();
            }
            Refresh();
        }
        const std::string detail = error.empty() ? std::string("未知错误") : error;
        const std::string message = "还原失败：" + detail;
        SetErrorBanner(message);
        Notify(message);
        wxMessageBox(wxString::FromUTF8(message), wxString::FromUTF8("还原失败"),
                     wxOK | wxICON_ERROR, this);
        return;
    }

    if (onRestoreCompleted) {
        onRestoreCompleted();
    }
    Refresh();
    Notify("已还原到 " + info.shortHash);
}

void HistoryPanel::OnInitRepository(wxCommandEvent&)
{
    InitRepositoryAndEnable();
}

void HistoryPanel::OnHistorySelected(const std::string& hash)
{
    if (m_updating) {
        return;
    }
    const long index = FindCommitIndex(hash);
    if (index < 0) {
        return;
    }
    m_selectedHash = hash;
    UpdateDiff();
    UpdateControls();
}

}  // namespace markpad
