# MarkPad

[English](README.md) | 简体中文

MarkPad 是一款面向 macOS 的原生、本地优先 Markdown 桌面应用，基于 C++17 与 wxWidgets 构建。它将阅读器/轻量编辑器、工作区文件树、交互式大纲以及基于 Git 的文档版本历史整合在一个界面中，所有文件都保留在本地文件系统里。

## 功能特性

- **三栏工作区 + 历史面板**
  - 左侧：工作区文件树
  - 中间：Markdown 阅读器 / 轻量编辑器
  - 右侧：当前文档大纲
  - 底部：Git 版本历史面板（可隐藏）
- **Markdown 渲染** — 支持 ATX 标题、段落、围栏代码块、引用、嵌套列表、任务列表、GFM 管道表格及对齐、分隔线、强调、行内代码、链接、图片与反斜杠转义。
- **安全的预览** — 原始 HTML 一律转义而不执行；预览页面受严格 CSP 约束；危险 URL scheme（如 `javascript:`、`vbscript:`）会被降级处理。
- **三种阅读模式** — 预览、源码与分栏（源码 + 实时预览左右并排），可通过菜单或快捷键切换。
- **轻量编辑** — 基于 Scintilla 的源码编辑器，支持 Markdown 语法高亮、未保存状态追踪、保存/放弃确认、UTF-8 校验、去除 BOM，并保留原文件的 LF/CRLF 行尾风格。
- **大纲导航** — 按层级显示嵌套标题树；点击标题可在预览中跳转到对应位置，或在源码模式下跳到对应标题行；滚动预览时高亮当前所在章节。
- **工作区管理** — 递归展示 Markdown 文件（`.md` / `.markdown`），保留空目录可见，支持在文件树工具栏中新建 Markdown 文件与目录，并在磁盘文件变化时自动刷新。
- **Git 版本历史** — 调用系统 `git` CLI 检测或初始化仓库，保存文档时自动生成快照（可开关），支持填写信息手动提交当前文档、查看当前文档的历史版本与 diff、将文件还原到任一历史版本（以新提交记录，不重写历史）。
- **本地图片支持** — 预览时相对路径的本地图片会内联为 `data:` URI，确保在 WebView 中可靠显示。
- **会话持久化** — 恢复窗口位置与尺寸、分栏宽度、上次打开的工作区、自动快照开关与历史面板显隐状态。
- **外部变更处理** — 监听工作区内的外部文件变化；当前文档没有未保存编辑时自动重载，同时刷新目录与历史面板。

## 环境要求

- macOS（目前唯一构建、打包并验证的平台；代码基于 wxWidgets，但其他平台尚未验证）
- 支持 C++17 的编译器
- CMake 3.20 及以上
- wxWidgets 3.x，需包含 `core`、`base`、`stc`、`webview` 组件（已使用 Homebrew `wxwidgets` 3.4 验证）
- `git` 命令行工具（仅版本历史面板需要）
- 可选：`dylibbundler`，用于分发时把 Homebrew 动态库打入应用包

## 从源码构建

```bash
brew install cmake wxwidgets

cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
```

运行应用：

```bash
open build/MarkPad.app
```

如需调试构建，把 `-DCMAKE_BUILD_TYPE=Release` 改为 `-DCMAKE_BUILD_TYPE=Debug`。

### 运行测试

```bash
ctest --test-dir build --output-on-failure
```

测试覆盖 Markdown 解析、大纲树构建、预览文档生成、工作区扫描、配置读写以及 Git 服务集成；界面交互在 macOS 上按验收清单手动验证。

### 打包（macOS）

```bash
scripts/package.sh
```

脚本会构建 Release 版本，并在 `dist/` 下生成 `MarkPad.app`、ZIP 压缩包与 DMG 安装镜像。

常用选项：

- `--zip-only` / `--dmg-only` — 仅生成其中一种产物
- `--bundle-deps` — 将 Homebrew 动态库打入应用包（需要 `dylibbundler`）
- `--no-build` — 跳过构建，直接打包现有的 `build-release/MarkPad.app`
- `--sign IDENTITY` — 使用指定证书签名；默认使用临时签名 `-`

更多说明可运行 `scripts/package.sh --help`。

## 使用方法

