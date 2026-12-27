#include <string>

#include <wx/filedlg.h>
#include <wx/menu.h>
#include <wx/statusbr.h>
#include <wx/wx.h>

#include "reader/reader_panel.h"

using markpad::ReaderMode;
using markpad::ReaderPanel;

namespace {

constexpr int ID_CloseDocument = wxID_HIGHEST + 1;
constexpr int ID_ReloadDocument = wxID_HIGHEST + 2;
constexpr int ID_ModePreview = wxID_HIGHEST + 3;
constexpr int ID_ModeSource = wxID_HIGHEST + 4;
constexpr int ID_ModeSplit = wxID_HIGHEST + 5;

}  // namespace

// 临时宿主：Task 12 将由 MainFrame 替换。
class TempHostFrame : public wxFrame {
public:
    TempHostFrame()
        : wxFrame(nullptr, wxID_ANY, "MarkPad", wxDefaultPosition, wxSize(1120, 720))
    {
        BuildMenu();
        CreateStatusBar(2);

        m_reader = new ReaderPanel(this);
        auto* sizer = new wxBoxSizer(wxVERTICAL);
        sizer->Add(m_reader, 1, wxEXPAND);
        SetSizer(sizer);

        m_reader->onDocumentOpened = [this](const std::string&) { RefreshChrome(); };
        m_reader->onDocumentSaved = [this](const std::string&) { RefreshChrome(); };
        m_reader->onDirtyChanged = [this](bool) { RefreshChrome(); };
        m_reader->onModeChanged = [this](ReaderMode mode) {
            switch (mode) {
            case ReaderMode::Preview: GetMenuBar()->Check(ID_ModePreview, true); break;
            case ReaderMode::Source: GetMenuBar()->Check(ID_ModeSource, true); break;
            case ReaderMode::Split: GetMenuBar()->Check(ID_ModeSplit, true); break;
            }
            RefreshChrome();
        };

        Bind(wxEVT_MENU, &TempHostFrame::OnOpenDocument, this, wxID_OPEN);
        Bind(wxEVT_MENU, &TempHostFrame::OnCloseDocument, this, ID_CloseDocument);
        Bind(wxEVT_MENU, &TempHostFrame::OnSaveDocument, this, wxID_SAVE);
        Bind(wxEVT_MENU, &TempHostFrame::OnReloadDocument, this, ID_ReloadDocument);
        Bind(wxEVT_MENU, &TempHostFrame::OnExit, this, wxID_EXIT);
        Bind(wxEVT_MENU, &TempHostFrame::OnPreviewMode, this, ID_ModePreview);
        Bind(wxEVT_MENU, &TempHostFrame::OnSourceMode, this, ID_ModeSource);
        Bind(wxEVT_MENU, &TempHostFrame::OnSplitMode, this, ID_ModeSplit);
        Bind(wxEVT_CLOSE_WINDOW, &TempHostFrame::OnCloseWindow, this);

        RefreshChrome();
    }

private:
    void BuildMenu()
    {
        auto* menuBar = new wxMenuBar();

        auto* fileMenu = new wxMenu();
        fileMenu->Append(wxID_OPEN, wxString::FromUTF8("打开文档...\tCtrl+O"));
        fileMenu->Append(ID_CloseDocument, wxString::FromUTF8("关闭文档\tCtrl+W"));
        fileMenu->AppendSeparator();
        fileMenu->Append(wxID_SAVE, wxString::FromUTF8("保存\tCtrl+S"));
        fileMenu->Append(ID_ReloadDocument, wxString::FromUTF8("从磁盘重新加载"));
        fileMenu->AppendSeparator();
        fileMenu->Append(wxID_EXIT, wxString::FromUTF8("退出\tCtrl+Q"));
        menuBar->Append(fileMenu, wxString::FromUTF8("文件"));

        auto* viewMenu = new wxMenu();
        viewMenu->AppendRadioItem(ID_ModePreview, wxString::FromUTF8("预览\tCtrl+1"));
        viewMenu->AppendRadioItem(ID_ModeSource, wxString::FromUTF8("源码\tCtrl+2"));
        viewMenu->AppendRadioItem(ID_ModeSplit, wxString::FromUTF8("分栏\tCtrl+3"));
        viewMenu->Check(ID_ModePreview, true);
        menuBar->Append(viewMenu, wxString::FromUTF8("视图"));

        SetMenuBar(menuBar);
    }

    void RefreshChrome()
    {
        const std::string path = m_reader->CurrentPath();
        const bool dirty = m_reader->HasUnsavedChanges();
        if (path.empty()) {
            SetTitle("MarkPad");
            SetStatusText(wxString::FromUTF8("尚未打开文档"), 0);
        } else {
            wxString title = wxString::FromUTF8(("MarkPad - " + path).c_str());
            if (dirty) {
                title += " *";
            }
            SetTitle(title);
            SetStatusText(wxString::FromUTF8(("已打开：" + path).c_str()), 0);
        }
        SetStatusText(dirty ? wxString::FromUTF8("未保存") : wxString(), 1);
    }

    void OnOpenDocument(wxCommandEvent&)
    {
        wxFileDialog dialog(
            this, wxString::FromUTF8("打开 Markdown 文档"), wxEmptyString, wxEmptyString,
            wxString::FromUTF8("Markdown 文件 (*.md;*.markdown)|*.md;*.markdown|所有文件 (*.*)|*.*"),
            wxFD_OPEN | wxFD_FILE_MUST_EXIST);
        if (dialog.ShowModal() == wxID_OK) {
            m_reader->OpenDocument(dialog.GetPath().utf8_string());
        }
    }

    void OnCloseDocument(wxCommandEvent&) { m_reader->CloseDocument(); }
    void OnSaveDocument(wxCommandEvent&) { m_reader->Save(); }
    void OnReloadDocument(wxCommandEvent&) { m_reader->ReloadFromDisk(); }
    void OnExit(wxCommandEvent&) { Close(); }
    void OnPreviewMode(wxCommandEvent&) { m_reader->SetMode(ReaderMode::Preview); }
    void OnSourceMode(wxCommandEvent&) { m_reader->SetMode(ReaderMode::Source); }
    void OnSplitMode(wxCommandEvent&) { m_reader->SetMode(ReaderMode::Split); }

    void OnCloseWindow(wxCloseEvent& event)
    {
        if (!m_reader->CloseDocument()) {
            event.Veto();
            return;
        }
        event.Skip();
    }

    ReaderPanel* m_reader = nullptr;
};

class MarkPadApp : public wxApp {
public:
    bool OnInit() override
    {
        auto* frame = new TempHostFrame();
        frame->Centre();
        frame->Show();
        return true;
    }
};

wxIMPLEMENT_APP(MarkPadApp);
