# Spec: MarkPad reader-editor — V1

## Objective

中间阅读器区域：提供源码、预览、分栏三种模式；源码模式下支持轻量编辑与保存；作为文档打开、重载、标题定位的提供方，向 `app-shell` 暴露稳定 API 与回调。依赖 `markdown-core`。

## Interfaces

`src/reader/reader_panel.h`：

```cpp
namespace markpad {

enum class ReaderMode { Source, Preview, Split };

class ReaderPanel : public wxPanel {
public:
    explicit ReaderPanel(wxWindow* parent);

    // 若有未保存修改，内部弹出 保存/不保存/取消 对话框；取消或失败返回 false 并保留旧文档。
    bool OpenDocument(const std::string& path);
    bool CloseDocument();                 // 同上；成功后回到空状态并触发 onDocumentOpened("")
    bool Save();                          // 无文档或未修改返回 true；失败弹错误返回 false
    void ReloadFromDisk();                // 丢弃未保存修改并重载（调用方保证已确认）
    bool HasUnsavedChanges() const;
    std::string CurrentPath() const;      // 无文档返回 ""
    void SetMode(ReaderMode mode);
    ReaderMode GetMode() const;
    void ScrollToHeading(const std::string& id); // Source 模式定位源码标题行，其余模式滚动预览

    // 由 app-shell 在构造后一次性接线
    std::function<void(const std::string& path)> onDocumentOpened; // 关闭时 path 为空串
    std::function<void(const std::string& path)> onDocumentSaved;
    std::function<void(bool dirty)> onDirtyChanged;
    std::function<void(const std::vector<Heading>& outline)> onOutlineChanged;
    std::function<void(const std::string& id)> onActiveHeadingChanged;
    std::function<void(ReaderMode mode)> onModeChanged;
};

}  // namespace markpad
```

`src/reader/preview_document.h`（纯逻辑，可单测）：

```cpp
namespace markpad {

// 生成完整预览 HTML：<meta charset>、CSP、内嵌 CSS、滚动监听脚本、body 片段。
// 将 body 中相对路径的本地图片读取并内联为 data: URI（读取失败保留原 src）。
std::string BuildPreviewDocument(std::string_view bodyHtml,
                                 const std::string& title,
                                 const std::string& documentPath);

}  // namespace markpad
```

## Behavior

### 打开与关闭

- 读取文件字节；仅接受合法 UTF-8（去除 BOM）。不可读或非法 UTF-8 → 弹错误提示，保持旧文档，返回 `false`。
- 识别并保留原行尾风格（LF / CRLF），保存时按原风格写回；保存为 UTF-8 无 BOM。
- 打开成功：源码编辑器写入内容并置于保存点；渲染预览；发出 `onDocumentOpened(path)`、`onDirtyChanged(false)`、`onOutlineChanged(outline)`。
- 空状态：预览区展示引导文案（尚未打开文档时提示从左侧目录选择文件，或通过「文件 → 打开文件夹」开始）。
- 关闭文档：清空编辑器与预览、恢复空状态、发出 `onDocumentOpened("")`、`onDirtyChanged(false)`、`onOutlineChanged({})`。

### 三种模式

- `Preview`（默认）：仅显示预览 WebView。
- `Source`：仅显示源码编辑器。
- `Split`：`wxSplitterWindow` 左右分栏，源码在左、预览在右。
- 切换模式通过 `SetMode`，状态变化触发 `onModeChanged`。

### 源码编辑

- 使用 `wxStyledTextCtrl`（Scintilla），启用 Markdown 词法高亮（`wxSTC_LEX_MARKDOWN`，若当前 wx 构建不可用则退化为无高亮），等宽字体，UTF-8。
- 脏状态：通过编辑器保存点/`EVT_STC_MODIFIED` 追踪，状态变化时触发 `onDirtyChanged(dirty)`。
- `Save()`：写回当前文档路径；成功则重置保存点、触发 `onDirtyChanged(false)` 与 `onDocumentSaved(path)`；失败弹 `wxMessageBox` 错误并返回 `false`。
- 无文档时禁止编辑（只读/空）。

### 预览

