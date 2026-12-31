#include "reader/reader_panel.h"

#include <algorithm>
#include <cstdint>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>
#include <system_error>

#include <wx/button.h>
#include <wx/clipbrd.h>
#include <wx/dataobj.h>
#include <wx/dialog.h>
#include <wx/listbox.h>
#include <wx/menu.h>
#include <wx/msgdlg.h>
#include <wx/sizer.h>
#include <wx/splitter.h>
#include <wx/stdpaths.h>
#include <wx/stattext.h>
#include <wx/stc/stc.h>
#include <wx/textctrl.h>
#include <wx/utils.h>
#include <wx/webview.h>

#include "annotations/anchor.h"
#include "reader/preview_document.h"
#include "ui/controls.h"
#include "ui/icons.h"
#include "ui/paint_panel.h"
#include "ui/styled_splitter.h"
#include "ui/theme.h"

namespace markpad {
namespace {

constexpr int kDebounceMs = 300;
constexpr int kPollIntervalMs = 250;
constexpr int kRenderTimerId = 10001;
constexpr int kPollTimerId = 10002;
constexpr uintptr_t kQueryActiveHeading = 1;
constexpr uintptr_t kQueryPendingScroll = 2;
constexpr int kAnnotationDialogDeleteId = wxID_HIGHEST + 400;
constexpr int kManageDialogEditId = wxID_HIGHEST + 401;
constexpr int kManageDialogDeleteId = wxID_HIGHEST + 402;
constexpr int kManageDialogReassociateId = wxID_HIGHEST + 403;
constexpr int kPreviewContextAddAnnotationId = wxID_HIGHEST + 404;

bool StartsWithIgnoreCase(std::string_view text, std::string_view prefix)
{
    if (text.size() < prefix.size()) {
        return false;
    }
    for (size_t i = 0; i < prefix.size(); ++i) {
        char a = text[i];
        char b = prefix[i];
        if (a >= 'A' && a <= 'Z') {
            a = static_cast<char>(a - 'A' + 'a');
        }
        if (b >= 'A' && b <= 'Z') {
            b = static_cast<char>(b - 'A' + 'a');
        }
        if (a != b) {
            return false;
        }
    }
    return true;
}

bool IsValidUtf8(std::string_view text)
{
    size_t i = 0;
    while (i < text.size()) {
        const unsigned char c = static_cast<unsigned char>(text[i]);
        if (c < 0x80) {
            ++i;
            continue;
        }
        int extra = 0;
        uint32_t codePoint = 0;
        if ((c & 0xE0) == 0xC0) {
            extra = 1;
            codePoint = c & 0x1F;
            if (codePoint < 2) {
                return false;  // overlong
            }
        } else if ((c & 0xF0) == 0xE0) {
            extra = 2;
            codePoint = c & 0x0F;
        } else if ((c & 0xF8) == 0xF0) {
            extra = 3;
            codePoint = c & 0x07;
            if (codePoint > 4) {
                return false;
            }
        } else {
            return false;
        }
        if (i + static_cast<size_t>(extra) >= text.size()) {
            return false;
        }
        for (int k = 1; k <= extra; ++k) {
            const unsigned char cc = static_cast<unsigned char>(text[i + static_cast<size_t>(k)]);
            if ((cc & 0xC0) != 0x80) {
                return false;
            }
            codePoint = (codePoint << 6) | (cc & 0x3F);
        }
        static constexpr uint32_t kMinCodePoint[] = {0, 0x80, 0x800, 0x10000};
        if (codePoint < kMinCodePoint[extra]) {
            return false;
        }
        if (codePoint >= 0xD800 && codePoint <= 0xDFFF) {
            return false;
        }
        if (codePoint > 0x10FFFF) {
            return false;
        }
        i += static_cast<size_t>(extra) + 1;
    }
    return true;
}

std::string NormalizeLineEndings(std::string_view text)
{
    std::string out;
    out.reserve(text.size());
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '\r') {
            if (i + 1 < text.size() && text[i + 1] == '\n') {
                ++i;
            }
            out.push_back('\n');
        } else {
            out.push_back(text[i]);
        }
    }
    return out;
}

std::string ConvertLineEndings(std::string_view lfText, const std::string& lineEnding)
{
    if (lineEnding != "\r\n") {
        return std::string(lfText);
    }
    std::string out;
    out.reserve(lfText.size() + lfText.size() / 32);
    for (char c : lfText) {
        if (c == '\n') {
            out += "\r\n";
        } else {
            out.push_back(c);
        }
    }
    return out;
}

bool WriteFileBytes(const std::string& path, const std::string& bytes)
{
    std::ofstream output(std::filesystem::u8path(path),
                         std::ios::binary | std::ios::trunc);
    if (!output.is_open()) {
        return false;
    }
    output.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    output.flush();
    const bool ok = output.good();
    output.close();
    return ok;
}

std::string BaseName(const std::string& path)
{
    const size_t slash = path.find_last_of('/');
    return slash == std::string::npos ? path : path.substr(slash + 1);
}

std::string ReplacePathSeparators(std::string text)
{
    std::string out;
    out.reserve(text.size() + 8);
    for (char c : text) {
        if (c == '/' || c == '\\') {
            out += " / ";
        } else {
            out.push_back(c);
        }
    }
    return out;
}

std::string EscapeJsString(std::string_view text)
{
    std::string out;
    out.reserve(text.size());
    for (char c : text) {
        switch (c) {
        case '\\': out += "\\\\"; break;
        case '\'': out += "\\'"; break;
        case '"': out += "\\\""; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '<': out += "\\x3c"; break;
        default: out.push_back(c); break;
        }
    }
    return out;
}

std::string BuildScrollScript(const std::string& id)
{
    return "String(window.markpadScrollToHeading ? window.markpadScrollToHeading('" +
           EscapeJsString(id) + "') : 'false')";
}

int HexValue(char c)
{
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    return -1;
}

std::string PercentDecode(std::string_view text)
{
    std::string out;
    out.reserve(text.size());
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '%' && i + 2 < text.size()) {
            const int hi = HexValue(text[i + 1]);
            const int lo = HexValue(text[i + 2]);
            if (hi >= 0 && lo >= 0) {
                out.push_back(static_cast<char>((hi << 4) | lo));
                i += 2;
                continue;
            }
        }
        out.push_back(text[i]);
    }
    return out;
}

bool ParsePreviewSelectionInfo(const std::string& content, const std::string& info,
                               size_t& start, size_t& end, std::string& error)
{
    error.clear();
    if (info.empty()) {
        error = "请先在预览中选择要标注的文本";
        return false;
    }
    if (info == "cross") {
        error = "暂不支持跨块标注，请在单个段落或块内选择。";
        return false;
    }
    const size_t first = info.find('|');
    const size_t second = first == std::string::npos ? std::string::npos : info.find('|', first + 1);
    if (first == std::string::npos || second == std::string::npos) {
        error = "预览选区信息无效";
        return false;
    }
    const auto parseSize = [](const std::string& text, size_t& out) {
        if (text.empty()) {
            return false;
        }
        size_t value = 0;
        for (char c : text) {
            if (c < '0' || c > '9') {
                return false;
            }
            value = value * 10 + static_cast<size_t>(c - '0');
        }
        out = value;
        return true;
    };
    size_t blockStart = 0;
    size_t blockEnd = 0;
    if (!parseSize(info.substr(0, first), blockStart) ||
        !parseSize(info.substr(first + 1, second - first - 1), blockEnd)) {
        error = "预览选区信息无效";
        return false;
    }
    blockStart = std::min(blockStart, content.size());
    blockEnd = std::min(blockEnd, content.size());
    if (blockEnd <= blockStart) {
        error = "预览选区信息无效";
        return false;
    }
    const std::string selected = PercentDecode(info.substr(second + 1));
    if (!selected.empty()) {
        const size_t pos = content.find(selected, blockStart);
        if (pos != std::string::npos && pos + selected.size() <= blockEnd) {
            start = pos;
            end = pos + selected.size();
            return true;
        }
    }
    start = blockStart;
    end = blockEnd;
    return true;
}

