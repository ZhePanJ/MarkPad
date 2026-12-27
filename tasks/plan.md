# Implementation Plan: MarkPad V1

Source specs: `spec/capability-map.md`、`spec/SPEC-markdown-core.md`、`spec/SPEC-reader-editor.md`、`spec/SPEC-toc-outline.md`、`spec/SPEC-workspace-tree.md`、`spec/SPEC-git-history.md`、`spec/SPEC-app-shell.md`

## Overview

用 C++17 + wxWidgets 3.4（本机 Homebrew 提供，含 core/base/stc/webview）实现 MarkPad V1：三栏阅读/轻量编辑界面（左侧文件树、中间源码/预览/分栏阅读器、右侧当前文档大纲）、底部基于系统 `git` CLI 的版本管理面板（自动快照、手动提交、历史 diff、还原），以及主窗口配置持久化。按能力图依赖顺序推进，每个阶段以可运行/可验证的纵向切片收尾。任务清单见 `tasks/todo.md`。

## Architecture Decisions

- **三目标结构**：`markpad_core`（markdown 解析/大纲树/工作区扫描/配置读写等纯逻辑）、`markpad_git`（git CLI 封装，纯逻辑）、`MarkPad` 可执行（wx UI 与组合根）。纯逻辑库不链接 wx，便于无头单测。
- **回调接线**：模块之间不互相持有指针，`MainFrame` 是唯一组合根，按 `SPEC-reader-editor.md` / `SPEC-git-history.md` 的回调契约接线。
- **预览自包含**：`BuildPreviewDocument` 生成完整 HTML（内嵌 CSS/JS、CSP、相对图片转 `data:` URI），规避 WKWebView 本地文件访问限制；滚动监听优先用 `wxWebView` 脚本消息通道，不可用时退回 JS 轮询。
- **git 策略**：只用系统 `git` CLI 的 argv 调用（禁止 shell 拼接）；提交仅作用于目标文件（`git add -- <path>` + `git commit -- <path>`）；快照消息 `snapshot: <relPath> @ <时间>`；还原写回旧内容并生成新的 `restore:` 提交，历史只增不改；缺失身份时用 `-c user.name/email` 兜底。
- **布局**：主窗口用纵向 `wxSplitterWindow`（上：左文件树 / 中阅读器 / 右大纲的横向 splitter；下：版本历史面板，默认显示 200px，可切换显隐）。
- **配置**：纯文本 `key=value` 写入 `wxStandardPaths::GetUserDataDir()/config.ini`，损坏或非法字段安全回退默认值。
- **测试**：无外部测试框架依赖的 CTest 断言测试；UI 行为在 macOS 上按验收清单手动验证。每个阶段结束跑全量 `ctest`。

## Build & Verify Commands

```
依赖:  brew install cmake wxwidgets
配置:  cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
构建:  cmake --build build -j
全测:  ctest --test-dir build --output-on-failure
单测:  ctest --test-dir build -R <smoke|markdown|preview|outline|workspace|git|config> --output-on-failure
运行:  open build/MarkPad.app
```

## Task List

### Phase 1: 基础与 markdown-core
- [x] Task 1: 工程骨架与构建验证
- [x] Task 2: markdown-core 块级基础与大纲提取
- [x] Task 3: markdown-core 列表、表格与行内解析

### Checkpoint A: After Tasks 1–3
- [x] `cmake --build build -j` 成功，`ctest` 全绿
- [x] 空窗口可启动（`open build/MarkPad.app`）
- [x] `markpad_core` 无 wx 依赖
- [x] Review with human before proceeding

### Phase 2: reader-editor
- [x] Task 4: 预览文档构建器 `BuildPreviewDocument`
- [x] Task 5: `ReaderPanel` 生命周期与模式
- [x] Task 6: `ReaderPanel` 预览交互与大纲联动

### Checkpoint B: After Tasks 4–6
- [x] 构建成功，`ctest` 全绿（含 preview 测试）
- [ ] 临时宿主中可打开/编辑/保存 Markdown，三模式切换、链接拦截、滚动监听、`ScrollToHeading` 手动验证通过
- [ ] Review with human before proceeding

### Phase 3: toc-outline 与 workspace-tree
- [x] Task 7: `BuildOutlineTree` 纯逻辑与单测
- [x] Task 8: `OutlinePanel` 大纲面板
- [x] Task 9: `ScanWorkspace` 纯逻辑与单测
- [x] Task 10: `FileTreePanel` 文件树面板

### Checkpoint C: After Tasks 7–10
- [x] 构建成功，`ctest` 全绿（outline、workspace 测试）
- [x] 两个面板可编译且接口与规格一致（UI 行为在 Task 12 集成验证）
- [ ] Review with human before proceeding

### Phase 4: app-shell 阅读骨架
- [x] Task 11: `ConfigStore` 配置读写与单测
- [x] Task 12: `MainFrame` 三栏阅读骨架与接线
- [x] Task 13: `MainFrame` 配置持久化与启动恢复