1. 启动 MarkPad，通过 **文件 → 打开文件夹…**（`Cmd+O`）打开工作区。
2. 在左侧文件树中单击 Markdown 文件，中间区域会打开该文档。
3. 通过「视图」菜单或 `Cmd+1` / `Cmd+2` / `Cmd+3` 在预览、源码、分栏模式之间切换。
4. 在源码或分栏模式下编辑，按 `Cmd+S` 保存。未保存状态会显示在窗口标题与状态栏中。
5. 点击右侧大纲中的标题即可定位；在源码模式下，编辑器光标会跳到对应标题行。
6. 使用工作区行右侧按钮新建 Markdown 文件、新建目录或刷新目录；单击目录可把新建目标切换到该目录。
7. 在底部版本历史面板中，可开关「保存时自动快照」、填写提交信息并提交当前文档、选择历史版本查看其与当前工作区文件的 diff，或把文件还原到该版本。
8. 打开非 Git 仓库的文件夹时，MarkPad 会询问是否初始化仓库。Git 集成只调用系统 `git` 命令，并且每次提交只作用于当前文档。

### 快捷键

macOS 上使用 `Cmd` 作为主修饰键（wx 菜单定义中对应 `Ctrl`）。

| 快捷键 | 操作 |
| --- | --- |
| `Cmd+O` | 打开文件夹 |
| `Cmd+S` | 保存当前文档 |
| `Cmd+Shift+W` | 关闭当前文档 |
| `Cmd+1` | 源码模式 |
| `Cmd+2` | 预览模式 |
| `Cmd+3` | 分栏模式 |
| `Cmd+Q` | 退出 |

### 配置

配置以纯文本 UTF-8 `key=value` 形式保存在：

```text
~/Library/Application Support/MarkPad/config.ini
```

包含窗口与分栏尺寸、上次打开的工作区、自动快照开关与历史面板显隐状态；缺失或非法字段会安全回退到默认值。

## 项目结构

```text
CMakeLists.txt
resources/                 应用图标与打包资源
scripts/package.sh         macOS 打包脚本
spec/                      各模块规格书
design/                    界面设计参考
tasks/                     实现计划与任务清单
src/
  main.cpp                 wxWidgets 应用入口
  core/                    Markdown 解析、渲染与行内/块级辅助
  reader/                  阅读器/编辑器面板与预览文档构建
  outline/                 大纲树模型与大纲面板
  workspace/               工作区扫描与文件树面板
  git/                     Git CLI 封装/服务与版本历史面板
  app/                     主窗口、布局、菜单、接线与配置存储
  ui/                      主题、图标、自定义控件与绘制面板
tests/                     CTest 单元测试与集成测试
```

### 架构说明

- **`markpad_core`** — 纯 C++ 静态库（不依赖 wxWidgets），包含 Markdown 解析、大纲树构建、预览文档构建、工作区扫描与配置读写。
- **`markpad_git`** — 纯 C++ Git 封装层，通过 argv 方式调用系统 `git` 可执行文件（禁止拼接 shell 字符串）。
- **`MarkPad`** — wxWidgets 应用目标，包含全部 UI 面板与主窗口；主窗口作为唯一组合根，通过回调完成模块接线。
- **预览管线** — Markdown 渲染为 HTML 片段后，包装为带内嵌 CSS/JavaScript 与 CSP 的自包含 HTML 文档并交给 `wxWebView` 显示；相对路径的本地图片会转换为 `data:` URI。

## Markdown 支持范围与暂不支持项

已支持：ATX 标题、段落与硬换行、带语言类名的围栏代码块、引用、嵌套有序/无序列表、任务列表、GFM 管道表格及对齐、分隔线、强调/加粗/删除线、行内代码、链接、图片与反斜杠转义。

V1 暂不支持：Setext 标题、脚注、定义列表、Front Matter、数学公式、Mermaid 图表、代码语法高亮、原始 HTML 渲染与裸 URL 自动链接。

## 当前状态与已知限制

MarkPad 当前为 V1（0.1.0）：

- 界面文案目前仅提供简体中文。
- 目前只在 macOS 上构建、打包与验证；代码尽量保持可移植，但 Windows/Linux 尚未测试。
- 单窗口、单文档界面；暂不支持多标签、查找替换、导出、主题与偏好设置窗口。
- Git 操作同步执行且仅作用于当前文档；分支管理、暂存区 UI 与远端 push/pull 不在范围内。
- Markdown 渲染以安全与正确为先，不追求完整的 CommonMark/GFM 兼容。

## 许可证

本项目基于 [MIT License](LICENSE) 开源。
