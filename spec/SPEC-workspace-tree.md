# Spec: MarkPad workspace-tree — V1

## Objective

左侧文件目录面板：打开一个工作区文件夹，递归展示目录与 Markdown 文件；点击 Markdown 文件时通知 `app-shell` 在阅读器中打开。提供纯逻辑扫描模型便于单测。

## Interfaces

扫描模型 `src/workspace/workspace_model.h`（纯逻辑，不依赖 wx）：

```cpp
namespace markpad {

struct WorkspaceEntry {
    std::string name;      // 显示名（目录名或文件名）
    std::string path;      // 规范化后的绝对路径
    bool isDirectory = false;
    std::vector<WorkspaceEntry> children;  // 仅目录有子项
};

// 扫描 rootDir 下的 Markdown 文件，以及包含 Markdown 或为空白的目录。
// rootDir 不存在或不是目录返回 std::nullopt。
std::optional<WorkspaceEntry> ScanWorkspace(const std::string& rootDir);

}  // namespace markpad
```

面板 `src/workspace/file_tree_panel.h`（wx）：

```cpp
namespace markpad {

class FileTreePanel : public wxWindow {
public:
    explicit FileTreePanel(wxWindow* parent);

    bool OpenWorkspace(const std::string& rootDir); // 扫描失败弹错误并返回 false
    void Refresh();                                  // 重新扫描当前工作区，尽量保留展开状态
    std::string WorkspaceRoot() const;               // 无工作区返回 ""
    void SetActiveFile(const std::string& path);     // 选中并展开到指定 Markdown 文件；不在工作区内则忽略

    std::function<void(const std::string& path)> onFileSelected; // 用户点击 Markdown 文件
    std::function<void(const std::string& text)> onStatusMessage; // 新建成功等状态提示
};

}  // namespace markpad
```

## Behavior

### 扫描规则

- 仅展示 Markdown 文件：扩展名 `.md` / `.markdown`（大小写不敏感）。
- 展示「包含至少一个 Markdown 文件的目录」以及完全空白的目录（用于支持手动新建目录）；只含非 Markdown 文件的目录隐藏。
- 隐藏项：名称以 `.` 开头的文件与目录（含 `.git`）不展示。
- 不跟随/不展示符号链接（避免循环）。
- 排序：每层目录在前、文件在后；同组内按名称不区分大小写升序，名称相同再按原始字节序保证确定性。
- 无法读取的子目录跳过，不使整体失败；`rootDir` 不存在或非目录时 `ScanWorkspace` 返回 `std::nullopt`。
- 路径使用 `std::filesystem::weakly_canonical` 规范化。

### 面板交互

- 顶层根节点显示工作区文件夹名，初始展开；子目录初始折叠（懒展示子项，但数据已在内存中）。
- 节点带文件夹/文件图标（可用 `wxArtProvider` 标准图标或简单文本，非验收项）。
- 工作区没有任何 Markdown 文件时，根节点下显示不可点击的占位项「（没有 Markdown 文件）」。
- 用户选中（单击）Markdown 文件节点 → 触发 `onFileSelected(path)`；选中目录/根/占位项不触发。
- 工作区行右侧提供「新建 Markdown 文件」「新建目录」「刷新目录」按钮；无工作区时禁用，按钮悬停提示对应操作。
- 新建目标默认为工作区根目录；单击目录或 Markdown 文件后，目标切换为该目录/文件所在目录，并在树中高亮当前目标目录；单击工作区行可重新选择根目录。
- 新建目录/文件使用输入对话框，名称去除两端空白后校验：非空、不以 `.` 开头、不含 `/`、`\`、`:` 或控制字符、目标不存在同名项。Markdown 文件名省略扩展名时自动补 `.md`，仅允许 `.md` / `.markdown`（大小写不敏感）。
- 新建目录成功后刷新树、展开其父路径并将新目录设为当前目标；新建 Markdown 文件成功后刷新树、选中并打开新文件，同时通过 `onStatusMessage` 更新状态栏提示。
- `SetActiveFile(path)`：在工作区树中定位该文件，展开祖先并选中；通过守卫避免触发 `onFileSelected`；路径不在当前工作区时静默忽略。
- `Refresh()`：保留仍然存在的已展开目录路径集合，重建树后恢复；若当前活跃文件仍存在则恢复选中。工作区为空时无操作。
- 切换工作区时重新构建整棵树，清空旧展开状态与活跃文件。

## Commands

```
安装依赖:  brew install cmake wxwidgets
配置:      cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
构建:      cmake --build build -j
测试:      ctest --test-dir build --output-on-failure
单测:      ctest --test-dir build -R workspace --output-on-failure
运行:      open build/MarkPad.app
```

## Project Structure

```
src/workspace/
  workspace_model.{h,cpp}   扫描/过滤/排序（纯逻辑，链接进 markpad_core）
  file_tree_panel.{h,cpp}   wxTreeCtrl 面板（编入 MarkPad 可执行目标）
