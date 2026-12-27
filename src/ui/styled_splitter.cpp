#include "ui/styled_splitter.h"

#include <wx/dc.h>

#include "ui/theme.h"

namespace markpad::ui {

StyledSplitter::StyledSplitter(wxWindow* parent, long style)
    : wxSplitterWindow(parent, wxID_ANY, wxDefaultPosition, wxDefaultSize, style)
{
    SetBackgroundColour(Window);
}

void StyledSplitter::DrawSash(wxDC& dc)
{
    if (!IsSplit()) {
        return;
    }
    const int sash = GetSashSize();
    const int pos = GetSashPosition();
    const wxSize size = GetClientSize();
    if (sash <= 0) {
        return;
    }

    dc.SetPen(*wxTRANSPARENT_PEN);
    dc.SetBrush(wxBrush(Window));
    if (GetSplitMode() == wxSPLIT_VERTICAL) {
        dc.DrawRectangle(pos, 0, sash, size.y);
        dc.SetPen(wxPen(Border, 1));
        const int lineX = pos + sash / 2;
        dc.DrawLine(lineX, 0, lineX, size.y);
    } else {
        dc.DrawRectangle(0, pos, size.x, sash);
        dc.SetPen(wxPen(Border, 1));
        const int lineY = pos + sash / 2;
        dc.DrawLine(0, lineY, size.x, lineY);
    }
}

}  // namespace markpad::ui
