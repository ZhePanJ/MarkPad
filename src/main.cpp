#include <wx/wx.h>

#include "app/main_frame.h"

class MarkPadApp : public wxApp {
public:
    bool OnInit() override
    {
        SetAppName("MarkPad");
        auto* frame = new markpad::MainFrame();
        frame->Show();
        return true;
    }
};

wxIMPLEMENT_APP(MarkPadApp);
