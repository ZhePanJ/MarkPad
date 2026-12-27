#pragma once

#include <functional>

#include <wx/dcgraph.h>
#include <wx/panel.h>

namespace markpad::ui {

class PaintPanel : public wxPanel {
public:
    using PaintFn = std::function<void(wxGCDC&, wxGraphicsContext&, const wxSize&)>;

    PaintPanel(wxWindow* parent, int height, const wxColour& background);
    explicit PaintPanel(wxWindow* parent, const wxColour& background = wxNullColour);

    void SetPaintFunction(PaintFn fn);
    void SetFixedHeight(int height);

private:
    void OnPaint(wxPaintEvent& event);

    PaintFn m_paintFn;
};

}  // namespace markpad::ui
