#pragma once

#include <wx/colour.h>
#include <wx/font.h>
#include <wx/graphics.h>
#include <wx/string.h>

class wxDC;

namespace markpad::ui {

inline const wxColour Window(0xFF, 0xFF, 0xFF);
inline const wxColour SurfaceSubtle(0xF8, 0xF9, 0xFC);
inline const wxColour SurfaceSoft(0xF3, 0xF5, 0xF9);
inline const wxColour SurfaceHover(0xF1, 0xF4, 0xF9);
inline const wxColour SurfaceActive(0xEA, 0xF2, 0xFF);
inline const wxColour Border(0xE4, 0xE8, 0xF0);
inline const wxColour BorderSoft(0xED, 0xF0, 0xF5);
inline const wxColour BorderStrong(0xD5, 0xDC, 0xE8);
inline const wxColour Text(0x1B, 0x24, 0x32);
inline const wxColour TextSecondary(0x58, 0x65, 0x78);
inline const wxColour TextMuted(0x8C, 0x96, 0xA7);
inline const wxColour Accent(0x2F, 0x6F, 0xED);
inline const wxColour AccentStrong(0x23, 0x5C, 0xCF);
inline const wxColour AccentSoft(0xED, 0xF4, 0xFF);
inline const wxColour AccentLine(0xB9, 0xD2, 0xFF);
inline const wxColour Success(0x17, 0xA3, 0x6B);
inline const wxColour SuccessSoft(0xEA, 0xF8, 0xF1);
inline const wxColour Warning(0xB7, 0x79, 0x1F);
inline const wxColour WarningSoft(0xFF, 0xF8, 0xEB);
inline const wxColour Danger(0xC2, 0x3B, 0x3B);
inline const wxColour DangerSoft(0xFF, 0xF2, 0xF2);
inline const wxColour DiffAddBg(0xED, 0xF9, 0xF2);
inline const wxColour DiffAddText(0x17, 0x63, 0x3F);
inline const wxColour DiffDelBg(0xFF, 0xF1, 0xF1);
inline const wxColour DiffDelText(0xB4, 0x23, 0x18);
inline const wxColour SidebarBg(0xFB, 0xFC, 0xFE);
inline const wxColour HeaderBg(0xF9, 0xFA, 0xFC);
inline const wxColour DiffBg(0xFB, 0xFC, 0xFE);

// CSS px sizes are mapped to wx points for macOS (96 CSS px/in vs 72 pt/in).
wxFont UiFont(double px, int weight = wxFONTWEIGHT_NORMAL);
wxFont MonoFont(double px, int weight = wxFONTWEIGHT_NORMAL);

double TextWidth(wxDC& dc, const wxString& text, const wxFont& font);
wxString Ellipsize(wxDC& dc, const wxString& text, const wxFont& font, double maxWidth);
void DrawText(wxDC& dc, const wxString& text, double x, double y, double w, double h,
              const wxFont& font, const wxColour& colour,
              int align = wxALIGN_LEFT, bool ellipsize = false);

void FillRounded(wxGraphicsContext& gc, double x, double y, double w, double h, double radius,
                 const wxColour& fill, const wxColour* border = nullptr,
                 double borderWidth = 1.0);
double DrawPill(wxDC& dc, wxGraphicsContext& gc, const wxString& text, double x, double centerY,
                const wxFont& font, const wxColour& background, const wxColour& foreground,
                double height, double paddingX);

}  // namespace markpad::ui