### Checkpoint D: After Tasks 11–13
- [x] 构建成功，`ctest` 全绿（config 测试）
- [ ] 阅读纵向切片端到端手动验收通过：打开文件夹 → 文件树 → 预览/源码/分栏 → 编辑保存 → 大纲跳转/滚动高亮 → 脏状态确认与选中回滚 → 重启恢复
- [ ] Review with human before proceeding

### Phase 5: git-history
- [x] Task 14: git 仓库层（`RunGit` + 检测/初始化）
- [x] Task 15: `GitService` 文件提交与快照
- [x] Task 16: `GitService` 历史、diff 与还原

### Checkpoint E: After Tasks 14–16
- [x] 构建成功，`ctest` 全绿（git 集成测试）
- [x] 临时仓库测试覆盖：仅提交目标文件、无变化不提交、中文路径/信息、身份兜底、还原保留历史
- [ ] Review with human before proceeding

### Phase 6: 版本管理 UI 与收尾
- [x] Task 17: `HistoryPanel` 版本历史面板
- [x] Task 18: `MainFrame` 版本管理集成
- [x] Task 19: 端到端验收与缺陷修复（12 条运行期端到端验收 170 项断言全通过；原生界面目视与实体快捷键待人工确认）

### Checkpoint F: After Tasks 17–18
- [x] 构建成功，`ctest` 全绿
- [ ] Git 纵向切片端到端手动验收通过：非仓库询问初始化、自动快照、手动提交、历史 diff、还原（含脏状态确认与阅读器重载）、中文全流程
- [ ] Review with human before proceeding

### Checkpoint G: Complete (After Task 19)
- [ ] `SPEC-app-shell.md` 的 12 条端到端验收标准人工目视确认（运行期 170 项断言已全部通过；原生界面目视与实体快捷键受权限限制待人工确认）
- [x] 全量 `ctest` 通过（7/7）；纯逻辑库无 wx 依赖
- [x] Ready for review

## Risks and Mitigations

| Risk | Impact | Mitigation |
|---|---|---|
| Homebrew 未安装或 `wxwidgets` 缺少 `stc`/`webview` 组件 | High | Task 1 第一时间安装并用 `wx-config` 验证组件；若 FindwxWidgets 不识别，改用 `wx-config --cxxflags/--libs` 直接配置 |
| `wxWebView` 在 macOS 上 `SetPage`、本地图片、脚本消息通道行为与预期不一致 | High | Task 4 纯逻辑内联 `data:` URI 规避文件访问；Task 6 尽早做消息通道 spike，不可用时按规格退回 JS 轮询 |
| `wxStyledTextCtrl` 无 Markdown 词法（`wxSTC_LEX_MARKDOWN` 不可用） | Med | 规格允许退化为无高亮；编译期/运行期检测后降级，不阻塞编辑能力 |
| `wxSplitterWindow` 右侧/底部固定尺寸窗格缩放行为难控制 | Med | Task 12/18 中用 sash gravity + 尺寸事件处理；按「窗口缩放保持左右宽度与底部高度」清单手动验证 |
| git 提交在未配置 `user.name/email` 的机器上失败 | Med | 规格已定义 `-c user.name=MarkPad -c user.email=markpad@localhost` 兜底，Task 15 用隔离环境变量测试 |
| 中文路径/提交信息乱码或 JSON 转义问题 | Med | 所有 git 调用加 `-c core.quotepath=false`；输出按原始 UTF-8 字节处理；Task 15/16 与 Task 19 专项验收 |
| 将其他已暂存文件误带入快照/提交 | High | 仅用带 pathspec 的提交命令；Task 15 专门断言其他暂存文件状态保持不变 |
| 预览中执行原始 HTML/脚本或危险链接 | High | `markdown-core` 一律转义 raw HTML、降级危险 URL scheme；预览模板加 CSP；Task 2/5 测试与手动验证 |
| 还原时丢失未保存编辑 | High | 还原前调用 `confirmDiscardUnsaved`，阅读器在脏状态下确认放弃；Task 17/18 手动验证取消路径 |
| 仅能手动验证 UI，缺陷发现偏晚 | Med | 每个阶段末设置手动验收检查点；核心逻辑全部单测覆盖；Task 19 统一端到端走查 |

## Parallelization Opportunities

- **可并行（契约已固定，文件不重叠）**：
  - Task 7–8（outline）与 Task 9–10（workspace）可在 Phase 2 期间与 reader 任务并行开发；
  - Task 14–16（`markpad_git` 纯逻辑）可与 Phase 2–4 的 UI 任务并行，仅依赖 Task 1 的工程骨架；
  - Task 11（`ConfigStore`）可在任意时刻插入，仅依赖 Task 1。
- **必须顺序**：Task 1 → markdown-core（2、3）→ reader（4、5、6）；Task 12 依赖 5、6、8、10；Task 13 依赖 11、12；Task 17 依赖 16；Task 18 依赖 13、17；Task 19 依赖全部。
- **需要协调**：`Heading` 结构（Task 2 定义，5、7 消费）、`ReadPanel`/`FileTreePanel`/`OutlinePanel`/`HistoryPanel` 回调签名（规格已写死，改动前需走规格变更）。

## Open Questions

无。
