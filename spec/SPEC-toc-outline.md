# Spec: MarkPad toc-outline — V1

## Objective

右侧大纲面板：展示当前文档的标题树（多级缩进），点击标题在当前模式下定位（预览滚动到对应标题，源码模式跳到对应标题行），预览滚动时高亮当前所在章节。依赖 `markdown-core` 与 `reader-editor` 提供的大纲数据与定位能力。

## Interfaces

树构建纯逻辑 `src/outline/outline_tree.h`：

```cpp
namespace markpad {

struct OutlineNode {
    Heading heading;
    std::vector<OutlineNode> children;
};

// 按标题层级构造嵌套树：level 更深的标题成为前一个较浅标题的子节点。
std::vector<OutlineNode> BuildOutlineTree(const std::vector<Heading>& outline);

}  // namespace markpad
```

面板 `src/outline/outline_panel.h`：

```cpp
namespace markpad {

class OutlinePanel : public wxWindow {
public:
    explicit OutlinePanel(wxWindow* parent);

    void SetOutline(const std::vector<Heading>& outline);   // 全量重建
    void SetActiveHeading(const std::string& id);           // 高亮当前章节；id 不存在则忽略

    std::function<void(const std::string& id)> onHeadingSelected; // 用户点击标题时触发
};

}  // namespace markpad
```

## Behavior

- 面板顶部固定小标题「目录」，下方为 `wxTreeCtrl`（隐藏根节点、无表头）。
- 树结构：根据 `OutlineNode` 嵌套展示；默认全部展开；缩进体现层级。每个节点显示 `Heading::text`。
- 空状态：无标题时在树中显示一条不可点击的占位项「本文档没有标题」。
- 点击标题：用户选中标题节点时触发 `onHeadingSelected(id)`；程序化选中不得触发。占位项不触发。
- 活跃高亮：`SetActiveHeading(id)` 找到对应节点后选中并确保可见（展开其祖先链），使用 `updating_` 守卫避免触发 `onHeadingSelected`。找不到 id 时不做改变。
- 更新：`SetOutline` 全量重建后，若之前的活跃 id 仍存在则恢复其高亮，否则清除活跃状态；重建时不触发 `onHeadingSelected`。
- 面板宽度由 `app-shell` 的 splitter 管理，内容过长时垂直滚动、水平不滚动（标题过长截断/省略显示即可）。
- 线程/事件：所有调用在 UI 线程。

## Commands

```
安装依赖:  brew install cmake wxwidgets
配置:      cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
构建:      cmake --build build -j
测试:      ctest --test-dir build --output-on-failure
单测:      ctest --test-dir build -R outline --output-on-failure
运行:      open build/MarkPad.app
```

## Project Structure

```
src/outline/
  outline_tree.{h,cpp}    层级树构建（纯逻辑，链接进 markpad_core）
  outline_panel.{h,cpp}   右侧大纲面板（wx，编入 MarkPad 可执行目标）
tests/
  test_outline_tree.cpp
```

## Code Style

- 同 `SPEC-markdown-core.md` 约定。
- 纯逻辑 `outline_tree` 不包含 wx 头文件；面板层只做展示与事件转发。

```cpp
std::vector<OutlineNode> BuildOutlineTree(const std::vector<Heading>& outline)
{
    std::vector<OutlineNode> roots;
    std::vector<OutlineNode*> stack;  // 当前祖先链，按 level 单调递增
    // 遇到 level <= 栈顶 level 时持续出栈，再挂到新的栈顶之下
    return roots;
}
```

## Testing Strategy

- 单元测试 `tests/test_outline_tree.cpp`：
  - 单层多个 h1；
  - 典型文档 `h1, h2, h2, h3, h1, h2` 的父子关系；
  - 首标题不是 h1（如从 h2 开始）；
  - 层级跳跃 `h1 → h3 → h2 → h4`；
  - 空输入返回空；
  - 节点顺序与输入顺序一致、无丢节点。
- UI 行为（点击跳转、滚动高亮、空状态、重建保持高亮）在 macOS 上手动验收。

## Boundaries

- Always: 区分用户触发与程序化选中；重建后恢复仍存在的活跃标题；保持对空大纲的健壮性。
- Ask first: 在大纲中加入图标、筛选、折叠状态持久化等额外交互；修改 `OutlineNode` 结构。
- Never: 在面板内直接持有 `ReaderPanel` 指针（只通过回调与 `app-shell` 接线）；在重建树期间触发跳转回调。

## Success Criteria

- 打开含多级标题的文档，右侧面板按文档顺序显示嵌套标题树，层级正确。
- 文档无标题时显示占位项「本文档没有标题」。
- 点击某标题 → `onHeadingSelected(id)` 触发一次 → `app-shell` 调用阅读器定位；面板自身不直接滚动阅读器。
- 预览滚动经过各章节时，`SetActiveHeading` 将对应节点选中并自动滚动到可见位置，且不产生重复跳转。
- 切换文档或编辑源内容导致大纲变化时，树正确重建；若原活跃标题仍存在则保持高亮，否则清除。
- `BuildOutlineTree` 单元测试全部通过。

## Out of Scope (Deferred)

- 大纲搜索/过滤、标题编号、拖拽排序 —— V1 不需要。
- 折叠状态持久化 —— 默认全部展开即可。
- 源码模式下根据编辑光标自动同步大纲高亮（仅支持点击大纲定位源码行）。
- 大纲节点显示额外元信息（行号、字数等）。

## Open Questions

无。
