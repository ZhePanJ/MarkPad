# Spec: MarkPad markdown-core — V1

## Objective

纯 C++ 逻辑模块：将 Markdown 文本转换为可嵌入预览页面的 HTML 片段，并提取标题树（大纲）供阅读器与目录面板使用。不依赖 wxWidgets、不做文件 IO、不抛异常。

## Interfaces

`src/core/markdown.h`（全项目共享）：

```cpp
namespace markpad {

struct Heading {
    int level = 0;       // 1..6
    std::string text;    // 纯文本标题（行内标记已去除）
    std::string id;      // 唯一 slug，用作预览中的锚点 id
    int line = 0;        // 原文起始行（0-based，嵌套块中的标题也映射到原文行）
};

struct RenderResult {
    std::string html;                 // HTML 片段，不含 <html>/<head>
    std::vector<Heading> outline;     // 文档顺序
};

RenderResult RenderMarkdown(std::string_view markdown);
std::string Slugify(std::string_view text);

}  // namespace markpad
```

- `RenderMarkdown` 对任意输入都必须返回结果，不抛异常；畸形输入降级为转义文本。
- 大纲 id 与 HTML 中标题的 `id` 属性一一对应。

## Supported Syntax

块级：

- ATX 标题 `#` .. `######`（1–6 级），输出 `<hN id="slug">…</hN>`。
- 段落；空行分段；行尾两个空格或反斜杠 → `<br>`。
- 围栏代码块（```` ``` ```` 或 `~~~`，可带语言标记），输出 `<pre><code class="language-<lang>">`，内容原样转义。
- 引用 `>`（支持嵌套与多行）。
- 无序列表 `-`/`*`/`+`、有序列表 `1.`；支持嵌套；列表项内段落不加 `<p>`（tight 风格）。
- 任务列表 `- [ ]` / `- [x]` / `- [X]`：列表项加 `class="task-list-item"`，内容前输出 `<input type="checkbox" disabled>`（已勾选加 `checked`）。
- GFM 管道表格：表头 + 分隔行（支持 `:---` / `:---:` / `---:` 对齐），对齐输出到 `th`/`td` 的 `style="text-align:left|center|right"`。
- 分隔线 `---` / `***` / `___` → `<hr>`。
- Raw HTML 不作为 HTML 执行：一律转义为文本显示（安全默认）。

行内：

- 强调 `*x*`/`_x_` → `<em>`；加粗 `**x**`/`__x__` → `<strong>`；删除线 `~~x~~` → `<del>`。
- 行内代码 `` `x` `` → `<code>`（内容转义，不做行内标记解析）。
- 链接 `[text](url "title")` → `<a href="…">`；图片 `![alt](url "title")` → `<img src="…" alt="…">`。
- 反斜杠转义标点。

渲染规则：

- 所有文本、代码、属性值做 HTML 转义（`&` `<` `>` `"`）。
- 链接 URL 仅允许 `http:`、`https:`、`mailto:`、相对路径、`#anchor`；`javascript:`/`vbscript:` 等危险 scheme 降级为无 `href` 的 `<a>`。
- 图片 URL 仅允许 `http:`、`https:`、`data:image/`、相对路径；其他 scheme 降级为纯文本 alt。
- 标题 slug：ASCII 转小写；保留 ASCII 字母/数字、`-`、`_` 与非 ASCII 字符（中文原样保留）；空白折叠为单个 `-`；去掉首尾 `-`；结果为空时用 `section`；重复 slug 依次追加 `-1`、`-2`…
- `Heading::text` 是去除行内标记后的纯文本（如 `## A *b*` → `A b`）。
- `Heading::line` 是标题在原始输入中的 0-based 起始行号；位于引用或列表项内的标题也映射到原文行号。

## Commands

```
安装依赖:  brew install cmake wxwidgets
配置:      cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
构建:      cmake --build build -j
测试:      ctest --test-dir build --output-on-failure
单测:      ctest --test-dir build -R markdown --output-on-failure
运行:      open build/MarkPad.app
```

