#include "reader/reader_panel.h"

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>
#include <system_error>

#include <wx/msgdlg.h>
#include <wx/sizer.h>
#include <wx/splitter.h>
#include <wx/stattext.h>
#include <wx/stc/stc.h>
#include <wx/utils.h>
#include <wx/webview.h>

#include "reader/preview_document.h"

namespace markpad {
namespace {

constexpr int kDebounceMs = 300;
constexpr int kPollIntervalMs = 250;
constexpr int kRenderTimerId = 10001;
constexpr int kPollTimerId = 10002;
constexpr uintptr_t kQueryActiveHeading = 1;
constexpr uintptr_t kQueryPendingScroll = 2;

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

}  // namespace

ReaderPanel::ReaderPanel(wxWindow* parent)
    : wxPanel(parent, wxID_ANY),
      m_renderTimer(this, kRenderTimerId),
      m_pollTimer(this, kPollTimerId)
{
    auto* rootSizer = new wxBoxSizer(wxVERTICAL);

    m_splitter = new wxSplitterWindow(this, wxID_ANY, wxDefaultPosition, wxDefaultSize,
                                      wxSP_LIVE_UPDATE | wxSP_3DSASH | wxBORDER_NONE);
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

    m_emptyLabel = new wxStaticText(
        this, wxID_ANY,
        wxString::FromUTF8("尚未打开文档\n从左侧目录选择文件，或通过「文件 → 打开文件夹」开始"),
        wxDefaultPosition, wxDefaultSize, wxALIGN_CENTRE_HORIZONTAL);
    wxFont emptyFont = m_emptyLabel->GetFont();
    emptyFont.SetPointSize(emptyFont.GetPointSize() + 2);
    m_emptyLabel->SetFont(emptyFont);
    m_emptyLabel->SetForegroundColour(wxColour(0x6E, 0x77, 0x81));

    rootSizer->Add(m_emptyLabel, 1, wxALIGN_CENTER | wxALL, 24);
    rootSizer->Add(m_splitter, 1, wxEXPAND, 0);
    SetSizer(rootSizer);

    m_splitter->Hide();
    m_emptyLabel->Show();
    Layout();

    Bind(wxEVT_STC_MODIFIED, &ReaderPanel::OnEditorModified, this);
    Bind(wxEVT_TIMER, &ReaderPanel::OnRenderTimer, this, kRenderTimerId);
    Bind(wxEVT_TIMER, &ReaderPanel::OnPollTimer, this, kPollTimerId);
}

ReaderPanel::~ReaderPanel()
{
    m_renderTimer.Stop();
    m_pollTimer.Stop();
}

void ReaderPanel::ConfigureEditor()
{
    m_editor->SetCodePage(wxSTC_CP_UTF8);
    m_editor->SetEOLMode(wxSTC_EOL_LF);
    m_editor->SetWrapMode(wxSTC_WRAP_WORD);
    m_editor->SetTabWidth(4);
    m_editor->SetUseTabs(false);

    const wxFont font(wxFontInfo(13).Family(wxFONTFAMILY_TELETYPE));
    m_editor->StyleSetFont(wxSTC_STYLE_DEFAULT, font);
    m_editor->StyleClearAll();
    m_editor->StyleSetForeground(wxSTC_STYLE_DEFAULT, wxColour(0x24, 0x29, 0x2F));

    m_editor->SetLexer(wxSTC_LEX_MARKDOWN);
    m_editor->StyleClearAll();
    m_editor->StyleSetFont(wxSTC_STYLE_DEFAULT, font);
    m_editor->StyleSetForeground(wxSTC_STYLE_DEFAULT, wxColour(0x24, 0x29, 0x2F));

    const wxColour headingColour(0x1F, 0x3A, 0x5F);
    m_editor->StyleSetBold(wxSTC_MARKDOWN_HEADER1, true);
    m_editor->StyleSetForeground(wxSTC_MARKDOWN_HEADER1, headingColour);
    m_editor->StyleSetBold(wxSTC_MARKDOWN_HEADER2, true);
    m_editor->StyleSetForeground(wxSTC_MARKDOWN_HEADER2, headingColour);
    m_editor->StyleSetBold(wxSTC_MARKDOWN_HEADER3, true);
    m_editor->StyleSetForeground(wxSTC_MARKDOWN_HEADER3, headingColour);
    m_editor->StyleSetBold(wxSTC_MARKDOWN_HEADER4, true);
    m_editor->StyleSetForeground(wxSTC_MARKDOWN_HEADER4, headingColour);
    m_editor->StyleSetBold(wxSTC_MARKDOWN_HEADER5, true);
    m_editor->StyleSetForeground(wxSTC_MARKDOWN_HEADER5, headingColour);
    m_editor->StyleSetBold(wxSTC_MARKDOWN_HEADER6, true);
    m_editor->StyleSetForeground(wxSTC_MARKDOWN_HEADER6, headingColour);
    m_editor->StyleSetBold(wxSTC_MARKDOWN_STRONG1, true);
    m_editor->StyleSetBold(wxSTC_MARKDOWN_STRONG2, true);
    m_editor->StyleSetItalic(wxSTC_MARKDOWN_EM1, true);
    m_editor->StyleSetItalic(wxSTC_MARKDOWN_EM2, true);
    m_editor->StyleSetForeground(wxSTC_MARKDOWN_BLOCKQUOTE, wxColour(0x57, 0x60, 0x6A));
    m_editor->StyleSetForeground(wxSTC_MARKDOWN_CODE, wxColour(0xA3, 0x15, 0x15));
    m_editor->StyleSetForeground(wxSTC_MARKDOWN_CODE2, wxColour(0xA3, 0x15, 0x15));
    m_editor->StyleSetForeground(wxSTC_MARKDOWN_CODEBK, wxColour(0x6E, 0x77, 0x81));
    m_editor->StyleSetForeground(wxSTC_MARKDOWN_LINK, wxColour(0x09, 0x69, 0xDA));
    m_editor->StyleSetForeground(wxSTC_MARKDOWN_ULIST_ITEM, wxColour(0x82, 0x50, 0xDF));
    m_editor->StyleSetForeground(wxSTC_MARKDOWN_OLIST_ITEM, wxColour(0x82, 0x50, 0xDF));
    m_editor->StyleSetForeground(wxSTC_MARKDOWN_HRULE, wxColour(0x8C, 0x95, 0x9F));

    m_editor->SetMarginType(0, wxSTC_MARGIN_NUMBER);
    m_editor->SetMarginWidth(0, 44);
    m_editor->SetMarginBackground(0, wxColour(0xF6, 0xF8, 0xFA));
    m_editor->StyleSetForeground(wxSTC_STYLE_LINENUMBER, wxColour(0x8C, 0x95, 0x9F));
    m_editor->StyleSetBackground(wxSTC_STYLE_LINENUMBER, wxColour(0xF6, 0xF8, 0xFA));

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

    SetEditorText(normalized);

    RenderResult rendered = RenderMarkdown(normalized);
    SetPreviewHtml(rendered.html);
    m_previewDirty = false;
    m_dirty = false;
    UpdateModeLayout();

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
    m_dirty = false;
    m_previewDirty = false;
    const bool hadActiveHeading = !m_activeHeadingId.empty();
    m_activeHeadingId.clear();
    m_pendingScrollId.clear();
    m_activeQueryInFlight = false;

    if (m_webView) {
        m_webView->SetPage(wxString(), "about:blank");
    }
    UpdateModeLayout();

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

    RenderResult rendered = RenderMarkdown(lfContent);
    SetPreviewHtml(rendered.html);
    m_previewDirty = false;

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

    m_renderTimer.Stop();
    m_lineEnding = lineEnding;
    SetEditorText(normalized);

    RenderResult rendered = RenderMarkdown(normalized);
    SetPreviewHtml(rendered.html);
    m_previewDirty = false;

    const bool wasDirty = m_dirty;
    m_dirty = false;
    UpdateModeLayout();

    if (wasDirty && onDirtyChanged) {
        onDirtyChanged(false);
    }
    if (onOutlineChanged) {
        onOutlineChanged(rendered.outline);
    }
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

ReaderMode ReaderPanel::GetMode() const
{
    return m_mode;
}

void ReaderPanel::ScrollToHeading(const std::string& id)
{
    if (id.empty() || m_currentPath.empty()) {
        return;
    }
    const bool needRender = m_previewDirty;
    if (m_mode == ReaderMode::Source) {
        SetMode(ReaderMode::Preview);
    } else if (needRender) {
        m_renderTimer.Stop();
        RenderPreviewAndOutline(true);
    }
    m_pendingScrollId = id;
    RequestPendingScroll();
}

void ReaderPanel::UpdateModeLayout()
{
    if (!m_splitter || !m_emptyLabel) {
        return;
    }
    if (m_currentPath.empty()) {
        m_splitter->Hide();
        m_emptyLabel->Show();
        Layout();
        return;
    }
    m_emptyLabel->Hide();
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
    RenderResult rendered = RenderMarkdown(content);
    if (updatePreview) {
        SetPreviewHtml(rendered.html);
        m_previewDirty = false;
    }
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
        UpdateActiveHeading(event.GetString().utf8_string());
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
    if (!m_webView || m_pendingScrollId.empty()) {
        return;
    }
    const std::string script = BuildScrollScript(m_pendingScrollId);
    m_webView->RunScriptAsync(wxString::FromUTF8(script.data(), script.size()),
                              reinterpret_cast<void*>(kQueryPendingScroll));
}

void ReaderPanel::RequestActiveHeadingPoll()
{
    if (!m_webView || m_activeQueryInFlight) {
        return;
    }
    m_activeQueryInFlight = true;
    m_webView->RunScriptAsync(wxString::FromUTF8("String(window.markpadActiveHeading || '')"),
                              reinterpret_cast<void*>(kQueryActiveHeading));
}

}  // namespace markpad