std::string DisplaySnippet(const std::string& text, size_t maxChars)
{
    wxString value = wxString::FromUTF8(text.data(), text.size());
    value.Replace("\n", " ");
    value.Replace("\r", " ");
    value.Replace("\t", " ");
    if (value.length() > maxChars) {
        value = value.Left(static_cast<size_t>(maxChars)) + wxString::FromUTF8("…");
    }
    return value.utf8_string();
}

std::string BuildAnnotationsScript(const std::vector<Annotation>& annotations)
{
    std::string items;
    for (const Annotation& annotation : annotations) {
        if (annotation.status != ReanchorStatus::Attached || annotation.anchor.quote.empty()) {
            continue;
        }
        if (!items.empty()) {
            items += ",";
        }
        items += "{id:'" + EscapeJsString(annotation.id) + "',start:" +
                 std::to_string(annotation.resolvedStart) +
                 ",end:" + std::to_string(annotation.resolvedEnd) + ",quote:'" +
                 EscapeJsString(annotation.anchor.quote) + "'}";
    }
    return "String(window.markpadSetAnnotations ? window.markpadSetAnnotations([" + items +
           "]) : 'false')";
}

class AnnotationEditDialog : public wxDialog {
public:
    AnnotationEditDialog(wxWindow* parent, const wxString& title, const std::string& initial,
                         bool allowDelete)
        : wxDialog(parent, wxID_ANY, title, wxDefaultPosition, wxDefaultSize,
                   wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER)
    {
        auto* root = new wxBoxSizer(wxVERTICAL);
        auto* label = new wxStaticText(this, wxID_ANY,
                                       wxString::FromUTF8("评论内容（可留空，仅高亮）："));
        m_text = new wxTextCtrl(this, wxID_ANY,
                                wxString::FromUTF8(initial.data(), initial.size()),
                                wxDefaultPosition, wxSize(420, 140), wxTE_MULTILINE);
        root->Add(label, 0, wxALL, 12);
        root->Add(m_text, 1, wxEXPAND | wxLEFT | wxRIGHT, 12);

        auto* buttons = new wxBoxSizer(wxHORIZONTAL);
        if (allowDelete) {
            auto* deleteButton = new wxButton(this, kAnnotationDialogDeleteId,
                                              wxString::FromUTF8("删除标注"));
            deleteButton->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
                m_deleted = true;
                EndModal(wxID_OK);
            });
            buttons->Add(deleteButton, 0, wxRIGHT, 8);
        }
        buttons->AddStretchSpacer(1);
        auto* cancelButton =
            new wxButton(this, wxID_CANCEL, wxString::FromUTF8("取消"));
        cancelButton->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { EndModal(wxID_CANCEL); });
        auto* saveButton = new wxButton(this, wxID_OK, wxString::FromUTF8("保存"));
        saveButton->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { EndModal(wxID_OK); });
        saveButton->SetDefault();
        buttons->Add(cancelButton, 0, wxRIGHT, 8);
        buttons->Add(saveButton, 0);
        root->Add(buttons, 0, wxEXPAND | wxALL, 12);

        SetSizerAndFit(root);
        CentreOnParent();
    }

    std::string Comment() const { return m_text->GetValue().utf8_string(); }
    bool Deleted() const { return m_deleted; }

private:
    wxTextCtrl* m_text = nullptr;
    bool m_deleted = false;
};

}  // namespace

