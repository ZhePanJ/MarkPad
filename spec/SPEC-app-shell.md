# Spec: MarkPad app-shell — V1

## Objective

组合根与主窗口：组装「左侧文件树 + 中间阅读器 + 右侧目录 + 底部版本历史」布局，提供菜单/快捷键/状态栏，完成模块间接线，并持久化窗口几何与用户设置。依赖其余全部模块。

## Interfaces

`src/app/config_store.h`（纯逻辑、可单测）：

```cpp
namespace markpad {

struct AppConfig {
    std::string lastWorkspace;       // 上次打开的工作区路径，默认 ""
    bool autoSnapshot = true;        // 保存时自动快照
    bool historyVisible = true;      // 版本历史面板是否显示
    int frameX = -1, frameY = -1;    // 窗口位置（-1 = 默认居中）
    int frameWidth = 1280, frameHeight = 800;
    int leftWidth = 220;             // 左侧文件树宽度
    int rightWidth = 220;            // 右侧大纲宽度
    int historyHeight = 200;         // 底部历史面板高度
};

class ConfigStore {
public:
    explicit ConfigStore(const std::string& filePath);
    AppConfig Load() const;          // 文件缺失/损坏/字段非法时回退默认值
    bool Save(const AppConfig& config) const;
};

}  // namespace markpad
```

主窗口 `src/app/main_frame.h`：

```cpp
namespace markpad {

class MainFrame : public wxFrame {
public:
    MainFrame();   // 创建界面、加载配置、接线、恢复上次工作区
};

}  // namespace markpad
```

## Behavior

### 布局

- 水平 `wxSplitterWindow`：左 `FileTreePanel`（默认 220px）、中 `ReaderPanel`（自适应）、右 `OutlinePanel`（默认 220px）。
- 主区域为垂直 `wxSplitterWindow`：上为上述三栏，下为 `HistoryPanel`（默认显示，高 200px）。「版本管理 → 显示版本历史」可切换显示/隐藏，窗口缩放时保持历史面板高度与中间阅读器自适应。
- 状态栏三个字段：`[当前文档：<文件名或完整路径>（● 未保存）| 未打开文档]`、`[模式：源码/预览/分栏]`、`[临时通知]`。
- 窗口标题：`MarkPad` 或 `MarkPad — <文件名>`，脏状态追加 `*`。
- 启动时恢复窗口位置/尺寸与各分栏尺寸（数值越界时回退默认）；若配置的 `lastWorkspace` 仍存在则自动打开该工作区（不打开具体文档），否则保持空状态。

### 菜单与快捷键（macOS 用 Cmd，wx 中 `WXK_CONTROL` 映射为 Cmd）

| 菜单 | 项 | 快捷键 | 行为 / 启用条件 |
|---|---|---|---|
| 文件 | 打开文件夹… | Cmd+O | 弹出目录选择；调用 `FileTreePanel.OpenWorkspace`，成功则 `HistoryPanel.SetWorkspace`；切换前 `ReaderPanel.CloseDocument()`，用户取消则中止且不换工作区 |
| 文件 | 刷新目录 | — | `FileTreePanel.Refresh()`；无工作区时禁用 |
| 文件 | 保存 | Cmd+S | `ReaderPanel.Save()`；无文档时禁用 |
| 文件 | 关闭文档 | Cmd+Shift+W | `ReaderPanel.CloseDocument()`；无文档时禁用 |
| 文件 | 退出 | Cmd+Q | 同窗口关闭流程 |
| 视图 | 源码模式 / 预览模式 / 分栏模式 | Cmd+1 / Cmd+2 / Cmd+3 | 单选菜单项，始终同步当前模式；调用 `ReaderPanel.SetMode` |
| 版本管理 | 保存时自动快照 | — | 复选菜单项；切换 `HistoryPanel.SetAutoSnapshotEnabled` 并写入配置 |
| 版本管理 | 显示版本历史 | — | 复选菜单项；显示/隐藏底部面板并写入配置 |
| 帮助 | 关于 MarkPad | — | 弹出版本信息对话框 |

