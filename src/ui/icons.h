#pragma once

#include <wx/colour.h>
#include <wx/graphics.h>

namespace markpad::ui {

enum class Icon {
    Folder,
    File,
    NewFile,
    NewFolder,
    Chevron,
    Refresh,
    Code,
    Eye,
    Columns,
    History,
    Branch,
    Check,
    Restore,
};

void DrawIcon(wxGraphicsContext& gc, Icon icon, double x, double y, double size,
              const wxColour& colour, double stroke = 1.65);

}  // namespace markpad::ui