ReaderPanel::ReaderPanel(wxWindow* parent)
    : wxPanel(parent, wxID_ANY),
      m_renderTimer(this, kRenderTimerId),
      m_pollTimer(this, kPollTimerId)
{
    SetBackgroundColour(ui::Window);
    auto* rootSizer = new wxBoxSizer(wxVERTICAL);

    m_docBar = new ui::PaintPanel(this, 52, ui::Window);
    m_docBar->SetPaintFunction([this](wxGCDC& dc, wxGraphicsContext& gc, const wxSize& size) {
        dc.SetPen(wxPen(ui::BorderSoft, 1));
        dc.DrawLine(0, size.y - 1, size.x, size.y - 1);

        const double iconX = 18.0;
        const double iconY = (size.y - 28.0) / 2.0;
        ui::FillRounded(gc, iconX, iconY, 28.0, 28.0, 8.0, ui::AccentSoft);
        ui::DrawIcon(gc, ui::Icon::File, iconX + 7.0, iconY + 7.0, 14.0, ui::Accent, 1.6);

        const bool hasDoc = !m_currentPath.empty();
        const wxString title = hasDoc ? wxString::FromUTF8(BaseName(m_currentPath))
                                      : wxString::FromUTF8("未打开文档");
        const wxString pathText = hasDoc
            ? wxString::FromUTF8(DisplayPath())
            : wxString::FromUTF8("从左侧目录选择一个 Markdown 文件");

        const double controlWidth = m_modeControl ? m_modeControl->GetBestSize().x : 0.0;
        const double rightEdge = size.x - 18.0 - controlWidth - 14.0;
        double contentRight = rightEdge;

        if (hasDoc) {
            const wxFont chipFont = ui::UiFont(10.5, wxFONTWEIGHT_MEDIUM);
            const wxString chipText =
                m_dirty ? wxString::FromUTF8("未保存") : wxString::FromUTF8("已保存");
            const double chipWidth =
                ui::TextWidth(dc, chipText, chipFont) + 26.0;
            const double chipX = rightEdge - chipWidth;
            const wxColour chipBg = m_dirty ? ui::WarningSoft : ui::SuccessSoft;
            const wxColour chipFg = m_dirty ? ui::Warning : ui::Success;
            ui::FillRounded(gc, chipX, size.y / 2.0 - 10.5, chipWidth, 21.0, 10.5, chipBg);
            ui::FillRounded(gc, chipX + 9.0, size.y / 2.0 - 2.0, 4.0, 4.0, 2.0, chipFg);
            ui::DrawText(dc, chipText, chipX + 17.0, size.y / 2.0 - 10.5, chipWidth - 22.0, 21.0,
                         chipFont, chipFg, wxALIGN_LEFT, true);
            contentRight = chipX - 12.0;
        }

        const double textX = 56.0;
        const double textWidth = std::max(0.0, contentRight - textX - 6.0);
        ui::DrawText(dc, title, textX, 9.0, textWidth, 20.0,
                     ui::UiFont(13.5, wxFONTWEIGHT_SEMIBOLD),
                     hasDoc ? ui::Text : ui::TextMuted, wxALIGN_LEFT, true);
        ui::DrawText(dc, pathText, textX, 28.0, textWidth, 17.0, ui::UiFont(11.0),
                     ui::TextMuted, wxALIGN_LEFT, true);
    });

    const int mode = static_cast<int>(m_mode);
    m_modeControl = new ui::SegmentedControl(
        m_docBar,
        { { static_cast<int>(ReaderMode::Source), ui::Icon::Code, wxString::FromUTF8("源码") },
          { static_cast<int>(ReaderMode::Preview), ui::Icon::Eye, wxString::FromUTF8("预览") },
          { static_cast<int>(ReaderMode::Split), ui::Icon::Columns, wxString::FromUTF8("分栏") } },
        mode);
    m_modeControl->onSelect = [this](int id) {
        SetMode(static_cast<ReaderMode>(id));
    };
    auto* docBarSizer = new wxBoxSizer(wxHORIZONTAL);
    docBarSizer->AddStretchSpacer(1);
    docBarSizer->Add(m_modeControl, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 18);
    m_docBar->SetSizer(docBarSizer);

    m_splitter = new ui::StyledSplitter(this, wxSP_LIVE_UPDATE);
    m_splitter->SetSashGravity(0.5);
    m_splitter->SetMinimumPaneSize(80);

    m_editor = new wxStyledTextCtrl(m_splitter, wxID_ANY, wxDefaultPosition, wxDefaultSize,
                                    wxBORDER_NONE);
    ConfigureEditor();

    m_webView = wxWebView::New(m_splitter, wxID_ANY, "about:blank", wxDefaultPosition,
                               wxDefaultSize, wxWebViewBackendDefault);
    if (m_webView) {
        m_webView->EnableContextMenu(true);
        m_messageChannelAvailable = m_webView->AddScriptMessageHandler("wx");
        m_webView->Bind(wxEVT_WEBVIEW_NAVIGATING, &ReaderPanel::OnWebViewNavigating, this);
        m_webView->Bind(wxEVT_WEBVIEW_LOADED, &ReaderPanel::OnWebViewLoaded, this);
        m_webView->Bind(wxEVT_WEBVIEW_SCRIPT_MESSAGE_RECEIVED, &ReaderPanel::OnScriptMessage,
                        this);
        m_webView->Bind(wxEVT_WEBVIEW_SCRIPT_RESULT, &ReaderPanel::OnScriptResult, this);
    }

    m_emptyView = new ui::PaintPanel(this, ui::Window);
    m_emptyView->SetPaintFunction([](wxGCDC& dc, wxGraphicsContext& gc, const wxSize& size) {
        const double cx = size.x / 2.0;
        const double cy = size.y / 2.0 - 10.0;
        ui::FillRounded(gc, cx - 27.0, cy - 72.0, 54.0, 54.0, 14.0, ui::SurfaceSubtle,
                        &ui::Border);
        ui::DrawIcon(gc, ui::Icon::File, cx - 11.0, cy - 56.0, 22.0, ui::TextMuted, 1.6);
        ui::DrawText(dc, wxString::FromUTF8("尚未打开文档"), cx - 220.0, cy - 4.0, 440.0, 24.0,
                     ui::UiFont(15.0, wxFONTWEIGHT_SEMIBOLD), ui::Text,
                     wxALIGN_CENTRE_HORIZONTAL);
        ui::DrawText(dc,
                     wxString::FromUTF8("从左侧目录选择文件，或通过「文件 → 打开文件夹」开始"),
                     cx - 280.0, cy + 26.0, 560.0, 20.0, ui::UiFont(12.0),
                     ui::TextSecondary, wxALIGN_CENTRE_HORIZONTAL, true);
    });

    rootSizer->Add(m_docBar, 0, wxEXPAND, 0);
    rootSizer->Add(m_emptyView, 1, wxEXPAND, 0);
    rootSizer->Add(m_splitter, 1, wxEXPAND, 0);
    SetSizer(rootSizer);

    m_splitter->Hide();
    m_emptyView->Show();
    Layout();

    Bind(wxEVT_STC_MODIFIED, &ReaderPanel::OnEditorModified, this);
    Bind(wxEVT_TIMER, &ReaderPanel::OnRenderTimer, this, kRenderTimerId);
    Bind(wxEVT_TIMER, &ReaderPanel::OnPollTimer, this, kPollTimerId);
}

ReaderPanel::~ReaderPanel()
{
    m_renderTimer.Stop();
    m_pollTimer.Stop();
    if (m_webView) {
        m_webView->Stop();
        m_webView->RemoveScriptMessageHandler("wx");
    }
}

void ReaderPanel::ConfigureEditor()
{
    m_editor->SetCodePage(wxSTC_CP_UTF8);
    m_editor->SetEOLMode(wxSTC_EOL_LF);
    m_editor->SetWrapMode(wxSTC_WRAP_WORD);
    m_editor->SetTabWidth(4);
    m_editor->SetUseTabs(false);

    const wxColour editorBg(0xFC, 0xFD, 0xFF);
    m_editor->SetBackgroundColour(editorBg);
    m_editor->StyleSetBackground(wxSTC_STYLE_DEFAULT, editorBg);
    m_editor->StyleSetForeground(wxSTC_STYLE_DEFAULT, wxColour(0x39, 0x46, 0x5A));
    m_editor->StyleSetFont(wxSTC_STYLE_DEFAULT, ui::MonoFont(13.0));
    m_editor->StyleClearAll();

    m_editor->SetLexer(wxSTC_LEX_MARKDOWN);
    m_editor->StyleClearAll();
    m_editor->StyleSetBackground(wxSTC_STYLE_DEFAULT, editorBg);
    m_editor->StyleSetForeground(wxSTC_STYLE_DEFAULT, wxColour(0x39, 0x46, 0x5A));
    m_editor->StyleSetFont(wxSTC_STYLE_DEFAULT, ui::MonoFont(13.0));

    const wxColour headingColour(0x24, 0x57, 0xC5);
    for (int style : { wxSTC_MARKDOWN_HEADER1, wxSTC_MARKDOWN_HEADER2,
                       wxSTC_MARKDOWN_HEADER3, wxSTC_MARKDOWN_HEADER4,
                       wxSTC_MARKDOWN_HEADER5, wxSTC_MARKDOWN_HEADER6 }) {
        m_editor->StyleSetBold(style, true);
        m_editor->StyleSetForeground(style, headingColour);
    }
    m_editor->StyleSetBold(wxSTC_MARKDOWN_STRONG1, true);
    m_editor->StyleSetForeground(wxSTC_MARKDOWN_STRONG1, wxColour(0x17, 0x20, 0x30));
    m_editor->StyleSetBold(wxSTC_MARKDOWN_STRONG2, true);
    m_editor->StyleSetForeground(wxSTC_MARKDOWN_STRONG2, wxColour(0x17, 0x20, 0x30));
    m_editor->StyleSetItalic(wxSTC_MARKDOWN_EM1, true);
    m_editor->StyleSetItalic(wxSTC_MARKDOWN_EM2, true);
    m_editor->StyleSetForeground(wxSTC_MARKDOWN_BLOCKQUOTE, wxColour(0x6F, 0x7F, 0x96));
    m_editor->StyleSetItalic(wxSTC_MARKDOWN_BLOCKQUOTE, true);
    m_editor->StyleSetForeground(wxSTC_MARKDOWN_CODE, wxColour(0xB4, 0x53, 0x09));
    m_editor->StyleSetForeground(wxSTC_MARKDOWN_CODE2, wxColour(0xB4, 0x53, 0x09));
    m_editor->StyleSetForeground(wxSTC_MARKDOWN_CODEBK, wxColour(0x83, 0x91, 0xA6));
    m_editor->StyleSetForeground(wxSTC_MARKDOWN_LINK, ui::Accent);
    m_editor->StyleSetForeground(wxSTC_MARKDOWN_ULIST_ITEM, ui::Accent);
    m_editor->StyleSetForeground(wxSTC_MARKDOWN_OLIST_ITEM, ui::Accent);
    m_editor->StyleSetForeground(wxSTC_MARKDOWN_HRULE, wxColour(0xB1, 0xBC, 0xCD));

    m_editor->StyleSetForeground(wxSTC_STYLE_LINENUMBER, wxColour(0xB1, 0xBC, 0xCD));
    m_editor->StyleSetBackground(wxSTC_STYLE_LINENUMBER, editorBg);
    m_editor->SetMarginType(0, wxSTC_MARGIN_NUMBER);
    m_editor->SetMarginWidth(0, 46);
    m_editor->SetMarginLeft(0);
    m_editor->SetMarginBackground(0, editorBg);

    m_editor->SetCaretLineVisible(true);
    m_editor->SetCaretLineBackground(wxColour(0xF1, 0xF6, 0xFF));
    m_editor->SetCaretForeground(wxColour(0x24, 0x57, 0xC5));
    m_editor->SetSelBackground(true, wxColour(0xDC, 0xE9, 0xFF));
    m_editor->SetSelForeground(true, ui::Text);
    m_editor->SetExtraAscent(3);
    m_editor->SetExtraDescent(3);
    m_editor->SetReadOnly(true);
}