- 除 `ReaderPanel` 内部的文件/脏状态对话框外，所有业务提示通过状态栏字段 2 展示；时间较长的成功提示（如已创建快照）保留到下一次通知。

### 接线（全部在 `MainFrame` 构造时一次性完成）

| 来源回调 | 处理 |
|---|---|
| `FileTreePanel.onFileSelected(path)` | 调 `ReaderPanel.OpenDocument(path)`；返回 `false`（用户取消/失败）时调 `FileTreePanel.SetActiveFile(ReaderPanel.CurrentPath())` 回滚选中 |
| `ReaderPanel.onDocumentOpened(path)` | 更新标题/状态栏；`HistoryPanel.SetDocument(path)`；`path` 非空时 `FileTreePanel.SetActiveFile(path)`（若在工作区内） |
| `ReaderPanel.onDocumentSaved(path)` | `HistoryPanel.OnDocumentSaved(path)`；更新标题/状态栏 |
| `ReaderPanel.onDirtyChanged(dirty)` | 更新标题/状态栏保存标记 |
| `ReaderPanel.onOutlineChanged(outline)` | `OutlinePanel.SetOutline(outline)` |
| `ReaderPanel.onActiveHeadingChanged(id)` | `OutlinePanel.SetActiveHeading(id)` |
| `OutlinePanel.onHeadingSelected(id)` | `ReaderPanel.ScrollToHeading(id)` |
| `ReaderPanel.onModeChanged(mode)` | 同步视图菜单单选状态与状态栏模式字段 |
| `HistoryPanel.onStatusMessage(text)` | 写入状态栏字段 2 |
| `HistoryPanel.confirmDiscardUnsaved` | 若 `ReaderPanel.HasUnsavedChanges()` 弹窗确认放弃否则返回 `true` |
| `HistoryPanel.onRestoreCompleted()` | `ReaderPanel.ReloadFromDisk()`；更新状态栏 |
| `FileTreePanel.OpenWorkspace` 成功 | `HistoryPanel.SetWorkspace(root)`；写入配置 `lastWorkspace` |

### 关闭与配置

- 关闭窗口（`EVT_CLOSE`）：若 `ReaderPanel.HasUnsavedChanges()`，弹 保存/不保存/取消；取消则 veto 关闭；否则保存配置（窗口几何、分栏尺寸、`lastWorkspace`、`autoSnapshot`、`historyVisible`），保存失败不阻塞退出并记录错误。
- 配置写入时机：关闭窗口时写全部；切换自动快照/历史面板显示、打开工作区时立即写入相应字段（避免崩溃丢失设置）。
- 配置文件路径：`wxStandardPaths::GetUserDataDir() + "/config.ini"`（macOS 为 `~/Library/Application Support/MarkPad/config.ini`），纯文本 `key=value` UTF-8，字段名与 `AppConfig` 一一对应（`frameX` 等）；未知键忽略，缺失/非法值使用默认值。

### 启动流程

1. 加载配置 → 创建 `MainFrame` 并恢复几何/分栏。
2. 构建四个面板并接线；设置自动快照开关、历史面板显示状态；恢复阅读器模式为 `Preview`。
3. 若 `lastWorkspace` 存在且为目录：打开文件树与 git 工作区（若失败则清空 `lastWorkspace` 回到空状态，不弹阻塞错误以外的异常）。
4. 阅读器显示空状态引导文案。

## Commands

```
安装依赖:  brew install cmake wxwidgets
配置:      cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
构建:      cmake --build build -j
测试:      ctest --test-dir build --output-on-failure
单测:      ctest --test-dir build -R config --output-on-failure
运行:      open build/MarkPad.app
```

## Project Structure

```
CMakeLists.txt
src/
  main.cpp                wxApp 入口
  app/
    main_frame.{h,cpp}    主窗口、布局、菜单、接线（wx）
    config_store.{h,cpp}  配置文件读写（纯逻辑，编入 markpad_core）
tests/
  test_config_store.cpp
```