tests/
  test_workspace_model.cpp
```

## Code Style

- 同 `SPEC-markdown-core.md` 约定。
- 文件系统操作使用 `std::filesystem`；错误码形式而非异常遍历目录（`directory_iterator(path, ec)`）。

```cpp
std::optional<WorkspaceEntry> ScanWorkspace(const std::string& rootDir)
{
    std::error_code ec;
    if (!std::filesystem::is_directory(rootDir, ec)) {
        return std::nullopt;
    }
    // 递归扫描：过滤隐藏项/非 Markdown 目录，按目录优先排序
    return BuildEntry(std::filesystem::weakly_canonical(rootDir, ec));
}
```

## Testing Strategy

- 单元测试 `tests/test_workspace_model.cpp`（基于临时目录夹具）：
  - 混合 `.md` / `.markdown` / `.MD` / `.txt` / `.png` 文件，仅 Markdown 出现；
  - 隐藏目录（`.git`、`.notes`）与隐藏文件被排除；
  - 只含非 Markdown 文件的目录被剪枝；
  - 嵌套目录正确挂载且排序（目录优先、忽略大小写）；
  - 空工作区返回根节点且无子项；
  - 完全空白的目录展示且子项为空，只含非 Markdown 文件的目录仍被隐藏；
  - 根目录不存在或指向文件 → `std::nullopt`；
  - 符号链接目录不展开（创建临时符号链接，平台支持时测试）。
- UI 交互（展开/折叠、点击打开、占位项、刷新保持展开、SetActiveFile 不触发回调）在 macOS 上手动验收。

## Boundaries

- Always: 过滤规则与排序集中在 `workspace_model`；程序化选中加守卫；目录读取失败降级继续。
- Ask first: 扩展显示的文件类型；重命名/删除/拖拽等写操作；工作区多根支持。
- Never: 跟随符号链接造成循环；在面板里直接调用 `ReaderPanel`；在用户取消打开（脏文档弹窗点取消）后仍保留错误的选中项（由 `app-shell` 调 `SetActiveFile` 回滚）。

## Success Criteria

- 打开工作区后左侧展示根节点（展开）与符合条件的目录/Markdown 文件，顺序与过滤规则符合上文；不含 `.txt`、隐藏项、无 Markdown 且非空白的目录。
- 单击 Markdown 文件触发一次 `onFileSelected(path)`；单击目录不触发。
- 切换工作区后旧树完全替换，无残留节点。
- 无 Markdown 文件的工作区显示占位项；无效路径打开失败并提示错误。
- 可通过工作区行按钮在根目录或当前目标目录新建目录和 Markdown 文件；新建后可继续在目标目录创建，空目录保持可见。
- `Refresh()` 后仍存在的展开目录保持展开、活跃文件保持选中。
- `SetActiveFile` 能正确展开并选中深层文件，且不触发 `onFileSelected`；外部路径被忽略。
- `ScanWorkspace` 单元测试全部通过。

## Out of Scope (Deferred)

- 其他文件管理操作（重命名、删除、移动、拖拽）。
- 多根工作区、文件搜索/过滤输入框、右键菜单、Git 状态徽标。
- 非 Markdown 文件的展示与打开。

## Open Questions

无。