void ReaderPanel::SetEditorText(const std::string& lfContent)
{
    m_loading = true;
    m_editor->SetReadOnly(false);
    m_editor->SetText(wxString::FromUTF8(lfContent.data(), lfContent.size()));
    m_editor->EmptyUndoBuffer();
    m_editor->SetSavePoint();
    m_loading = false;
}

std::string ReaderPanel::EditorContent() const
{
    return m_editor->GetText().utf8_string();
}

void ReaderPanel::SetPreviewHtml(const std::string& bodyHtml)
{
    if (!m_webView) {
        return;
    }
    m_pendingScrollId.clear();
    m_activeHeadingId.clear();
    m_activeQueryInFlight = false;
    m_pollTimer.Stop();
    const std::string document =
        BuildPreviewDocument(bodyHtml, BaseName(m_currentPath), m_currentPath);
    m_webView->SetPage(wxString::FromUTF8(document.data(), document.size()), "about:blank");
}

bool ReaderPanel::LoadFile(const std::string& path, std::string& normalized,
                           std::string& lineEnding, wxString& errorMessage) const
{
    const std::filesystem::path fsPath = std::filesystem::u8path(path);
    std::error_code error;
    if (!std::filesystem::is_regular_file(fsPath, error) || error) {
        errorMessage = wxString::FromUTF8(("无法读取文件：" + path).c_str());
        return false;
    }
    std::ifstream input(fsPath, std::ios::binary);
    if (!input.is_open()) {
        errorMessage = wxString::FromUTF8(("无法读取文件：" + path).c_str());
        return false;
    }
    std::string bytes((std::istreambuf_iterator<char>(input)),
                      std::istreambuf_iterator<char>());
    if (input.bad()) {
        errorMessage = wxString::FromUTF8(("读取文件失败：" + path).c_str());
        return false;
    }
    if (bytes.size() >= 3 && static_cast<unsigned char>(bytes[0]) == 0xEF &&
        static_cast<unsigned char>(bytes[1]) == 0xBB &&
        static_cast<unsigned char>(bytes[2]) == 0xBF) {
        bytes.erase(0, 3);
    }
    if (!IsValidUtf8(bytes)) {
        errorMessage = wxString::FromUTF8(("文件不是有效的 UTF-8 文本：" + path).c_str());
        return false;
    }
    lineEnding = bytes.find("\r\n") != std::string::npos ? "\r\n" : "\n";
    normalized = NormalizeLineEndings(bytes);
    return true;
}

bool ReaderPanel::OpenDocument(const std::string& path)
{
    if (path.empty()) {
        return false;
    }
    if (!ConfirmDiscardOrSave()) {
        return false;
    }

    std::string normalized;
    std::string lineEnding;
    wxString errorMessage;
    if (!LoadFile(path, normalized, lineEnding, errorMessage)) {
        wxMessageBox(errorMessage, "MarkPad", wxOK | wxICON_ERROR, this);
        return false;
    }

    m_renderTimer.Stop();
    m_currentPath = path;
    m_lineEnding = lineEnding;
    m_lastDiskContent = normalized;
    m_reportedExternalContent.clear();
    m_hasReportedExternalContent = false;

    SetEditorText(normalized);

    RenderResult rendered = RenderMarkdown(normalized, true);
    SetPreviewHtml(rendered.html);
    m_previewDirty = false;
    m_dirty = false;
    UpdateModeLayout();
    RefreshDocBar();
    LoadAnnotationsForDocument(normalized);

    if (onDocumentOpened) {
        onDocumentOpened(m_currentPath);
    }
    if (onDirtyChanged) {
        onDirtyChanged(false);
    }
    if (onOutlineChanged) {
        onOutlineChanged(rendered.outline);
    }
    return true;
}

bool ReaderPanel::ConfirmDiscardOrSave()
{
    if (!m_dirty) {
        return true;
    }
    wxMessageDialog dialog(this,
                           wxString::FromUTF8("当前文档有未保存的修改，是否保存？"),
                           "MarkPad", wxYES_NO | wxCANCEL | wxICON_WARNING);
    dialog.SetYesNoCancelLabels(wxString::FromUTF8("保存"), wxString::FromUTF8("不保存"),
                                wxString::FromUTF8("取消"));
    const int result = dialog.ShowModal();
    if (result == wxID_YES) {
        return Save();
    }
    if (result == wxID_NO) {
        return true;
    }
    return false;
}

bool ReaderPanel::CloseDocument()
{
    if (m_currentPath.empty()) {
        return true;
    }
    if (!ConfirmDiscardOrSave()) {
        return false;
    }

    m_renderTimer.Stop();
    m_pollTimer.Stop();
    m_loading = true;
    m_editor->SetReadOnly(true);
    m_editor->SetText(wxString());
    m_editor->EmptyUndoBuffer();
    m_editor->SetSavePoint();
    m_loading = false;

    m_currentPath.clear();
    m_lineEnding = "\n";
    m_lastDiskContent.clear();
    m_reportedExternalContent.clear();
    m_hasReportedExternalContent = false;
    m_dirty = false;
    m_previewDirty = false;
    m_annotations.clear();
    m_annotationPath.clear();
    m_annotationsCorrupted = false;
    m_annotationsLoaded = false;
    const bool hadActiveHeading = !m_activeHeadingId.empty();
    m_activeHeadingId.clear();
    m_pendingScrollId.clear();
    m_activeQueryInFlight = false;

    if (m_webView) {
        m_webView->SetPage(wxString(), "about:blank");
    }
    UpdateModeLayout();
    RefreshDocBar();

    if (onDocumentOpened) {
        onDocumentOpened("");
    }
    if (onDirtyChanged) {
        onDirtyChanged(false);
    }
    if (onOutlineChanged) {
        onOutlineChanged({});
    }
    if (hadActiveHeading && onActiveHeadingChanged) {
        onActiveHeadingChanged("");
    }
    return true;
}

