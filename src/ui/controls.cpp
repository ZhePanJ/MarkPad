#include "ui/controls.h"

#include <algorithm>
#include <cmath>

#include <wx/dcbuffer.h>
#include <wx/dcclient.h>
#include <wx/dcgraph.h>
#include <wx/memory.h>

#include "ui/theme.h"

namespace markpad::ui {
namespace {

wxColour ParentBackground(wxWindow* window)
{
    wxWindow* parent = window ? window->GetParent() : nullptr;
    return parent ? parent->GetBackgroundColour() : Window;
}

wxFont ButtonFont()
{
    return UiFont(12.0, wxFONTWEIGHT_MEDIUM);
}

}  // namespace

// ---------------------------------------------------------------------------
// StyledButton
// ---------------------------------------------------------------------------

StyledButton::StyledButton(wxWindow* parent, wxWindowID id, const wxString& label, Kind kind,
                           int height)
    : wxControl(parent, id, wxDefaultPosition, wxDefaultSize,
                wxBORDER_NONE | wxWANTS_CHARS),
      m_kind(kind),
      m_height(height)
{
    SetLabel(label);
    SetBackgroundStyle(wxBG_STYLE_PAINT);
    SetMinSize(wxSize(-1, m_height));
    SetInitialSize(DoGetBestClientSize());
    SetCursor(wxCursor(wxCURSOR_HAND));

    Bind(wxEVT_PAINT, &StyledButton::OnPaint, this);
    Bind(wxEVT_ENTER_WINDOW, &StyledButton::OnMouseEnter, this);
    Bind(wxEVT_LEAVE_WINDOW, &StyledButton::OnMouseLeave, this);
    Bind(wxEVT_LEFT_DOWN, &StyledButton::OnMouseDown, this);
    Bind(wxEVT_LEFT_UP, &StyledButton::OnMouseUp, this);
    Bind(wxEVT_LEFT_DCLICK, &StyledButton::OnMouseDown, this);
    Bind(wxEVT_KEY_DOWN, &StyledButton::OnKeyDown, this);
    Bind(wxEVT_SET_FOCUS, [this](wxFocusEvent& event) {
        event.Skip();
        Refresh();
    });
    Bind(wxEVT_KILL_FOCUS, [this](wxFocusEvent& event) {
        event.Skip();
        Refresh();
    });
}

void StyledButton::SetKind(Kind kind)
{
    m_kind = kind;
    Refresh();
}

void StyledButton::SetLabel(const wxString& label)
{
    wxControl::SetLabel(label);
    UpdateSize();
    Refresh();
}

wxSize StyledButton::DoGetBestClientSize() const
{
    wxMemoryDC dc;
    const double textWidth = TextWidth(dc, GetLabel(), ButtonFont());
    return wxSize(static_cast<int>(std::lround(textWidth)) + 28, m_height);
}

void StyledButton::UpdateSize()
{
    SetMinSize(DoGetBestClientSize());
    InvalidateBestSize();
}

void StyledButton::Activate()
{
    if (!IsEnabled()) {
        return;
    }
    wxCommandEvent event(wxEVT_BUTTON, GetId());
    event.SetEventObject(this);
    ProcessWindowEvent(event);
}

void StyledButton::OnPaint(wxPaintEvent&)
{
    wxAutoBufferedPaintDC bdc(this);
    bdc.SetBackground(wxBrush(ParentBackground(this)));
    bdc.Clear();
    wxGCDC dc(bdc);
    wxGraphicsContext& gc = *dc.GetGraphicsContext();
    const wxSize size = GetClientSize();
    const bool enabled = IsEnabled();
    const bool hover = m_hover && enabled;
    const bool pressed = m_pressed && enabled;

    wxColour fill;
    wxColour foreground;
    wxColour border;
    bool hasBorder = false;

    if (!enabled) {
        fill = SurfaceSoft;
        foreground = TextMuted;
        border = BorderSoft;
        hasBorder = true;
    } else if (m_kind == Kind::Primary) {
        fill = pressed ? AccentStrong : (hover ? wxColour(0x2A, 0x66, 0xE0) : Accent);
        foreground = Window;
    } else if (m_kind == Kind::Secondary) {
        fill = pressed ? SurfaceHover : (hover ? wxColour(0xFA, 0xFB, 0xFD) : Window);
        foreground = pressed ? Text : TextSecondary;
        border = hover ? BorderStrong : Border;
        hasBorder = true;
    } else {
        fill = pressed ? SurfaceActive : (hover ? SurfaceHover : ParentBackground(this));
        foreground = hover || pressed ? Accent : TextSecondary;
    }

    if (pressed) {
        FillRounded(gc, 0.5, 1.5, size.x - 1.0, size.y - 2.0, 7.0, fill,
                    hasBorder ? &border : nullptr);
    } else {
        FillRounded(gc, 0.5, 0.5, size.x - 1.0, size.y - 1.0, 7.0, fill,
                    hasBorder ? &border : nullptr);
    }

    DrawText(dc, GetLabel(), 0, 0, size.x, size.y, ButtonFont(), foreground,
             wxALIGN_CENTRE_HORIZONTAL, true);
}

void StyledButton::OnMouseEnter(wxMouseEvent& event)
{
    m_hover = true;
    Refresh();
    event.Skip();
}

void StyledButton::OnMouseLeave(wxMouseEvent& event)
{
    m_hover = false;
    if (!HasCapture()) {
        m_pressed = false;
    }
    Refresh();
    event.Skip();
}

void StyledButton::OnMouseDown(wxMouseEvent& event)
{
    if (!IsEnabled()) {
        return;
    }
    SetFocus();
    m_pressed = true;
    if (!HasCapture()) {
        CaptureMouse();
    }
    Refresh();
    event.Skip();
}

void StyledButton::OnMouseUp(wxMouseEvent& event)
{
    const bool pressed = m_pressed;
    m_pressed = false;
    if (HasCapture()) {
        ReleaseMouse();
    }
    Refresh();
    if (pressed && IsEnabled()) {
        Activate();
    }
    event.Skip();
}

void StyledButton::OnKeyDown(wxKeyEvent& event)
{
    const int key = event.GetKeyCode();
    if (key == WXK_SPACE || key == WXK_RETURN || key == WXK_NUMPAD_ENTER) {
        Activate();
        return;
    }
    event.Skip();
}

// ---------------------------------------------------------------------------
// IconButton
// ---------------------------------------------------------------------------

IconButton::IconButton(wxWindow* parent, wxWindowID id, Icon icon, const wxString& tooltip,
                       int size)
    : wxControl(parent, id, wxDefaultPosition, wxDefaultSize,
                wxBORDER_NONE | wxWANTS_CHARS),
      m_icon(icon),
      m_size(size)
{
    SetMinSize(wxSize(m_size, m_size));
    SetMaxSize(wxSize(m_size, m_size));
    SetBackgroundStyle(wxBG_STYLE_PAINT);
    if (!tooltip.empty()) {
        SetToolTip(tooltip);
    }
    SetCursor(wxCursor(wxCURSOR_HAND));

    Bind(wxEVT_PAINT, &IconButton::OnPaint, this);
    Bind(wxEVT_ENTER_WINDOW, &IconButton::OnMouseEnter, this);
    Bind(wxEVT_LEAVE_WINDOW, &IconButton::OnMouseLeave, this);
    Bind(wxEVT_LEFT_DOWN, &IconButton::OnMouseDown, this);
    Bind(wxEVT_LEFT_UP, &IconButton::OnMouseUp, this);
    Bind(wxEVT_LEFT_DCLICK, &IconButton::OnMouseDown, this);
    Bind(wxEVT_KEY_DOWN, &IconButton::OnKeyDown, this);
    Bind(wxEVT_SET_FOCUS, [this](wxFocusEvent& event) {
        event.Skip();
        Refresh();
    });
    Bind(wxEVT_KILL_FOCUS, [this](wxFocusEvent& event) {
        event.Skip();
        Refresh();
    });
}

void IconButton::SetIcon(Icon icon)
{
    m_icon = icon;
    Refresh();
}

wxSize IconButton::DoGetBestClientSize() const
{
    return wxSize(m_size, m_size);
}

void IconButton::Activate()
{
    if (!IsEnabled()) {
        return;
    }
    wxCommandEvent event(wxEVT_BUTTON, GetId());
    event.SetEventObject(this);
    ProcessWindowEvent(event);
}

void IconButton::OnPaint(wxPaintEvent&)
{
    wxAutoBufferedPaintDC bdc(this);
    bdc.SetBackground(wxBrush(ParentBackground(this)));
    bdc.Clear();
    wxGCDC dc(bdc);
    wxGraphicsContext& gc = *dc.GetGraphicsContext();
    const wxSize size = GetClientSize();
    const bool enabled = IsEnabled();

    if (enabled && (m_hover || m_pressed)) {
        const wxColour bg = m_pressed ? SurfaceSoft : SurfaceHover;
        FillRounded(gc, 0.5, 0.5, size.x - 1.0, size.y - 1.0, 7.0, bg);
    }
    if (HasFocus()) {
        const wxColour ring = AccentLine;
        FillRounded(gc, 0.5, 0.5, size.x - 1.0, size.y - 1.0, 7.0, wxColour(0, 0, 0, 0),
                    &ring);
    }

    const double iconSize = std::min(15.0, size.y * 0.55);
    const wxColour colour = !enabled ? TextMuted
                                     : (m_hover || m_pressed ? Text : TextSecondary);
    DrawIcon(gc, m_icon, (size.x - iconSize) / 2.0, (size.y - iconSize) / 2.0, iconSize,
             colour, 1.7);
}

void IconButton::OnMouseEnter(wxMouseEvent& event)
{
    m_hover = true;
    Refresh();
    event.Skip();
}

void IconButton::OnMouseLeave(wxMouseEvent& event)
{
    m_hover = false;
    if (!HasCapture()) {
        m_pressed = false;
    }
    Refresh();
    event.Skip();
}

void IconButton::OnMouseDown(wxMouseEvent& event)
{
    if (!IsEnabled()) {
        return;
    }
    SetFocus();
    m_pressed = true;
    if (!HasCapture()) {
        CaptureMouse();
    }
    Refresh();
    event.Skip();
}

void IconButton::OnMouseUp(wxMouseEvent& event)
{
    const bool pressed = m_pressed;
    m_pressed = false;
    if (HasCapture()) {
        ReleaseMouse();
    }
    Refresh();
    if (pressed && IsEnabled()) {
        Activate();
    }
    event.Skip();
}

void IconButton::OnKeyDown(wxKeyEvent& event)
{
    const int key = event.GetKeyCode();
    if (key == WXK_SPACE || key == WXK_RETURN || key == WXK_NUMPAD_ENTER) {
        Activate();
        return;
    }
    event.Skip();
}

// ---------------------------------------------------------------------------
// SegmentedControl
// ---------------------------------------------------------------------------

SegmentedControl::SegmentedControl(wxWindow* parent, std::vector<Segment> segments,
                                   int selectedId)
    : wxControl(parent, wxID_ANY, wxDefaultPosition, wxDefaultSize,
                wxBORDER_NONE | wxWANTS_CHARS),
      m_segments(std::move(segments)),
      m_selectedId(selectedId)
{
    SetBackgroundStyle(wxBG_STYLE_PAINT);
    RecalcLayout();

    Bind(wxEVT_PAINT, &SegmentedControl::OnPaint, this);
    Bind(wxEVT_MOTION, &SegmentedControl::OnMotion, this);
    Bind(wxEVT_LEAVE_WINDOW, &SegmentedControl::OnLeave, this);
    Bind(wxEVT_LEFT_DOWN, &SegmentedControl::OnLeftDown, this);
    Bind(wxEVT_KEY_DOWN, &SegmentedControl::OnKeyDown, this);
    Bind(wxEVT_SET_FOCUS, [this](wxFocusEvent& event) {
        event.Skip();
        Refresh();
    });
    Bind(wxEVT_KILL_FOCUS, [this](wxFocusEvent& event) {
        event.Skip();
        Refresh();
    });
    SetCursor(wxCursor(wxCURSOR_HAND));
}

void SegmentedControl::RecalcLayout()
{
    wxMemoryDC dc;
    const wxFont font = UiFont(11.5, wxFONTWEIGHT_MEDIUM);
    m_layout.clear();
    double x = m_pad;
    for (const Segment& segment : m_segments) {
        const double textWidth = TextWidth(dc, segment.label, font);
        const double width = m_paddingX * 2.0 + m_iconSize + m_gap + textWidth;
        m_layout.push_back({segment.id, x, width});
        x += width;
    }
    const int totalWidth = static_cast<int>(std::lround(x + m_pad));
    const int totalHeight = static_cast<int>(std::lround(m_height));
    SetMinSize(wxSize(totalWidth, totalHeight));
    SetMaxSize(wxSize(totalWidth, totalHeight));
    SetInitialSize(wxSize(totalWidth, totalHeight));
}

wxSize SegmentedControl::DoGetBestClientSize() const
{
    if (m_layout.empty()) {
        return wxSize(0, static_cast<int>(std::ceil(m_height)));
    }
    const Layout& last = m_layout.back();
    return wxSize(static_cast<int>(std::lround(last.x + last.width + m_pad)),
                  static_cast<int>(std::lround(m_height)));
}

void SegmentedControl::SetSelection(int id)
{
    if (m_selectedId == id) {
        return;
    }
    m_selectedId = id;
    Refresh();
}

void SegmentedControl::HitTestAndSelect(int x, int y)
{
    if (y < 0 || y > GetClientSize().y) {
        return;
    }
    for (size_t i = 0; i < m_layout.size(); ++i) {
        const Layout& part = m_layout[i];
        if (x >= part.x && x <= part.x + part.width) {
            const int id = m_segments[i].id;
            if (m_selectedId != id) {
                m_selectedId = id;
                Refresh();
                if (onSelect) {
                    onSelect(id);
                }
            }
            return;
        }
    }
}

void SegmentedControl::OnPaint(wxPaintEvent&)
{
    wxAutoBufferedPaintDC bdc(this);
    bdc.SetBackground(wxBrush(ParentBackground(this)));
    bdc.Clear();
    wxGCDC dc(bdc);
    wxGraphicsContext& gc = *dc.GetGraphicsContext();
    const wxSize size = GetClientSize();

    const wxColour containerBorder = wxColour(0xE6, 0xEA, 0xF2);
    FillRounded(gc, 0.5, 0.5, size.x - 1.0, size.y - 1.0, 9.0,
                wxColour(0xF1, 0xF3, 0xF7), &containerBorder);

    if (HasFocus()) {
        FillRounded(gc, 0.5, 0.5, size.x - 1.0, size.y - 1.0, 9.0, wxColour(0, 0, 0, 0),
                    &AccentLine);
    }

    const wxFont font = UiFont(11.5, wxFONTWEIGHT_MEDIUM);
    const double segY = (size.y - m_segHeight) / 2.0;
    for (size_t i = 0; i < m_layout.size(); ++i) {
        const Layout& part = m_layout[i];
        const Segment& segment = m_segments[i];
        const bool active = segment.id == m_selectedId;
        const bool hover = segment.id == m_hoverId;

        if (active) {
            FillRounded(gc, part.x, segY + 0.8, part.width, m_segHeight, 6.5,
                        wxColour(0xE3, 0xE9, 0xF3));
            FillRounded(gc, part.x, segY, part.width, m_segHeight, 6.5, Window);
        }

        const wxColour foreground = active ? Text : (hover ? TextSecondary : wxColour(0x7A, 0x86, 0x99));
        const double iconX = part.x + m_paddingX;
        const double iconY = segY + (m_segHeight - m_iconSize) / 2.0;
        DrawIcon(gc, segment.icon, iconX, iconY, m_iconSize,
                 active ? Accent : TextMuted, 1.7);
        DrawText(dc, segment.label, iconX + m_iconSize + m_gap, segY,
                 part.width - m_paddingX * 2.0 - m_iconSize - m_gap, m_segHeight, font,
                 foreground);
    }
}

void SegmentedControl::OnMotion(wxMouseEvent& event)
{
    int hoverId = -1;
    const wxPoint pos = event.GetPosition();
    for (size_t i = 0; i < m_layout.size(); ++i) {
        const Layout& part = m_layout[i];
        if (pos.x >= part.x && pos.x <= part.x + part.width) {
            hoverId = m_segments[i].id;
            break;
        }
    }
    if (hoverId != m_hoverId) {
        m_hoverId = hoverId;
        Refresh();
    }
    event.Skip();
}

void SegmentedControl::OnLeave(wxMouseEvent& event)
{
    if (m_hoverId != -1) {
        m_hoverId = -1;
        Refresh();
    }
    event.Skip();
}

void SegmentedControl::OnLeftDown(wxMouseEvent& event)
{
    SetFocus();
    HitTestAndSelect(event.GetX(), event.GetY());
    event.Skip();
}

void SegmentedControl::OnKeyDown(wxKeyEvent& event)
{
    const int key = event.GetKeyCode();
    if (key == WXK_LEFT || key == WXK_RIGHT) {
        int index = -1;
        for (size_t i = 0; i < m_segments.size(); ++i) {
            if (m_segments[i].id == m_selectedId) {
                index = static_cast<int>(i);
                break;
            }
        }
        if (index >= 0) {
            const int delta = key == WXK_LEFT ? -1 : 1;
            const int next = std::clamp(index + delta, 0,
                                        static_cast<int>(m_segments.size()) - 1);
            if (next != index) {
                const int id = m_segments[static_cast<size_t>(next)].id;
                m_selectedId = id;
                Refresh();
                if (onSelect) {
                    onSelect(id);
                }
            }
        }
        return;
    }
    event.Skip();
}

// ---------------------------------------------------------------------------
// ToggleSwitch
// ---------------------------------------------------------------------------

ToggleSwitch::ToggleSwitch(wxWindow* parent, wxWindowID id, const wxString& label, bool value)
    : wxControl(parent, id, wxDefaultPosition, wxDefaultSize,
                wxBORDER_NONE | wxWANTS_CHARS),
      m_label(label),
      m_value(value)
{
    SetBackgroundStyle(wxBG_STYLE_PAINT);
    SetMinSize(DoGetBestClientSize());
    SetInitialSize(DoGetBestClientSize());
    SetCursor(wxCursor(wxCURSOR_HAND));

    Bind(wxEVT_PAINT, &ToggleSwitch::OnPaint, this);
    Bind(wxEVT_LEFT_DOWN, &ToggleSwitch::OnLeftDown, this);
    Bind(wxEVT_KEY_DOWN, &ToggleSwitch::OnKeyDown, this);
}

void ToggleSwitch::SetValue(bool value)
{
    if (m_value == value) {
        return;
    }
    m_value = value;
    Refresh();
}

wxSize ToggleSwitch::DoGetBestClientSize() const
{
    wxMemoryDC dc;
    const wxFont font = UiFont(11.5);
    const double labelWidth = m_label.empty() ? 0.0 : TextWidth(dc, m_label, font) + m_gap;
    return wxSize(static_cast<int>(std::lround(labelWidth + m_switchWidth)), 20);
}

void ToggleSwitch::Toggle()
{
    if (!IsEnabled()) {
        return;
    }
    m_value = !m_value;
    Refresh();
    if (onToggle) {
        onToggle(m_value);
    }
}

void ToggleSwitch::OnPaint(wxPaintEvent&)
{
    wxAutoBufferedPaintDC bdc(this);
    bdc.SetBackground(wxBrush(ParentBackground(this)));
    bdc.Clear();
    wxGCDC dc(bdc);
    wxGraphicsContext& gc = *dc.GetGraphicsContext();
    const wxSize size = GetClientSize();

    if (m_label.empty()) {
        DrawText(dc, m_label, 0, 0, size.x - m_switchWidth - m_gap, size.y, UiFont(11.5),
                 TextSecondary);
    } else {
        DrawText(dc, m_label, 0, 0, size.x - m_switchWidth - m_gap, size.y, UiFont(11.5),
                 IsEnabled() ? TextSecondary : TextMuted, wxALIGN_LEFT, true);
    }

    const double trackX = size.x - m_switchWidth;
    const double trackY = (size.y - m_switchHeight) / 2.0;
    const wxColour track = !IsEnabled() ? Border
                                        : (m_value ? Accent : wxColour(0xD6, 0xDD, 0xE8));
    FillRounded(gc, trackX, trackY, m_switchWidth, m_switchHeight, m_switchHeight / 2.0,
                track);
    const double knob = 12.0;
    const double knobX = m_value ? trackX + m_switchWidth - knob - 2.0 : trackX + 2.0;
    const double knobY = trackY + (m_switchHeight - knob) / 2.0;
    FillRounded(gc, knobX, knobY, knob, knob, knob / 2.0, Window);
}

void ToggleSwitch::OnLeftDown(wxMouseEvent& event)
{
    SetFocus();
    Toggle();
    event.Skip();
}

void ToggleSwitch::OnKeyDown(wxKeyEvent& event)
{
    const int key = event.GetKeyCode();
    if (key == WXK_SPACE || key == WXK_RETURN || key == WXK_NUMPAD_ENTER) {
        Toggle();
        return;
    }
    event.Skip();
}

}  // namespace markpad::ui
