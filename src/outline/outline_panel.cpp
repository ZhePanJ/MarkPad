#include "outline/outline_panel.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include <wx/dcbuffer.h>
#include <wx/dcgraph.h>
#include <wx/scrolwin.h>
#include <wx/sizer.h>
#include <wx/string.h>

#include "outline/outline_tree.h"
#include "ui/paint_panel.h"
#include "ui/theme.h"

namespace markpad {

namespace {

constexpr int kRowHeight = 32;
constexpr int kRowTop = 2;
constexpr int kRowSidePadding = 10;
constexpr int kIndentStep = 12;

int ClampLevel(int level)
{
    return std::clamp(level, 1, 6);
}

}  // namespace

class OutlineListView : public wxScrolledWindow {
public:
    explicit OutlineListView(wxWindow* parent)
        : wxScrolledWindow(parent, wxID_ANY, wxDefaultPosition, wxDefaultSize,
                           wxBORDER_NONE | wxVSCROLL)
    {
        SetBackgroundStyle(wxBG_STYLE_PAINT);
        SetBackgroundColour(ui::SidebarBg);
        SetScrollRate(0, 1);
        ShowScrollbars(wxSHOW_SB_NEVER, wxSHOW_SB_DEFAULT);
        SetCursor(wxCursor(wxCURSOR_HAND));

        Bind(wxEVT_PAINT, &OutlineListView::OnPaint, this);
        Bind(wxEVT_SIZE, &OutlineListView::OnSize, this);
        Bind(wxEVT_MOTION, &OutlineListView::OnMotion, this);
        Bind(wxEVT_LEAVE_WINDOW, &OutlineListView::OnLeave, this);
        Bind(wxEVT_LEFT_DOWN, &OutlineListView::OnLeftDown, this);
        Bind(wxEVT_LEFT_DCLICK, &OutlineListView::OnLeftDown, this);
    }

    void SetRows(std::vector<OutlineRow> rows)
    {
        m_rows = std::move(rows);
        m_hoverIndex = -1;
        UpdateVirtualSize();
        Refresh();
    }

    void SetActiveId(const std::string& id)
    {
        m_activeId = id;
        Refresh();
        EnsureActiveVisible();
    }

    std::function<void(const OutlineRow&)> onRowActivated;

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