bool ReaderPanel::Save()
{
    if (m_currentPath.empty() || !m_dirty) {
        return true;
    }
    const std::string lfContent = NormalizeLineEndings(EditorContent());
    const std::string bytes = ConvertLineEndings(lfContent, m_lineEnding);
    if (!WriteFileBytes(m_currentPath, bytes)) {
        wxMessageBox(wxString::FromUTF8(("保存失败：无法写入文件 " + m_currentPath).c_str()),
                     "MarkPad", wxOK | wxICON_ERROR, this);
        return false;
    }

    m_renderTimer.Stop();
    m_loading = true;
    m_editor->SetSavePoint();
    m_loading = false;
    m_dirty = false;
    m_lastDiskContent = lfContent;
    m_reportedExternalContent.clear();
    m_hasReportedExternalContent = false;

    RenderResult rendered = RenderMarkdown(lfContent, true);
    SetPreviewHtml(rendered.html);
    m_previewDirty = false;
    ReanchorAnnotations(lfContent, true);

    RefreshDocBar();
    if (onDirtyChanged) {
        onDirtyChanged(false);
    }
    if (onOutlineChanged) {
        onOutlineChanged(rendered.outline);
    }
    if (onDocumentSaved) {
        onDocumentSaved(m_currentPath);
    }
    return true;
}

void ReaderPanel::ApplyLoadedContent(const std::string& normalized,
                                     const std::string& lineEnding)
{
    m_renderTimer.Stop();
    m_lineEnding = lineEnding;
    SetEditorText(normalized);

    RenderResult rendered = RenderMarkdown(normalized, true);
    SetPreviewHtml(rendered.html);
    m_previewDirty = false;
    m_dirty = false;
    m_lastDiskContent = normalized;
    m_reportedExternalContent.clear();
    m_hasReportedExternalContent = false;
    UpdateModeLayout();
    RefreshDocBar();
    ReanchorAnnotations(normalized, true);

    if (onOutlineChanged) {
        onOutlineChanged(rendered.outline);
    }
}

void ReaderPanel::ReloadFromDisk()
{
    if (m_currentPath.empty()) {
        return;
    }
    const std::string path = m_currentPath;
    std::string normalized;
    std::string lineEnding;
    wxString errorMessage;
    if (!LoadFile(path, normalized, lineEnding, errorMessage)) {
        wxMessageBox(errorMessage, "MarkPad", wxOK | wxICON_ERROR, this);
        return;
    }

    const bool wasDirty = m_dirty;
    ApplyLoadedContent(normalized, lineEnding);
    if (wasDirty && onDirtyChanged) {
        onDirtyChanged(false);
    }
}

ReaderPanel::ExternalReloadResult ReaderPanel::ReloadIfChangedFromDisk()
{
    if (m_currentPath.empty()) {
        return ExternalReloadResult::NoChange;
    }
    std::string normalized;
    std::string lineEnding;
    wxString errorMessage;
    if (!LoadFile(m_currentPath, normalized, lineEnding, errorMessage)) {
        return ExternalReloadResult::ReadFailed;
    }
    if (normalized == m_lastDiskContent) {
        m_lineEnding = lineEnding;
        m_reportedExternalContent.clear();
        m_hasReportedExternalContent = false;
        return ExternalReloadResult::NoChange;
    }
    if (m_dirty) {
        if (m_hasReportedExternalContent && normalized == m_reportedExternalContent) {
            return ExternalReloadResult::NoChange;
        }
        m_reportedExternalContent = normalized;
        m_hasReportedExternalContent = true;
        return ExternalReloadResult::UnsavedLocalEdits;
    }

    ApplyLoadedContent(normalized, lineEnding);
    return ExternalReloadResult::Reloaded;
}

bool ReaderPanel::HasUnsavedChanges() const
{
    return m_dirty;
}

std::string ReaderPanel::CurrentPath() const
{
    return m_currentPath;
}

void ReaderPanel::SetMode(ReaderMode mode)
{
    if (m_modeControl) {
        m_modeControl->SetSelection(static_cast<int>(mode));
    }
    if (m_mode == mode) {
        return;
    }
    m_mode = mode;
    UpdateModeLayout();
    if (!m_currentPath.empty() && m_previewDirty &&
        (mode == ReaderMode::Preview || mode == ReaderMode::Split)) {
        m_renderTimer.Stop();
        RenderPreviewAndOutline(true);
    }
    if (onModeChanged) {
        onModeChanged(mode);
    }
}

void ReaderPanel::SetWorkspaceRoot(const std::string& root)
{
    if (m_workspaceRoot == root) {
        return;
    }
    m_workspaceRoot = root;
    RefreshDocBar();
}

std::string ReaderPanel::DisplayPath() const
{
    if (m_currentPath.empty()) {
        return "";
    }
    if (m_workspaceRoot.empty()) {
        return BaseName(m_currentPath);
    }
    std::error_code ec;
    const std::filesystem::path rootPath = std::filesystem::weakly_canonical(
        std::filesystem::u8path(m_workspaceRoot), ec);
    if (ec) {
        return BaseName(m_currentPath);
    }
    ec.clear();
    const std::filesystem::path filePath = std::filesystem::weakly_canonical(
        std::filesystem::u8path(m_currentPath), ec);
    if (ec) {
        return BaseName(m_currentPath);
    }
    const std::filesystem::path relative = std::filesystem::relative(filePath, rootPath, ec);
    if (ec || relative.empty() || relative.is_absolute()) {
        return BaseName(m_currentPath);
    }
    const std::string generic = relative.generic_string();
    if (generic.rfind("..", 0) == 0) {
        return BaseName(m_currentPath);
    }
    return ReplacePathSeparators(generic);
}

void ReaderPanel::RefreshDocBar()
{
    if (m_docBar) {
        m_docBar->Refresh();
    }
}

ReaderMode ReaderPanel::GetMode() const
{
    return m_mode;
}

void ReaderPanel::ScrollToHeading(const std::string& id)
{
    if (id.empty() || m_currentPath.empty()) {
        return;
    }
    if (m_mode == ReaderMode::Source) {
        const RenderResult rendered = RenderMarkdown(NormalizeLineEndings(EditorContent()));
        const auto found = std::find_if(
            rendered.outline.begin(), rendered.outline.end(),
            [&id](const Heading& heading) { return heading.id == id; });
        if (found == rendered.outline.end()) {
            return;
        }
        m_pendingScrollId.clear();
        m_editor->GotoLine(std::max(0, found->line));
        UpdateActiveHeading(id);
        return;
    }
    const bool needRender = m_previewDirty;
    if (needRender) {
        m_renderTimer.Stop();
        RenderPreviewAndOutline(true);
    }
    m_pendingScrollId = id;
    RequestPendingScroll();
}

void ReaderPanel::UpdateModeLayout()
{
    if (!m_splitter || !m_emptyView) {
        return;
    }
    if (m_currentPath.empty()) {
        m_splitter->Hide();
        m_emptyView->Show();
        Layout();
        return;
    }
    m_emptyView->Hide();
    m_splitter->Show();

    if (m_mode == ReaderMode::Split) {
        m_editor->Show();
        if (m_webView) {
            m_webView->Show();
        }
        if (!m_splitter->IsSplit()) {
            const int width = m_splitter->GetClientSize().GetWidth();
            m_splitter->SplitVertically(m_editor, m_webView, width > 0 ? width / 2 : 300);
        }
    } else {
        wxWindow* visiblePane =
            (m_mode == ReaderMode::Source) ? static_cast<wxWindow*>(m_editor)
                                           : static_cast<wxWindow*>(m_webView);
        wxWindow* hiddenPane =
            (m_mode == ReaderMode::Source) ? static_cast<wxWindow*>(m_webView)
                                           : static_cast<wxWindow*>(m_editor);
        if (!visiblePane) {
            return;
        }
        if (hiddenPane) {
            hiddenPane->Hide();
        }
        visiblePane->Show();
        if (m_splitter->IsSplit() && hiddenPane) {
            m_splitter->Unsplit(hiddenPane);
        }
        if (m_splitter->GetWindow1() != visiblePane) {
            m_splitter->Initialize(visiblePane);
        }
        visiblePane->Show();
    }
    m_splitter->UpdateSize();
    m_splitter->Layout();
    Layout();
}

