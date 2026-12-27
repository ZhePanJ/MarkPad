#include "ui/paint_panel.h"

#include <wx/dcbuffer.h>

#include "ui/theme.h"

namespace markpad::ui {

PaintPanel::PaintPanel(wxWindow* parent, int height, const wxColour& background)
    : wxPanel(parent, wxID_ANY, wxDefaultPosition, wxDefaultSize,
              wxBORDER_NONE | wxTAB_TRAVERSAL)
{
    SetBackgroundStyle(wxBG_STYLE_PAINT);
    SetBackgroundColour(background.IsOk() ? background : Window);
    if (height > 0) {
        SetMinSize(wxSize(-1, height));
    }
    Bind(wxEVT_PAINT, &PaintPanel::OnPaint, this);
    Bind(wxEVT_SIZE, [this](wxSizeEvent& event) {
        event.Skip();
        Refresh();
    });
}

PaintPanel::PaintPanel(wxWindow* parent, const wxColour& background)
    : wxPanel(parent, wxID_ANY, wxDefaultPosition, wxDefaultSize,
              wxBORDER_NONE | wxTAB_TRAVERSAL)
{
    SetBackgroundStyle(wxBG_STYLE_PAINT);
    SetBackgroundColour(background.IsOk() ? background : Window);
    Bind(wxEVT_PAINT, &PaintPanel::OnPaint, this);
    Bind(wxEVT_SIZE, [this](wxSizeEvent& event) {
        event.Skip();
        Refresh();
    });
}

void PaintPanel::SetPaintFunction(PaintFn fn)
{
    m_paintFn = std::move(fn);
    Refresh();
}

void PaintPanel::SetFixedHeight(int height)
{
    SetMinSize(wxSize(-1, height));
    SetMaxSize(wxSize(-1, height));
    InvalidateBestSize();
}

void PaintPanel::OnPaint(wxPaintEvent&)
{
    wxAutoBufferedPaintDC dc(this);
    dc.SetBackground(wxBrush(GetBackgroundColour()));
    dc.Clear();
    if (!m_paintFn) {
        return;
    }
    wxGCDC gcdc(dc);
    wxGraphicsContext* gc = gcdc.GetGraphicsContext();
    m_paintFn(gcdc, *gc, GetClientSize());
}

}  // namespace markpad::ui