    void EnsureActiveVisible()
    {
        int index = -1;
        for (size_t i = 0; i < m_rows.size(); ++i) {
            if (!m_rows[i].placeholder && m_rows[i].id == m_activeId) {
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
            const OutlineRow row = m_rows[static_cast<size_t>(index)];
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
        const int logicalWidth = GetClientSize().x;

        const wxFont fontLevel1 = ui::UiFont(12.5, wxFONTWEIGHT_SEMIBOLD);
        const wxFont fontLevel2 = ui::UiFont(12.5);
        const wxFont fontLevel3 = ui::UiFont(12.0);
        const wxFont placeholderFont = ui::UiFont(12.5);

        for (size_t i = 0; i < m_rows.size(); ++i) {
            const OutlineRow& row = m_rows[i];
            const double y = kRowTop + static_cast<double>(i) * kRowHeight;
            const double h = kRowHeight;
            const double x = kRowSidePadding;
            const double w = std::max(0.0, logicalWidth - kRowSidePadding * 2.0);

            if (row.placeholder) {
                const double indentX = x + 10.0;
                ui::DrawText(dc, wxString::FromUTF8(row.text), indentX, y, w - 20.0, h,
                             placeholderFont, ui::TextMuted, wxALIGN_LEFT, true);
                continue;
            }

            const bool active = !m_activeId.empty() && row.id == m_activeId;
            const bool hovered = static_cast<int>(i) == m_hoverIndex;
            if (active) {
                ui::FillRounded(gc, x, y, w, h, 7.0, ui::SurfaceActive);
                ui::FillRounded(gc, x, y + 9.0, 2.0, h - 18.0, 1.0, ui::Accent);
            } else if (hovered) {
                ui::FillRounded(gc, x, y, w, h, 7.0, ui::SurfaceHover);
            }

            const int level = ClampLevel(row.level);
            const wxFont& font = level == 1 ? fontLevel1 : (level == 2 ? fontLevel2 : fontLevel3);
            wxColour colour = level == 1 ? wxColour(0x25, 0x32, 0x47)
                                         : (level == 2 ? wxColour(0x5E, 0x6B, 0x7F)
                                                       : wxColour(0x7A, 0x87, 0x9A));
            if (active) {
                colour = level == 1 ? wxColour(0x1F, 0x4F, 0xB7) : wxColour(0x24, 0x57, 0xC5);
            }
            const double textX = x + 10.0 + static_cast<double>(level - 1) * kIndentStep;
            const double textWidth = std::max(0.0, x + w - textX - 10.0);
            ui::DrawText(dc, wxString::FromUTF8(row.text), textX, y, textWidth, h, font, colour,
                         wxALIGN_LEFT, true);
        }
    }

    std::vector<OutlineRow> m_rows;
    std::string m_activeId;
    int m_hoverIndex = -1;
};

OutlinePanel::OutlinePanel(wxWindow* parent)
    : wxWindow(parent, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxBORDER_NONE)
{
    SetBackgroundColour(ui::SidebarBg);
    auto* sizer = new wxBoxSizer(wxVERTICAL);

    m_header = new ui::PaintPanel(this, 52, ui::SidebarBg);
    m_header->SetPaintFunction([this](wxGCDC& dc, wxGraphicsContext& gc, const wxSize& size) {
        ui::DrawText(dc, wxString::FromUTF8("目录"), 16.0, 0, size.x - 60.0, size.y,
                     ui::UiFont(12.5, wxFONTWEIGHT_SEMIBOLD), ui::Text, wxALIGN_LEFT, true);
        const wxString count = wxString::Format("%d", m_headingCount);
        const wxFont countFont = ui::UiFont(10.5, wxFONTWEIGHT_MEDIUM);
        const double textWidth = ui::TextWidth(dc, count, countFont);
        const double pillWidth = std::max(20.0, textWidth + 12.0);
        const double pillX = size.x - 14.0 - pillWidth;
        ui::FillRounded(gc, pillX, size.y / 2.0 - 9.5, pillWidth, 19.0, 9.5, ui::SurfaceSoft);
        ui::DrawText(dc, count, pillX, size.y / 2.0 - 9.5, pillWidth, 19.0, countFont,
                     ui::TextMuted, wxALIGN_CENTRE_HORIZONTAL);
    });

    m_view = new OutlineListView(this);
    m_view->onRowActivated = [this](const OutlineRow& row) { HandleRowClick(row); };

    m_footer = new ui::PaintPanel(this, 34, ui::SidebarBg);
    m_footer->SetPaintFunction([](wxGCDC& dc, wxGraphicsContext&, const wxSize& size) {
        dc.SetPen(wxPen(ui::BorderSoft, 1));
        dc.DrawLine(0, 0, size.x, 0);
        ui::DrawText(dc, wxString::FromUTF8("点击标题定位 · 滚动自动高亮"), 16.0, 0,
                     std::max(0.0, static_cast<double>(size.x) - 32.0), size.y,
                     ui::UiFont(10.5), wxColour(0x9A, 0xA5, 0xB5), wxALIGN_LEFT, true);
    });

    sizer->Add(m_header, 0, wxEXPAND);
    sizer->Add(m_view, 1, wxEXPAND);
    sizer->Add(m_footer, 0, wxEXPAND);
    SetSizer(sizer);

    SetOutline({});
}

void OutlinePanel::SetOutline(const std::vector<Heading>& outline)
{
    const std::string previousActive = m_activeId;
    m_activeId.clear();
    m_rows.clear();
    m_headingCount = static_cast<int>(outline.size());

    if (outline.empty()) {
        OutlineRow placeholder;
        placeholder.text = "本文档没有标题";
        placeholder.placeholder = true;
        m_rows.push_back(std::move(placeholder));
    } else {
        Rebuild(BuildOutlineTree(outline));
        if (!previousActive.empty()) {
            for (const OutlineRow& row : m_rows) {
                if (!row.placeholder && row.id == previousActive) {
                    m_activeId = previousActive;
                    break;
                }
            }
        }
    }

    m_view->SetRows(m_rows);
    m_view->SetActiveId(m_activeId);
    m_header->Refresh();
}

void OutlinePanel::Rebuild(const std::vector<OutlineNode>& nodes)
{
    for (const OutlineNode& node : nodes) {
        OutlineRow row;
        row.id = node.heading.id;
        row.text = node.heading.text;
        row.level = ClampLevel(node.heading.level);
        m_rows.push_back(std::move(row));
        Rebuild(node.children);
    }
}

void OutlinePanel::SetActiveHeading(const std::string& id)
{
    if (id.empty()) {
        return;
    }
    bool found = false;
    for (const OutlineRow& row : m_rows) {
        if (!row.placeholder && row.id == id) {
            found = true;
            break;
        }
    }
    if (!found) {
        return;
    }
    m_activeId = id;
    m_view->SetActiveId(id);
}

void OutlinePanel::HandleRowClick(const OutlineRow& row)
{
    if (row.placeholder) {
        return;
    }
    m_activeId = row.id;
    m_view->SetActiveId(row.id);
    if (onHeadingSelected) {
        onHeadingSelected(row.id);
    }
}

}  // namespace markpad