CMake 目标：`markpad_core`（纯逻辑）、`markpad_git`（纯逻辑）、`MarkPad`（可执行、macOS 下为 `MarkPad.app` bundle，链接 `core base stc webview`）、各 `tests/test_*.cpp` 可执行文件。

## Code Style

- 同 `SPEC-markdown-core.md` 约定；界面文案统一简体中文（UTF-8）。
- 模块之间不直接互相 `#include` UI 类，`MainFrame` 是唯一组合根，通过回调接线。

```cpp
void MainFrame::WireModules()
{
    m_fileTree->onFileSelected = [this](const std::string& path) {
        if (!m_reader->OpenDocument(path)) {
            m_fileTree->SetActiveFile(m_reader->CurrentPath());
        }
    };
    m_reader->onOutlineChanged = [this](const std::vector<Heading>& outline) {
        m_outline->SetOutline(outline);
    };
    // 其余接线同理
}
```

## Testing Strategy

- 单元测试 `tests/test_config_store.cpp`：默认值、保存后读取往返一致、缺失文件回退默认、损坏/非法字段回退、中文路径与含空格路径往返、部分键缺失时其余键生效。
- 不引入 GUI 自动化框架；端到端行为在 macOS 上按下列验收清单手动验证（启动 `open build/MarkPad.app` 实测）。

## Boundaries

- Always: 关闭/切换前经确认才丢弃未保存修改；配置损坏时安全回退；界面文案 UTF-8 正确显示中文与中文路径；只有 `MainFrame` 做模块接线。
- Ask first: 增加新菜单项/快捷键/界面区域；改变模块间回调契约；引入偏好设置窗口等新 UI；新增第三方依赖。
- Never: 在模块之间直接互相持有指针；静默忽略保存失败或丢弃用户编辑；把配置写入工作区/仓库内；在 git 操作中重写历史。

## Success Criteria（端到端验收）

1. 启动应用显示三栏 + 底部历史面板与空状态引导；`README` 类工作区可通过「打开文件夹」打开。
2. 打开包含 Markdown 的文件夹：左侧展示目录树（仅目录与 `.md`/`.markdown`，隐藏项与非 Markdown 被过滤）；单击文件，中间以预览展示，右侧大纲列出标题，底部历史加载（已有仓库）或按提示初始化。
3. Cmd+1/2/3 切换源码/预览/分栏，菜单单选与状态栏同步；预览渲染、源码内容一致。
4. 源码编辑出现未保存标记（标题 `*` 与状态栏 `●`）；Cmd+S 保存成功、标记清除、预览刷新、自动快照生成并在历史中出现、状态栏提示 `<shortHash>`。
5. 关闭自动快照后保存不再产生提交；手动填写信息提交当前文档成功并出现在历史中。
6. 选中历史版本显示与当前内容的 diff；还原经确认后文件内容回退、阅读器重载、生成 `restore:` 提交且旧历史完整。
7. 点击大纲标题定位预览对应标题；滚动预览时大纲高亮跟随当前章节，且不触发额外跳转。
8. 切换文件/打开新文件夹/关闭窗口时若有未保存修改均弹 保存/不保存/取消；取消后原状态保持不变（文件树选中回滚）。
9. 非 git 文件夹选择「暂不使用」后界面正常、历史面板显示未启用提示与初始化按钮，无崩溃；之后可通过按钮初始化并启用。
10. 退出重启后：窗口位置/尺寸、分栏宽度、上次工作区、自动快照开关、历史面板显隐全部恢复。
11. 中文文件名、中文 Markdown 内容、中文提交信息全流程（打开、保存、快照、历史、diff、还原）无乱码。
12. `ctest` 全部通过。

## Out of Scope (Deferred)

- 多标签/多窗口/多工作区 —— V1 单窗口单文档。
- 主题/深色模式、字号设置、偏好设置窗口 —— V2。
- 工具栏、搜索与替换、导出 PDF/HTML、打印、插件系统、自动更新。
- 自动监听外部文件系统变化（提供手动「刷新目录」）。
- 英文界面与其他语言（V1 仅简体中文）。
- Windows / Linux 实机验证与打包（代码保持跨平台，本机仅验证 macOS）。

## Open Questions

无。
