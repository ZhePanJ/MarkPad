#pragma once

#include <functional>
#include <vector>

#include <wx/control.h>

#include "ui/icons.h"

namespace markpad::ui {

class StyledButton : public wxControl {
public:
    enum class Kind { Primary, Secondary, Ghost };

    StyledButton(wxWindow* parent, wxWindowID id, const wxString& label,
                 Kind kind = Kind::Primary, int height = 29);

    void SetKind(Kind kind);
    Kind GetKind() const { return m_kind; }
    void SetLabel(const wxString& label) override;

protected:
    wxSize DoGetBestClientSize() const override;

private:
    void UpdateSize();
    void Activate();
    void OnPaint(wxPaintEvent& event);
    void OnMouseEnter(wxMouseEvent& event);
    void OnMouseLeave(wxMouseEvent& event);
    void OnMouseDown(wxMouseEvent& event);
    void OnMouseUp(wxMouseEvent& event);
    void OnKeyDown(wxKeyEvent& event);

    Kind m_kind = Kind::Primary;
    int m_height = 29;
    bool m_hover = false;
    bool m_pressed = false;
};

class IconButton : public wxControl {
public:
    IconButton(wxWindow* parent, wxWindowID id, Icon icon, const wxString& tooltip,
               int size = 28);

    void SetIcon(Icon icon);

protected:
    wxSize DoGetBestClientSize() const override;

private:
    void Activate();
    void OnPaint(wxPaintEvent& event);
    void OnMouseEnter(wxMouseEvent& event);
    void OnMouseLeave(wxMouseEvent& event);
    void OnMouseDown(wxMouseEvent& event);
    void OnMouseUp(wxMouseEvent& event);
    void OnKeyDown(wxKeyEvent& event);

    Icon m_icon = Icon::Folder;
    int m_size = 28;
    bool m_hover = false;
    bool m_pressed = false;
};

struct Segment {
    int id = 0;
    Icon icon = Icon::File;
    wxString label;
};

class SegmentedControl : public wxControl {
public:
    SegmentedControl(wxWindow* parent, std::vector<Segment> segments, int selectedId);

    void SetSelection(int id);
    int GetSelection() const { return m_selectedId; }
    std::function<void(int)> onSelect;

protected:
    wxSize DoGetBestClientSize() const override;

private:
    struct Layout {
        int id = 0;
        double x = 0;
        double width = 0;
    };

    void RecalcLayout();
    void HitTestAndSelect(int x, int y);
    void OnPaint(wxPaintEvent& event);
    void OnMotion(wxMouseEvent& event);
    void OnLeave(wxMouseEvent& event);
    void OnLeftDown(wxMouseEvent& event);
    void OnKeyDown(wxKeyEvent& event);

    std::vector<Segment> m_segments;
    std::vector<Layout> m_layout;
    int m_selectedId = 0;
    int m_hoverId = -1;
    double m_height = 34;
    double m_pad = 3;
    double m_segHeight = 26;
    double m_paddingX = 10;
    double m_iconSize = 13;
    double m_gap = 5;
};

class ToggleSwitch : public wxControl {
public:
    ToggleSwitch(wxWindow* parent, wxWindowID id, const wxString& label, bool value);

    void SetValue(bool value);
    bool GetValue() const { return m_value; }
    std::function<void(bool)> onToggle;

protected:
    wxSize DoGetBestClientSize() const override;

private:
    void Toggle();
    void OnPaint(wxPaintEvent& event);
    void OnLeftDown(wxMouseEvent& event);
    void OnKeyDown(wxKeyEvent& event);

    wxString m_label;
    bool m_value = false;
    double m_switchWidth = 28;
    double m_switchHeight = 16;
    double m_gap = 7;
};

}  // namespace markpad::ui
