#pragma once

#include <wx/splitter.h>

namespace markpad::ui {

class StyledSplitter : public wxSplitterWindow {
public:
    explicit StyledSplitter(wxWindow* parent, long style = wxSP_LIVE_UPDATE);

protected:
    void DrawSash(wxDC& dc) override;
};

}  // namespace markpad::ui