## Project Structure

```
CMakeLists.txt
spec/                     规格书（本目录）
src/
  main.cpp
  core/                   markdown-core：markdown.{h,cpp}、html_escape、inline/block 解析（链接进 markpad_core）
  reader/                 reader-editor
  outline/                toc-outline：outline_tree（纯逻辑，链接进 markpad_core）+ panel
  workspace/              workspace-tree：workspace_model（纯逻辑，链接进 markpad_core）+ panel
  git/                    git-history：git_client / git_service（纯逻辑，markpad_git）+ history_panel
  app/                    app-shell：main_frame、config_store、模块接线
tests/                    单元测试（无外部测试框架依赖）
resources/                预留（预览 CSS 内嵌在源码中，不依赖运行时资源文件）
```

本模块源文件：`src/core/*`，编入静态库 `markpad_core`（不链接 wx）。

## Code Style

```cpp
namespace markpad {

struct Heading {
    int level = 0;
    std::string text;
    std::string id;
    int line = 0;
};

// 保留中文，空白折叠为 '-'；重复 slug 由 RenderMarkdown 追加数字后缀。
std::string Slugify(std::string_view text);

}  // namespace markpad
```

- C++17；4 空格缩进；行宽 ≤ 100；UTF-8 源文件。
- 文件 snake_case；类型与函数 PascalCase；局部变量 camelCase；私有成员 `m_` 前缀；常量 `kPascalCase`。
- 纯逻辑模块禁止 `#include <wx/...>`；字符串统一 `std::string`（UTF-8）。
- 预期内失败用返回值/状态结构表达，不用异常跨越模块边界。

## Testing Strategy

- 框架：`tests/test_util.h` 提供极简断言宏（`CHECK` / `CHECK_EQ`），每个测试是可执行文件并由 CTest 注册；不引入外部测试库。
- 位置：`tests/test_markdown.cpp`。
- 覆盖：每种语法结构至少一个用例；嵌套列表、表格对齐、任务列表、围栏代码语言类、转义与危险 URL scheme、raw HTML 被转义、中文标题 slug、重复标题去重、大纲与标题顺序一致、标题原文行号（含引用/列表内标题）、畸形/空输入不崩溃。
- 覆盖要求：本模块全部成功标准由单元测试覆盖；无 UI 层级。

## Boundaries

- Always: 提交前跑 `ctest`；保持 `markpad_core` 不依赖 wx；对用户内容做 HTML 转义；新增语法先补测试。
- Ask first: 引入第三方解析库；新增语法特性；修改 `Heading`/`RenderResult` 公共结构。
- Never: 在预览中执行用户 HTML/脚本；用异常作为正常控制流；让解析器依赖文件系统或全局状态。

## Success Criteria

- 每种上述块级/行内语法在单元测试中产出预期 HTML（标签、类名、对齐样式、转义）。
- `RenderMarkdown` 输出的每个标题 `id` 唯一，且与 `outline[i].id` 完全一致；`outline` 顺序与文档顺序一致。
- 中文标题（如 `## 快速开始`）slug 可用且不丢失中文；重复标题得到 `-1`、`-2` 后缀。
- `[x](javascript:alert(1))` 不产出可执行链接；`<script>` 以文本形式出现在 HTML 中。
- 空文档、仅空行、未闭合围栏代码块、未闭合强调符号均返回合理结果且不崩溃。
- `markpad_core` 目标不包含任何 wx 头文件依赖。

## Out of Scope (Deferred)

- Setext 标题、脚注、定义列表、Front Matter、数学公式、Mermaid 图表 —— V1 不需要。
- 代码块语法高亮 —— 只输出 `language-*` 类名，由样式处理。
- 裸 URL 自动链接、目录注入正文 —— 可由 V2 补充。
- Raw HTML 渲染与白名单清洗 —— 安全风险高于收益，V1 一律转义。
- 大文档增量解析/性能优化 —— 先保证正确性。

## Open Questions

无。
