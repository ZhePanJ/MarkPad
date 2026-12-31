#pragma once

#include <functional>
#include <string>
#include <vector>

#include <wx/panel.h>
#include <wx/timer.h>

#include "annotations/annotation_store.h"
#include "core/markdown.h"

class wxSplitterWindow;
class wxStyledTextCtrl;
class wxStyledTextEvent;
class wxTimerEvent;
class wxWebView;
class wxWebViewEvent;

namespace markpad {

namespace ui {
class PaintPanel;
class SegmentedControl;
}

enum class ReaderMode { Source, Preview, Split };

class ReaderPanel : public wxPanel {
public:
    enum class ExternalReloadResult { NoChange, Reloaded, UnsavedLocalEdits, ReadFailed };

    explicit ReaderPanel(wxWindow* parent);
    ~ReaderPanel() override;

    // 若有未保存修改，内部弹出 保存/不保存/取消 对话框；取消或失败返回 false 并保留旧文档。
    bool OpenDocument(const std::string& path);
    bool CloseDocument();                 // 同上；成功后回到空状态并触发 onDocumentOpened("")
    bool Save();                          // 无文档或未修改返回 true；失败弹错误返回 false
    void ReloadFromDisk();                // 丢弃未保存修改并重载（调用方保证已确认）
    ExternalReloadResult ReloadIfChangedFromDisk(); // 外部变更时静默重载；未保存修改不被覆盖
    bool HasUnsavedChanges() const;
    std::string CurrentPath() const;      // 无文档返回 ""
    void SetMode(ReaderMode mode);
    ReaderMode GetMode() const;
    void ScrollToHeading(const std::string& id); // Source 模式定位源码标题行，其余模式滚动预览
    void SetWorkspaceRoot(const std::string& root); // 用于文档栏显示相对路径
    void AddAnnotationFromSelection();
    void ShowAnnotationsDialog();

    // 由 app-shell 在构造后一次性接线
    std::function<void(const std::string& path)> onDocumentOpened; // 关闭时 path 为空串
    std::function<void(const std::string& path)> onDocumentSaved;
    std::function<void(bool dirty)> onDirtyChanged;
    std::function<void(const std::vector<Heading>& outline)> onOutlineChanged;
    std::function<void(const std::string& id)> onActiveHeadingChanged;
    std::function<void(ReaderMode mode)> onModeChanged;

private:
    void ConfigureEditor();
    void UpdateModeLayout();
    bool ConfirmDiscardOrSave();
    bool LoadFile(const std::string& path, std::string& normalized, std::string& lineEnding,
                  wxString& errorMessage) const;
    void SetEditorText(const std::string& lfContent);
    std::string EditorContent() const;
    void ApplyLoadedContent(const std::string& normalized, const std::string& lineEnding);
    void SetPreviewHtml(const std::string& bodyHtml);
    void RenderPreviewAndOutline(bool updatePreview);
    void UpdateDirty(bool dirty);
    void RefreshDocBar();
    std::string DisplayPath() const;
    void UpdateActiveHeading(const std::string& id);
    void RequestPendingScroll();
    void RequestActiveHeadingPoll();
    void OnEditorModified(wxStyledTextEvent& event);
    void OnRenderTimer(wxTimerEvent& event);
    void OnPollTimer(wxTimerEvent& event);
    void OnWebViewNavigating(wxWebViewEvent& event);
    void OnWebViewLoaded(wxWebViewEvent& event);
    void OnScriptMessage(wxWebViewEvent& event);
    void OnScriptResult(wxWebViewEvent& event);

    void LoadAnnotationsForDocument(const std::string& normalizedContent);
    void ReanchorAnnotations(const std::string& content, bool persist);
    bool SaveAnnotationsToDisk();
    void ApplyPreviewAnnotations();
    void RefreshAnnotationHighlights();
    bool ResolvePreviewSelection(const std::string& content, size_t& start, size_t& end,
                                 std::string& error);
    void AddAnnotationFromPreviewInfo(const std::string& info);
    void ShowPreviewContextMenu(const std::string& selectionInfo);
    void CopyPreviewSelection();
    void CreateAnnotation(const std::string& content, size_t start, size_t end);
    void EditAnnotation(const std::string& id);
    void DeleteAnnotation(const std::string& id);
    void ReassociateAnnotation(const std::string& id);
    std::string AnnotationSidecarPath() const;
    std::string MakeAnnotationId() const;
    std::string CurrentTimestamp() const;

    wxSplitterWindow* m_splitter = nullptr;
    wxStyledTextCtrl* m_editor = nullptr;
    wxWebView* m_webView = nullptr;
    ui::PaintPanel* m_docBar = nullptr;
    ui::PaintPanel* m_emptyView = nullptr;
    ui::SegmentedControl* m_modeControl = nullptr;
    wxTimer m_renderTimer;
    wxTimer m_pollTimer;

    ReaderMode m_mode = ReaderMode::Preview;
    std::string m_currentPath;
    std::string m_workspaceRoot;
    std::string m_lineEnding = "\n";
    std::string m_lastDiskContent;
    std::string m_reportedExternalContent;
    bool m_hasReportedExternalContent = false;
    std::string m_activeHeadingId;
    std::string m_pendingScrollId;
    bool m_dirty = false;
    bool m_loading = false;
    bool m_previewDirty = false;
    bool m_messageChannelAvailable = false;
    bool m_activeQueryInFlight = false;
    bool m_scriptBusy = false;

    std::vector<Annotation> m_annotations;
    std::string m_annotationPath;
    bool m_annotationsCorrupted = false;
    bool m_annotationsLoaded = false;
};

}  // namespace markpad
