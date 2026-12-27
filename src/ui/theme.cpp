#include "ui/theme.h"

#include <algorithm>
#include <cmath>

#include <wx/dc.h>
#include <wx/settings.h>

namespace markpad::ui {

wxFont UiFont(double px, int weight)
{
    wxFont font = wxSystemSettings::GetFont(wxSYS_DEFAULT_GUI_FONT);
    font.SetFractionalPointSize(px * 0.75);
    font.SetWeight(static_cast<wxFontWeight>(weight));
    return font;
}

wxFont MonoFont(double px, int weight)
{
    wxFontInfo info(px * 0.75);
    info.Family(wxFONTFAMILY_TELETYPE).FaceName("Menlo");
    info.Weight(static_cast<wxFontWeight>(weight));
    return wxFont(info);
}

double TextWidth(wxDC& dc, const wxString& text, const wxFont& font)
{
    dc.SetFont(font);
    return dc.GetTextExtent(text).GetWidth();
}

wxString Ellipsize(wxDC& dc, const wxString& text, const wxFont& font, double maxWidth)
{
    if (maxWidth <= 0) {
        return wxString();
    }
    if (TextWidth(dc, text, font) <= maxWidth) {
        return text;
    }
    const wxString suffix(wxString::FromUTF8("…"));
    const double suffixWidth = TextWidth(dc, suffix, font);
    if (suffixWidth > maxWidth) {
        return wxString();
    }

    size_t low = 0;
    size_t high = text.length();
    while (low < high) {
        const size_t mid = (low + high + 1) / 2;
        const double width = TextWidth(dc, text.Left(mid) + suffix, font);
        if (width <= maxWidth) {
            low = mid;
        } else {
            high = mid - 1;
        }
    }
    return text.Left(low) + suffix;
}

void DrawText(wxDC& dc, const wxString& text, double x, double y, double w, double h,
              const wxFont& font, const wxColour& colour, int align, bool ellipsize)
{
    dc.SetFont(font);
    dc.SetTextForeground(colour);
    wxString shown = ellipsize ? Ellipsize(dc, text, font, w) : text;
    const wxSize extent = dc.GetTextExtent(shown);
    double tx = x;
    if ((align & wxALIGN_RIGHT) != 0) {
        tx = x + w - extent.GetWidth();
    } else if ((align & wxALIGN_CENTRE_HORIZONTAL) != 0) {
        tx = x + (w - extent.GetWidth()) / 2.0;
    }
    const double ty = y + (h - extent.GetHeight()) / 2.0;
    dc.DrawText(shown, static_cast<int>(std::lround(tx)), static_cast<int>(std::lround(ty)));
}

void FillRounded(wxGraphicsContext& gc, double x, double y, double w, double h, double radius,
                 const wxColour& fill, const wxColour* border, double borderWidth)
{
    if (w <= 0 || h <= 0) {
        return;
    }
    const double r = std::min(radius, std::min(w, h) / 2.0);
    wxGraphicsPath path = gc.CreatePath();
    path.AddRoundedRectangle(x, y, w, h, r);
    gc.SetBrush(wxBrush(fill));
    if (border) {
        gc.SetPen(gc.CreatePen(wxGraphicsPenInfo(*border).Width(borderWidth)));
    } else {
        gc.SetPen(*wxTRANSPARENT_PEN);
    }
    gc.DrawPath(path);
}

double DrawPill(wxDC& dc, wxGraphicsContext& gc, const wxString& text, double x, double centerY,
                const wxFont& font, const wxColour& background, const wxColour& foreground,
                double height, double paddingX)
{
    const double width = TextWidth(dc, text, font) + paddingX * 2.0;
    FillRounded(gc, x, centerY - height / 2.0, width, height, height / 2.0, background);
    DrawText(dc, text, x, centerY - height / 2.0, width, height, font, foreground,
             wxALIGN_CENTRE_HORIZONTAL);
    return width;
}

}  // namespace markpad::ui