- 渲染：`RenderMarkdown(source)` → `BuildPreviewDocument(result.html, 当前文件名, path)` → `wxWebView::SetPage`。
- 渲染时机：打开文档；保存后；从 Source 切到 Preview/Split 时立即渲染（若内容变更）；Split 模式编辑停顿 300ms 防抖渲染。
- 大纲：打开、源内容变化（防抖 300ms）、保存时触发 `onOutlineChanged`。
- 链接点击拦截（`EVT_WEBVIEW_NAVIGATING`）：`http:`/`https:`/`mailto:` 用系统浏览器打开并取消导航；页内 `#anchor` 放行；其他导航一律取消。
- 预览安全：模板带 CSP `default-src 'none'; img-src file: data: http: https:; style-src 'unsafe-inline'; script-src 'unsafe-inline' 'unsafe-eval'`。（`'unsafe-eval'` 为 macOS WKWebView 上 `wxWebView::RunScript` / 轮询读取状态的必要条件，否则会被 CSP 拒绝；仍禁止任何远程脚本与外部资源。）
- 滚动监听：预览页内注入脚本，滚动时把当前可见标题 id 回报给 C++（优先用 `wxWebView` 脚本消息通道；若后端不支持则退回定时轮询 `EvaluateJavaScript`）；变化时触发 `onActiveHeadingChanged`（避免重复上报）。重渲染完成后立即上报当前可见标题。
- `ScrollToHeading(id)`：在 Preview/Split 模式下用 JS 滚动到 `document.getElementById(id)`（平滑滚动，顶部对齐），如内容有变更先渲染，页面加载完成后滚动；在 Source 模式下保持 Source 模式，按最新源码内容解析标题对应的原文行号，将编辑器光标与视口定位到该行行首，并保留预览需重渲染的脏标记。找不到 id 时忽略且不切换模式。

## Commands

```
安装依赖:  brew install cmake wxwidgets
配置:      cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
构建:      cmake --build build -j
测试:      ctest --test-dir build --output-on-failure
单测:      ctest --test-dir build -R preview --output-on-failure
运行:      open build/MarkPad.app
```

## Project Structure

```
src/reader/
  reader_panel.{h,cpp}       阅读器 Panel（wx）
  preview_document.{h,cpp}   预览 HTML 包装与本地图片内联（纯逻辑）
  preview_style.h            内嵌 CSS / JS 模板（raw string）
tests/
  test_preview_document.cpp
```

本模块 UI 源文件编入可执行目标 `MarkPad`；`preview_document.cpp` 同时供测试静态库使用（不依赖 wx）。

## Code Style

- 同 `SPEC-markdown-core.md` 约定；wx 字符串边界转换用 `wxString::FromUTF8` / `.utf8_string()`。
- 回调成员由 `app-shell` 独占订阅；模块内部不互相包含头文件。

```cpp
bool ReaderPanel::OpenDocument(const std::string& path)
{
    if (!ConfirmDiscardOrSave()) {
        return false;
    }
    // 读取、校验 UTF-8、装入编辑器、渲染预览、触发回调
    return LoadAndShow(path);
}
```

## Testing Strategy

- 单元测试 `tests/test_preview_document.cpp`：完整 HTML 结构（charset/CSP/内嵌样式/script）、标题转义、相对图片读取成功转为 `data:` URI、缺失图片保留原 `src`、绝对 http 图片不内联、documentPath 为空时行为安全。
- UI 行为在 macOS 上手动按验收清单验证（脚本消息通道、滚动监听、链接拦截、模式切换、脏状态弹窗）。

## Boundaries

- Always: 丢弃未保存修改前必须经用户确认；写文件失败时保留脏状态；UTF-8 边界安全转换。
- Ask first: 引入新编辑控件库；给预览启用远程脚本/外部资源白名单放宽 CSP；改变回调签名。
- Never: 在未确认情况下静默丢弃用户编辑；在预览中执行 Markdown 内的原始 HTML/脚本；把相对图片路径直接交给 WebView 依赖其文件访问（必须内联 data: URI）。

## Success Criteria

- 打开合法 UTF-8 Markdown 文件：预览正确渲染、源码内容一致、发出 `onDocumentOpened` 与 `onOutlineChanged`；CRLF 文件保存后仍为 CRLF。
- 非法 UTF-8 或不可读文件：显示错误、保留旧文档、返回 `false`。
- 三种模式切换正确；`Split` 模式下编辑 300ms 后预览刷新。
- 编辑后 `onDirtyChanged(true)`；`Cmd+S` 保存成功写盘并触发 `onDocumentSaved`、`onDirtyChanged(false)`。
- 切换文件/关闭文档/关闭窗口遇到脏状态会弹出 保存/不保存/取消；取消后原文档与内容保持不变。
- 预览中点击外部链接由系统浏览器打开；点击其他本地路径不产生导航；raw HTML 以文本显示。
- 点击大纲 `ScrollToHeading` 能定位到对应标题；Source 模式下保持源码模式并跳到对应标题行，Preview/Split 模式下滚动预览；滚动预览时 `onActiveHeadingChanged` 正确切换（连续触发已去重）。
- 相对路径图片在预览中正常显示（内联 `data:` URI 单测覆盖）。
- 无文档时界面为空状态引导，不崩溃。

## Out of Scope (Deferred)

- 多标签/多文档同时打开 —— 单文档界面足够 V1。
- 所见即所得、自动补全、查找替换、自动保存 —— 轻量编辑范围外。
- 源码与预览滚动同步 —— 只做大纲点击与预览滚动联动。
- 预览内相对链接跳转到其他本地 Markdown 文件 —— V2。
- 主题/深色模式、导出 PDF/HTML —— V2。
- 大文件性能优化、增量渲染。

## Open Questions

无。