void ReaderPanel::RenderPreviewAndOutline(bool updatePreview)
{
    if (m_currentPath.empty()) {
        return;
    }
    const std::string content = NormalizeLineEndings(EditorContent());
    RenderResult rendered = RenderMarkdown(content, true);
    if (updatePreview) {
        SetPreviewHtml(rendered.html);
        m_previewDirty = false;
    }
    ReanchorAnnotations(content, false);
    if (onOutlineChanged) {
        onOutlineChanged(rendered.outline);
    }
}

void ReaderPanel::UpdateDirty(bool dirty)
{
    if (m_dirty == dirty) {
        return;
    }
    m_dirty = dirty;
    RefreshDocBar();
    if (onDirtyChanged) {
        onDirtyChanged(dirty);
    }
}

void ReaderPanel::OnEditorModified(wxStyledTextEvent& event)
{
    if (m_loading || m_currentPath.empty()) {
        return;
    }
    const int modification = event.GetModificationType();
    if ((modification & (wxSTC_MOD_INSERTTEXT | wxSTC_MOD_DELETETEXT)) == 0) {
        return;
    }
    UpdateDirty(m_editor->GetModify());
    m_previewDirty = true;
    if (m_mode == ReaderMode::Split || m_mode == ReaderMode::Source) {
        m_renderTimer.StartOnce(kDebounceMs);
    }
}

void ReaderPanel::OnRenderTimer(wxTimerEvent&)
{
    if (m_currentPath.empty()) {
        return;
    }
    if (m_mode == ReaderMode::Split) {
        RenderPreviewAndOutline(true);
    } else if (m_mode == ReaderMode::Source) {
        m_previewDirty = true;
        RenderPreviewAndOutline(false);
    }
}

void ReaderPanel::OnPollTimer(wxTimerEvent&)
{
    if (m_currentPath.empty() || m_messageChannelAvailable) {
        return;
    }
    RequestActiveHeadingPoll();
}

void ReaderPanel::OnWebViewNavigating(wxWebViewEvent& event)
{
    const std::string url = event.GetURL().utf8_string();
    if (StartsWithIgnoreCase(url, "http://") || StartsWithIgnoreCase(url, "https://") ||
        StartsWithIgnoreCase(url, "mailto:")) {
        event.Veto();
        wxLaunchDefaultBrowser(event.GetURL());
        return;
    }
    if (url.empty() || url == "about:blank" || url.rfind("#", 0) == 0 ||
        StartsWithIgnoreCase(url, "about:blank#")) {
        event.Skip();
        return;
    }
    event.Veto();
}

void ReaderPanel::OnWebViewLoaded(wxWebViewEvent& event)
{
    event.Skip();
    m_activeQueryInFlight = false;
    if (!m_currentPath.empty()) {
        ApplyPreviewAnnotations();
        if (!m_pendingScrollId.empty()) {
            RequestPendingScroll();
        }
        if (!m_messageChannelAvailable) {
            if (!m_pollTimer.IsRunning()) {
                m_pollTimer.Start(kPollIntervalMs);
            }
            RequestActiveHeadingPoll();
        }
    }
}

void ReaderPanel::OnScriptMessage(wxWebViewEvent& event)
{
    event.Skip();
    if (m_currentPath.empty()) {
        return;
    }
    if (m_messageChannelAvailable && event.GetMessageHandler() == "wx") {
        const std::string message = event.GetString().utf8_string();
        const std::string prefix = "annotation:";
        if (message.compare(0, prefix.size(), prefix) == 0) {
            EditAnnotation(message.substr(prefix.size()));
            return;
        }
        const std::string contextPrefix = "annotation-context:";
        if (message.compare(0, contextPrefix.size(), contextPrefix) == 0) {
            const std::string info = message.substr(contextPrefix.size());
            CallAfter([this, info]() { ShowPreviewContextMenu(info); });
            return;
        }
        UpdateActiveHeading(message);
    }
}

void ReaderPanel::OnScriptResult(wxWebViewEvent& event)
{
    event.Skip();
    const uintptr_t tag = reinterpret_cast<uintptr_t>(event.GetClientData());
    const std::string result = event.GetString().utf8_string();
    if (tag == kQueryActiveHeading) {
        m_activeQueryInFlight = false;
        UpdateActiveHeading(result);
    } else if (tag == kQueryPendingScroll) {
        if (result == "true") {
            m_pendingScrollId.clear();
        }
    }
}

void ReaderPanel::UpdateActiveHeading(const std::string& id)
{
    if (m_currentPath.empty()) {
        return;
    }
    if (id == m_activeHeadingId) {
        return;
    }
    m_activeHeadingId = id;
    if (onActiveHeadingChanged) {
        onActiveHeadingChanged(id);
    }
}

void ReaderPanel::RequestPendingScroll()
{
    if (!m_webView || m_pendingScrollId.empty() || m_scriptBusy) {
        return;
    }
    m_scriptBusy = true;
    const std::string script = BuildScrollScript(m_pendingScrollId);
    wxString result;
    const bool ok = m_webView->RunScript(wxString::FromUTF8(script.data(), script.size()), &result);
    m_scriptBusy = false;
    if (ok && result == "true") {
        m_pendingScrollId.clear();
    }
}

void ReaderPanel::RequestActiveHeadingPoll()
{
    if (!m_webView || m_activeQueryInFlight || m_scriptBusy) {
        return;
    }
    m_activeQueryInFlight = true;
    m_scriptBusy = true;
    wxString result;
    const bool ok =
        m_webView->RunScript(wxString("String(window.markpadActiveHeading || '')"), &result);
    m_scriptBusy = false;
    m_activeQueryInFlight = false;
    if (ok) {
        UpdateActiveHeading(result.utf8_string());
    }
}

std::string ReaderPanel::AnnotationSidecarPath() const
{
    if (m_currentPath.empty()) {
        return "";
    }
    const std::string dataDir = wxStandardPaths::Get().GetUserDataDir().utf8_string();
    return ResolveAnnotationSidecarPath(m_currentPath, m_workspaceRoot, dataDir);
}

void ReaderPanel::LoadAnnotationsForDocument(const std::string& normalizedContent)
{
    m_annotations.clear();
    m_annotationPath = AnnotationSidecarPath();
    m_annotationsCorrupted = false;
    m_annotationsLoaded = true;
    if (m_annotationPath.empty()) {
        RefreshAnnotationHighlights();
        return;
    }
    AnnotationLoadResult loaded = LoadAnnotations(m_annotationPath);
    if (loaded.corrupted) {
        std::error_code ec;
        const std::filesystem::path original = std::filesystem::u8path(m_annotationPath);
        std::filesystem::path backup = original;
        backup += ".corrupt";
        std::filesystem::copy_file(original, backup,
                                   std::filesystem::copy_options::overwrite_existing, ec);
        if (ec) {
            m_annotationsCorrupted = true;
        }
        wxMessageBox(wxString::FromUTF8("标注文件格式损坏，已按无标注打开并备份原文件。"),
                     "MarkPad", wxOK | wxICON_WARNING, this);
        RefreshAnnotationHighlights();
        return;
    }
    m_annotations = std::move(loaded.annotations);
    ReanchorAnnotations(normalizedContent, false);
}

