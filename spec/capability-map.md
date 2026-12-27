# Capability Map: MarkPad

MarkPad 是一个基于 wxWidgets 的 Markdown 桌面工具：提供源码 + 预览阅读、轻量编辑、多文件目录浏览、当前文档大纲，以及基于 git 的版本管理。

| Module id | Responsibility | Depends on |
|---|---|---|
| `markdown-core` | Markdown 解析与渲染：Markdown → HTML、标题树（大纲）提取。纯逻辑，无 UI / 无文件 IO | — |
| `reader-editor` | 阅读器与轻量编辑：源码 / 预览 / 分栏模式切换、源码编辑、保存、未保存状态；对外提供打开文档、重载、定位标题等能力 | `markdown-core` |
| `toc-outline` | 右侧大纲面板：展示当前文档标题树，点击跳转，滚动时高亮当前章节 | `reader-editor`、`markdown-core` |
| `workspace-tree` | 左侧文件目录：打开工作区文件夹、递归展示目录与 Markdown 文件、选中文件交给阅读器打开 | `reader-editor` |
| `git-history` | 基于 git 的版本管理：仓库检测 / 初始化、保存自动快照（可开关）、手动提交、历史列表、版本 diff、还原 | `workspace-tree`、`reader-editor` |
| `app-shell` | 主窗口与三栏布局组装、菜单 / 快捷键、模块接线、状态栏、配置持久化（最近文件夹、自动快照开关等） | 以上所有模块 |

## Build order

`markdown-core` → `reader-editor` → `toc-outline` → `workspace-tree` → `git-history` → `app-shell`

- `app-shell` 的窗口骨架可在 `reader-editor` 完成后先行落地，用于每个模块的可视化验证；最终集成在最后。
- 所有模块依赖单向、无环。模块间接口（如 `openDocument`、`scrollToHeading`、保存钩子）定义在各自提供方模块的规格书中，`app-shell` 作为组合根负责接线。