void ReaderPanel::ReanchorAnnotations(const std::string& content, bool persist)
{
    for (Annotation& annotation : m_annotations) {
        const ReanchorResult result = ReanchorAnnotation(annotation.anchor, content);
        if (result.status == ReanchorStatus::Attached) {
            annotation.status = ReanchorStatus::Attached;
            annotation.resolvedStart = result.start;
            annotation.resolvedEnd = result.end;
            annotation.anchor = result.anchor;
        } else {
            annotation.status = ReanchorStatus::Orphan;
            annotation.resolvedStart = 0;
            annotation.resolvedEnd = 0;
        }
    }
    RefreshAnnotationHighlights();
    if (persist) {
        SaveAnnotationsToDisk();
    }
}

bool ReaderPanel::SaveAnnotationsToDisk()
{
    if (m_annotationPath.empty() || m_annotationsCorrupted) {
        return false;
    }
    std::error_code ec;
    if (m_annotations.empty() && !std::filesystem::exists(std::filesystem::u8path(m_annotationPath), ec)) {
        return true;
    }
    std::string documentLabel = m_currentPath;
    if (!m_workspaceRoot.empty()) {
        ec.clear();
        const std::filesystem::path root =
            std::filesystem::weakly_canonical(std::filesystem::u8path(m_workspaceRoot), ec);
        if (!ec) {
            ec.clear();
            const std::filesystem::path doc =
                std::filesystem::weakly_canonical(std::filesystem::u8path(m_currentPath), ec);
            if (!ec) {
                ec.clear();
                const std::filesystem::path rel = std::filesystem::relative(doc, root, ec);
                if (!ec && !rel.empty() && !rel.is_absolute()) {
                    documentLabel = rel.generic_string();
                }
            }
        }
    }
    return SaveAnnotations(m_annotationPath, documentLabel, m_annotations);
}

void ReaderPanel::ApplyPreviewAnnotations()
{
    if (!m_webView || m_currentPath.empty()) {
        return;
    }
    const std::string script = BuildAnnotationsScript(m_annotations);
    wxString result;
    m_webView->RunScript(wxString::FromUTF8(script.data(), script.size()), &result);
}

void ReaderPanel::RefreshAnnotationHighlights()
{
    ApplyPreviewAnnotations();
}

bool ReaderPanel::ResolvePreviewSelection(const std::string& content, size_t& start, size_t& end,
                                          std::string& error)
{
    error.clear();
    if (m_mode == ReaderMode::Source) {
        error = "请切换到预览模式后选择要标注的文本";
        return false;
    }
    if (!m_webView) {
        error = "预览视图不可用";
        return false;
    }
    wxString result;
    const bool ok = m_webView->RunScript(
        wxString("String(window.markpadGetSelectionInfo ? window.markpadGetSelectionInfo() : '')"),
        &result);
    if (!ok) {
        error = "无法读取预览选区";
        return false;
    }
    return ParsePreviewSelectionInfo(content, result.utf8_string(), start, end, error);
}

void ReaderPanel::AddAnnotationFromPreviewInfo(const std::string& info)
{
    if (m_currentPath.empty()) {
        wxMessageBox(wxString::FromUTF8("请先打开一个文档。"), "MarkPad", wxOK | wxICON_INFORMATION,
                     this);
        return;
    }
    const std::string content = NormalizeLineEndings(EditorContent());
    size_t start = 0;
    size_t end = 0;
    std::string error;
    if (!ParsePreviewSelectionInfo(content, info, start, end, error)) {
        if (!error.empty()) {
            wxMessageBox(wxString::FromUTF8(error.c_str()), "MarkPad", wxOK | wxICON_INFORMATION,
                         this);
        }
        return;
    }
    BlockSpan block;
    if (!FindEnclosingBlock(content, start, end, &block)) {
        wxMessageBox(wxString::FromUTF8("暂不支持跨块标注，请在单个段落或块内选择。"), "MarkPad",
                     wxOK | wxICON_INFORMATION, this);
        return;
    }
    CreateAnnotation(content, start, end);
}

void ReaderPanel::ShowPreviewContextMenu(const std::string& selectionInfo)
{
    if (!m_webView || m_currentPath.empty()) {
        return;
    }
    wxMenu menu;
    menu.Append(wxID_COPY, wxString::FromUTF8("复制"));
    menu.AppendSeparator();
    menu.Append(kPreviewContextAddAnnotationId, wxString::FromUTF8("添加标注…"));
    wxPoint position = m_webView->ScreenToClient(wxGetMousePosition());
    const int selected = m_webView->GetPopupMenuSelectionFromUser(menu, position);
    if (selected == kPreviewContextAddAnnotationId) {
        AddAnnotationFromPreviewInfo(selectionInfo);
    } else if (selected == wxID_COPY) {
        CopyPreviewSelection();
    }
}

void ReaderPanel::CopyPreviewSelection()
{
    if (!m_webView) {
        return;
    }
    wxString text;
    const bool ok = m_webView->RunScript(
        wxString("String(window.getSelection ? window.getSelection().toString() : '')"), &text);
    if (!ok || text.empty()) {
        return;
    }
    if (wxTheClipboard->Open()) {
        wxTheClipboard->SetData(new wxTextDataObject(text));
        wxTheClipboard->Close();
    }
}

void ReaderPanel::CreateAnnotation(const std::string& content, size_t start, size_t end)
{
    if (start >= end || end > content.size()) {
        return;
    }
    const AnnotationAnchor anchor = BuildAnchor(content, start, end);
    if (anchor.quote.empty()) {
        wxMessageBox(wxString::FromUTF8("选区内容为空，无法创建标注。"), "MarkPad",
                     wxOK | wxICON_INFORMATION, this);
        return;
    }
    AnnotationEditDialog dialog(this, wxString::FromUTF8("添加标注"), "", false);
    if (dialog.ShowModal() != wxID_OK) {
        return;
    }
    Annotation annotation;
    annotation.id = MakeAnnotationId();
    annotation.comment = dialog.Comment();
    annotation.createdAt = CurrentTimestamp();
    annotation.updatedAt = annotation.createdAt;
    annotation.anchor = anchor;
    annotation.status = ReanchorStatus::Attached;
    annotation.resolvedStart = start;
    annotation.resolvedEnd = end;
    m_annotations.push_back(std::move(annotation));
    SaveAnnotationsToDisk();
    RefreshAnnotationHighlights();
}

void ReaderPanel::DeleteAnnotation(const std::string& id)
{
    const auto it = std::find_if(m_annotations.begin(), m_annotations.end(),
                                [&id](const Annotation& item) { return item.id == id; });
    if (it == m_annotations.end()) {
        return;
    }
    m_annotations.erase(it);
    SaveAnnotationsToDisk();
    RefreshAnnotationHighlights();
}

void ReaderPanel::EditAnnotation(const std::string& id)
{
    const auto it = std::find_if(m_annotations.begin(), m_annotations.end(),
                                [&id](const Annotation& item) { return item.id == id; });
    if (it == m_annotations.end()) {
        return;
    }
    AnnotationEditDialog dialog(this, wxString::FromUTF8("编辑标注"), it->comment, true);
    if (dialog.ShowModal() != wxID_OK) {
        return;
    }
    if (dialog.Deleted()) {
        DeleteAnnotation(id);
        return;
    }
    it->comment = dialog.Comment();
    it->updatedAt = CurrentTimestamp();
    SaveAnnotationsToDisk();
    RefreshAnnotationHighlights();
}

void ReaderPanel::ReassociateAnnotation(const std::string& id)
{
    const auto it = std::find_if(m_annotations.begin(), m_annotations.end(),
                                [&id](const Annotation& item) { return item.id == id; });
    if (it == m_annotations.end() || m_currentPath.empty()) {
        return;
    }
    const std::string content = NormalizeLineEndings(EditorContent());
    size_t start = 0;
    size_t end = 0;
    std::string error;
    if (!ResolvePreviewSelection(content, start, end, error)) {
        if (!error.empty()) {
            wxMessageBox(wxString::FromUTF8(error.c_str()), "MarkPad", wxOK | wxICON_INFORMATION,
                         this);
        }
        return;
    }
    BlockSpan block;
    if (!FindEnclosingBlock(content, start, end, &block)) {
        wxMessageBox(wxString::FromUTF8("暂不支持跨块标注"), "MarkPad",
                     wxOK | wxICON_INFORMATION, this);
        return;
    }
    const AnnotationAnchor anchor = BuildAnchor(content, start, end);
    if (anchor.quote.empty()) {
        return;
    }
    it->anchor = anchor;
    it->status = ReanchorStatus::Attached;
    it->resolvedStart = start;
    it->resolvedEnd = end;
    it->updatedAt = CurrentTimestamp();
    SaveAnnotationsToDisk();
    RefreshAnnotationHighlights();
}

void ReaderPanel::AddAnnotationFromSelection()
{
    if (m_currentPath.empty()) {
        wxMessageBox(wxString::FromUTF8("请先打开一个文档。"), "MarkPad", wxOK | wxICON_INFORMATION,
                     this);
        return;
    }
    if (m_mode == ReaderMode::Source) {
        wxMessageBox(wxString::FromUTF8("请切换到预览模式后选择要标注的文本。"), "MarkPad",
                     wxOK | wxICON_INFORMATION, this);
        return;
    }
    if (!m_webView) {
        wxMessageBox(wxString::FromUTF8("预览视图不可用。"), "MarkPad",
                     wxOK | wxICON_INFORMATION, this);
        return;
    }
    wxString result;
    const bool ok = m_webView->RunScript(
        wxString("String(window.markpadGetSelectionInfo ? window.markpadGetSelectionInfo() : '')"),
        &result);
    if (!ok) {
        wxMessageBox(wxString::FromUTF8("无法读取预览选区。"), "MarkPad",
                     wxOK | wxICON_INFORMATION, this);
        return;
    }
    AddAnnotationFromPreviewInfo(result.utf8_string());
}

void ReaderPanel::ShowAnnotationsDialog()
{
    if (m_currentPath.empty()) {
        wxMessageBox(wxString::FromUTF8("请先打开一个文档。"), "MarkPad", wxOK | wxICON_INFORMATION,
                     this);
        return;
    }
    if (m_annotations.empty()) {
        wxMessageBox(wxString::FromUTF8("当前文档还没有标注。"), "MarkPad",
                     wxOK | wxICON_INFORMATION, this);
        return;
    }
    const auto buildLabel = [](const Annotation& annotation) {
        std::string label = annotation.status == ReanchorStatus::Orphan ? "【孤立】" : "";
        label += "\"" + DisplaySnippet(annotation.anchor.quote, 24) + "\"";
        if (!annotation.comment.empty()) {
            label += " — " + DisplaySnippet(annotation.comment, 32);
        }
        return wxString::FromUTF8(label.c_str());
    };

    wxDialog dialog(this, wxID_ANY, wxString::FromUTF8("文档标注"), wxDefaultPosition,
                    wxDefaultSize, wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER);
    auto* root = new wxBoxSizer(wxVERTICAL);
    auto* list = new wxListBox(&dialog, wxID_ANY, wxDefaultPosition, wxSize(560, 280));
    auto* buttons = new wxBoxSizer(wxHORIZONTAL);
    auto* editButton = new wxButton(&dialog, kManageDialogEditId, wxString::FromUTF8("编辑"));
    auto* deleteButton =
        new wxButton(&dialog, kManageDialogDeleteId, wxString::FromUTF8("删除"));
    auto* reassociateButton = new wxButton(&dialog, kManageDialogReassociateId,
                                           wxString::FromUTF8("用当前选区重新关联"));
    reassociateButton->Enable(m_mode != ReaderMode::Source);
    auto* closeButton = new wxButton(&dialog, wxID_CANCEL, wxString::FromUTF8("关闭"));
    buttons->Add(editButton, 0, wxRIGHT, 8);
    buttons->Add(deleteButton, 0, wxRIGHT, 8);
    buttons->Add(reassociateButton, 0, wxRIGHT, 8);
    buttons->AddStretchSpacer(1);
    buttons->Add(closeButton, 0);
    root->Add(list, 1, wxEXPAND | wxALL, 12);
    root->Add(buttons, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 12);
    dialog.SetSizerAndFit(root);
    dialog.CentreOnParent();

    const auto refreshList = [this, list, &buildLabel]() {
        list->Clear();
        for (const Annotation& annotation : m_annotations) {
            list->Append(buildLabel(annotation));
        }
        if (!m_annotations.empty()) {
            list->SetSelection(0);
        }
    };
    refreshList();

    const auto selectedId = [this, list]() -> std::string {
        const int selection = list->GetSelection();
        if (selection < 0 || static_cast<size_t>(selection) >= m_annotations.size()) {
            return "";
        }
        return m_annotations[static_cast<size_t>(selection)].id;
    };
    editButton->Bind(wxEVT_BUTTON, [this, &selectedId, &refreshList](wxCommandEvent&) {
        const std::string id = selectedId();
        if (!id.empty()) {
            EditAnnotation(id);
            refreshList();
        }
    });
    deleteButton->Bind(wxEVT_BUTTON, [this, &selectedId, &refreshList](wxCommandEvent&) {
        const std::string id = selectedId();
        if (!id.empty()) {
            DeleteAnnotation(id);
            refreshList();
        }
    });
    reassociateButton->Bind(wxEVT_BUTTON, [this, &selectedId, &refreshList](wxCommandEvent&) {
        const std::string id = selectedId();
        if (!id.empty()) {
            ReassociateAnnotation(id);
            refreshList();
        }
    });
    list->Bind(wxEVT_LISTBOX_DCLICK, [this, &selectedId, &refreshList](wxCommandEvent&) {
        const std::string id = selectedId();
        if (!id.empty()) {
            EditAnnotation(id);
            refreshList();
        }
    });
    closeButton->Bind(wxEVT_BUTTON, [&dialog](wxCommandEvent&) { dialog.EndModal(wxID_CANCEL); });

    dialog.ShowModal();
}

std::string ReaderPanel::MakeAnnotationId() const
{
    static uint64_t counter = 0;
    ++counter;
    const uint64_t now = static_cast<uint64_t>(std::time(nullptr));
    return ContentFingerprint(std::to_string(now) + "-" + std::to_string(counter) + "-" +
                              m_currentPath)
               .substr(0, 12) +
           "-" + std::to_string(counter);
}

std::string ReaderPanel::CurrentTimestamp() const
{
    const std::time_t now = std::time(nullptr);
    std::tm utc{};
#if defined(_WIN32)
    gmtime_s(&utc, &now);
#else
    gmtime_r(&now, &utc);
#endif
    char buffer[32];
    std::strftime(buffer, sizeof(buffer), "%Y-%m-%dT%H:%M:%SZ", &utc);
    return std::string(buffer);
}

}  // namespace markpad
