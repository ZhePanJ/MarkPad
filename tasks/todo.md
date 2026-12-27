# Task List: MarkPad V1

Source plan: `tasks/plan.md` · Source specs: `spec/SPEC-<module>.md`

## Task 1: 工程骨架与构建验证

**Description:** 安装 `cmake` 与 `wxwidgets`，建立 CMake 工程（`markpad_core`、`markpad_git` 静态库骨架，`MarkPad` 可执行/`MarkPad.app` bundle，CTest 注册）、`.gitignore`、极简 `wxApp` 空窗口与测试断言基础设施。

**Acceptance criteria:**
- [x] `brew install cmake wxwidgets` 完成，`wx-config --version` 为 3.4.0（wx 3.x），`core`/`base`/`stc`/`webview` 组件可被 CMake 找到
- [x] `cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug` 与 `cmake --build build -j` 成功，生成 `build/MarkPad.app`
- [x] 启动显示标题为 `MarkPad` 的空窗口（进程正常启动并保持运行；窗口外观需本机目视确认）
- [x] `ctest --test-dir build --output-on-failure` 通过（含 `smoke` 测试），且 `markpad_core` 测试目标不链接 wx

**Verification:**
- [x] 构建成功：`cmake --build build -j`
- [x] 测试通过：`ctest --test-dir build -R smoke --output-on-failure`
- [x] 手动检查：`open build/MarkPad.app` 进程正常启动并保持运行（无屏幕录制权限，未截图）

**Dependencies:** 无

**Files likely touched:**
- `CMakeLists.txt`
- `.gitignore`
- `src/main.cpp`
- `tests/test_util.h`
- `tests/test_smoke.cpp`

**Estimated scope:** Medium (5 files)

---

## Task 2: markdown-core 块级基础与大纲提取

**Description:** 按 `SPEC-markdown-core.md` 实现公共类型与基础解析：`Heading` / `RenderResult` / `RenderMarkdown` / `Slugify`；ATX 标题（HTML `id` + 大纲）、段落与 `<br>`、围栏代码块（语言类）、引用、分隔线、HTML 转义、raw HTML 转义、slug 保留中文与重复去重。

**Acceptance criteria:**
- [x] `src/core/markdown.h` 的接口与规格完全一致
- [x] 标题输出 `<hN id="slug">`，`outline` 顺序、`text`（去行内标记后的纯文本）、`id` 与 HTML 一致
- [x] `Slugify` 满足：ASCII 小写、中文保留、空白折叠为 `-`、去首尾 `-`、空结果回退 `section`；重复 slug 追加 `-1`、`-2`
- [x] raw HTML 与文本、代码、属性值全部正确转义；空文档/畸形输入不崩溃
- [x] `tests/test_markdown.cpp` 覆盖上述行为并通过

**Verification:**
- [x] 构建成功：`cmake --build build -j`
- [x] 测试通过：`ctest --test-dir build -R markdown --output-on-failure`
- [x] 检查 `markpad_core` 无 `#include <wx/...>`

**Dependencies:** Task 1

**Files likely touched:**
- `src/core/markdown.h`
- `src/core/markdown.cpp`
- `src/core/inline.h`（行内解析公共接口，Task 3 使用）
- `src/core/inline.cpp`
- `tests/test_markdown.cpp`
- `CMakeLists.txt`

**Estimated scope:** Medium (6 files)

---

## Task 3: markdown-core 列表、表格与行内解析

**Description:** 补齐 `SPEC-markdown-core.md` 的其余语法：有序/无序嵌套列表、任务列表、GFM 管道表格与对齐、行内强调/加粗/删除线/行内代码/链接/图片/反斜杠转义、危险 URL scheme 降级。

**Acceptance criteria:**
- [x] 无序/有序列表支持嵌套；任务列表输出 `task-list-item` 与禁用 checkbox（含 checked）
- [x] 表格支持对齐并输出 `style="text-align:left|center|right"`
- [x] 行内标记、代码、链接、图片、反斜杠转义按规格输出；`javascript:` 链接降级为无 `href` 的 `<a>`，非白名单图片 scheme 降级为 alt 文本
- [x] 所有新增语法有对应单元测试并通过

**Verification:**
- [x] 构建成功：`cmake --build build -j`
- [x] 测试通过：`ctest --test-dir build -R markdown --output-on-failure`

**Dependencies:** Task 2

**Files likely touched:**
- `src/core/markdown.cpp`
- `src/core/inline.h`
- `src/core/inline.cpp`
- `tests/test_markdown.cpp`
- `CMakeLists.txt`

**Estimated scope:** Medium (5 files)

---

## Checkpoint: After Tasks 1–3

- [x] `cmake --build build -j` 成功，全量 `ctest` 通过
- [x] `open build/MarkPad.app` 空窗口正常启动
- [x] `markpad_core` 无 wx 依赖
- [x] Review with human before proceeding

---

## Task 4: 预览文档构建器 `BuildPreviewDocument`

**Description:** 实现 `src/reader/preview_document.{h,cpp}` 与内嵌 CSS/滚动监听脚本模板 `preview_style.h`：生成完整预览 HTML（charset、CSP、标题转义、样式、脚本），将相对路径本地图片读取并内联为 `data:` URI。

**Acceptance criteria:**
- [x] 输出完整 HTML 文档：`<meta charset="utf-8">`、规格中的 CSP、内嵌样式与滚动监听脚本、`<body>` 片段
- [x] 相对图片读取成功 → `data:` URI（正确 MIME 与 base64）；读取失败保留原 `src`；`http(s)`/`data:` 图片不内联
- [x] 标题 HTML 转义；`documentPath` 为空时行为安全不崩溃
- [x] `tests/test_preview_document.cpp` 覆盖以上行为并通过

**Verification:**
- [x] 构建成功：`cmake --build build -j`
- [x] 测试通过：`ctest --test-dir build -R preview --output-on-failure`

**Dependencies:** Task 1

**Files likely touched:**
- `src/reader/preview_document.h`
- `src/reader/preview_document.cpp`
- `src/reader/preview_style.h`
- `tests/test_preview_document.cpp`
- `CMakeLists.txt`

**Estimated scope:** Medium (5 files)

---

## Task 5: `ReaderPanel` 生命周期与模式

**Description:** 实现 `ReaderPanel` 的界面骨架与文档生命周期：源码/预览/分栏三模式、打开/关闭/保存/重载、UTF-8 校验与 BOM、行尾风格保留、脏状态追踪、空状态、回调（`onDocumentOpened`/`onDocumentSaved`/`onDirtyChanged`/`onModeChanged`）、300ms 防抖渲染、Scintilla Markdown 高亮（不可用则退化）。在 `main.cpp` 放置临时宿主（打开/关闭/保存/模式菜单）用于手动验证，Task 12 将被 `MainFrame` 替换。

**Acceptance criteria:**
- [x] `ReaderPanel` 公共 API 与 `SPEC-reader-editor.md` 一致（链接拦截/滚动监听/大纲回调在 Task 6 补齐，其余全部实现）
- [x] 打开合法 UTF-8 文件正常显示预览与源码；非法 UTF-8/不可读弹错误并保留旧文档、返回 `false`；BOM 去除；CRLF 文件保存后仍为 CRLF
- [x] 编辑触发 `onDirtyChanged(true)`；`Save()` 写盘成功触发 `onDocumentSaved`/`onDirtyChanged(false)`；失败弹错误并保留脏状态
- [x] 打开/关闭/切换遇到脏状态弹 保存/不保存/取消，取消与保存失败时保持原状态
- [x] 三模式切换正确，Split 模式编辑停顿 300ms 后预览刷新；空状态显示引导文案

**Verification:**
- [x] 构建成功：`cmake --build build -j`
- [x] 全量 `ctest` 通过
- [ ] 手动检查（临时宿主）：打开合法/非法 UTF-8/CRLF 文件、三模式切换、编辑脏标记、`Cmd+S` 保存、取消脏弹窗、空状态（已用临时运行期宿主验证合法/CRLF 打开、三模式切换、脏标记、保存落盘与关闭；非法 UTF-8 弹窗与取消弹窗待人工目视确认）

**Dependencies:** Task 4

**Files likely touched:**
- `src/reader/reader_panel.h`
- `src/reader/reader_panel.cpp`
- `src/main.cpp`（临时宿主）
- `CMakeLists.txt`

**Estimated scope:** Large（4 文件，核心 Panel 实现；若单任务过大，可拆为“打开/保存/脏状态”与“三模式/渲染”两段提交）

---

## Task 6: `ReaderPanel` 预览交互与大纲联动

**Description:** 补齐 `ReaderPanel` 的预览交互：链接点击拦截（外部浏览器/页内锚点/其他取消）、大纲更新回调（打开、编辑防抖、保存）、滚动监听（优先 `wxWebView` 脚本消息通道，不可用退回定时轮询；连续触发去重）、`ScrollToHeading`（含 Source 模式自动切预览并等待加载），以及 `onOutlineChanged`/`onActiveHeadingChanged`。

**Acceptance criteria:**
- [x] 点击 `http`/`https`/`mailto` 链接用系统浏览器打开且 WebView 不导航；页内 `#anchor` 放行；其他导航被取消
- [x] 打开、源内容编辑（防抖 300ms）、保存时触发 `onOutlineChanged` 且内容与 `RenderMarkdown` 结果一致
- [x] 滚动预览时 `onActiveHeadingChanged` 正确更新并去重；重渲染后立即上报当前可见标题
- [x] `ScrollToHeading(id)` 在 Preview/Split 直接平滑滚动；Source 模式切到预览、按最新内容渲染并在加载后定位；未知 id 忽略
- [x] 消息通道在 macOS WebKit 上实测可用（不可用时轮询路径可用）

**Verification:**
- [x] 构建成功：`cmake --build build -j`
- [x] 全量 `ctest` 通过
- [ ] 手动检查（临时宿主日志输出回调）：滚动触发活跃标题序列、点击大纲 id 定位、Source 模式定位、外链打开浏览器、锚点跳转（临时运行期宿主已验证活跃标题序列/去重、大纲定位、Source 模式定位、锚点放行、本地路径取消、重渲染上报；外链实际拉起系统浏览器待人工确认）

**Dependencies:** Task 5

**Files likely touched:**
- `src/reader/reader_panel.h`
- `src/reader/reader_panel.cpp`
- `src/reader/preview_style.h`
- `src/reader/preview_document.h`
- `src/reader/preview_document.cpp`

**Estimated scope:** Medium (5 files)

---

## Checkpoint: After Tasks 4–6

- [x] 构建成功，全量 `ctest` 通过（含 preview）
- [ ] 预览交互手动验收项全部通过
- [ ] Review with human before proceeding

---

## Task 7: `BuildOutlineTree` 纯逻辑与单测

**Description:** 实现 `src/outline/outline_tree.{h,cpp}`：按标题级别构造嵌套 `OutlineNode` 树，并编写单元测试。

**Acceptance criteria:**
- [x] 层级规则正确：`level` 更深的标题挂到前一个更浅标题下，遇到 `level <=` 当前祖先时出栈
- [x] 覆盖用例：单层多个 h1、`h1,h2,h2,h3,h1,h2`、首标题非 h1、跳跃 `h1→h3→h2→h4`、空输入、节点顺序与无丢失
- [x] `outline_tree.h` 不包含 wx 头文件，链接进 `markpad_core`

**Verification:**
- [x] 构建成功：`cmake --build build -j`
- [x] 测试通过：`ctest --test-dir build -R outline --output-on-failure`

**Dependencies:** Task 2

**Files likely touched:**
- `src/outline/outline_tree.h`
- `src/outline/outline_tree.cpp`
- `tests/test_outline_tree.cpp`
- `CMakeLists.txt`

**Estimated scope:** Small (4 files)

---

## Task 8: `OutlinePanel` 大纲面板

**Description:** 实现 `src/outline/outline_panel.{h,cpp}`：顶部「目录」标签 + `wxTreeCtrl`（隐藏根、默认全展开、占位项、点击回调、活跃高亮与确保可见、重建保持活跃选中、程序化选中守卫）。

**Acceptance criteria:**
- [x] `OutlinePanel` API 与 `SPEC-toc-outline.md` 一致
- [x] 空大纲显示不可点击占位项「本文档没有标题」；点击标题节点触发一次 `onHeadingSelected(id)`，占位项与程序化选中不触发
- [x] `SetActiveHeading` 选中对应节点并展开祖先使其可见，不触发回调，未知 id 忽略
- [x] `SetOutline` 重建后：原活跃 id 仍存在则恢复高亮，否则清除；重建过程不触发回调

**Verification:**
- [x] 构建成功：`cmake --build build -j`
- [x] 全量 `ctest` 通过
- [ ] 手动检查：在 Task 12 集成后验证点击跳转、活跃高亮、空状态与重建保持（本任务先确保编译与接口正确；占位项拦截、回调次数、活跃高亮/展开/重建保持已用临时 wx harness 验证）

**Dependencies:** Task 7

**Files likely touched:**
- `src/outline/outline_panel.h`
- `src/outline/outline_panel.cpp`
- `CMakeLists.txt`

**Estimated scope:** Small (3 files)

---

## Task 9: `ScanWorkspace` 纯逻辑与单测

**Description:** 实现 `src/workspace/workspace_model.{h,cpp}`：递归扫描工作区，过滤隐藏项/非 Markdown/无 Markdown 的目录，跳过符号链接，按目录优先+名称不区分大小写排序，规范化路径。

**Acceptance criteria:**
- [x] 仅保留 `.md`/`.markdown`（大小写不敏感）；隐藏文件/目录、无 Markdown 的目录、符号链接被排除；无法读取的子目录跳过不失败
- [x] 每层排序：目录在前、文件在后，名称不区分大小写升序（同名按字节序）；路径为规范化绝对路径
- [x] 根不存在/非目录返回 `std::nullopt`；空工作区返回仅含根节点的结果
- [x] `tests/test_workspace_model.cpp` 基于临时目录夹具覆盖上述规则并通过

**Verification:**
- [x] 构建成功：`cmake --build build -j`
- [x] 测试通过：`ctest --test-dir build -R workspace --output-on-failure`

**Dependencies:** Task 1

**Files likely touched:**
- `src/workspace/workspace_model.h`
- `src/workspace/workspace_model.cpp`
- `tests/test_workspace_model.cpp`
- `CMakeLists.txt`

**Estimated scope:** Small (4 files)

---

## Task 10: `FileTreePanel` 文件树面板

**Description:** 实现 `src/workspace/file_tree_panel.{h,cpp}`：`wxTreeCtrl` 展示工作区树，根节点展开、子目录折叠、空工作区占位项、单击文件触发回调、`SetActiveFile` 展开选中且不回环、`Refresh` 保留展开状态与活跃文件。

**Acceptance criteria:**
- [x] `FileTreePanel` API 与 `SPEC-workspace-tree.md` 一致
- [x] 仅选中 Markdown 文件时触发 `onFileSelected`；目录/根/占位项不触发
- [x] `SetActiveFile` 正确展开并选中文件且不触发回调；工作区外路径忽略
- [x] `Refresh` 保留仍存在的展开目录与活跃选中；切换工作区彻底重建并清空旧状态
- [x] 扫描失败弹错误并返回 `false`，不破坏当前状态

**Verification:**
- [x] 构建成功：`cmake --build build -j`
- [x] 全量 `ctest` 通过
- [ ] 手动检查：在 Task 12 集成后验证展开/折叠、点击打开、占位项、刷新、选中回滚（本任务先确保编译与接口正确；展开/折叠、点击回调、占位拦截、Refresh 保持、切换重建与 SetActiveFile 守卫已用临时 wx harness 验证）

**Dependencies:** Task 9

**Files likely touched:**
- `src/workspace/file_tree_panel.h`
- `src/workspace/file_tree_panel.cpp`
- `CMakeLists.txt`

**Estimated scope:** Medium (3 files)

---

## Checkpoint: After Tasks 7–10

- [x] 构建成功，全量 `ctest` 通过（含 outline、workspace）
- [x] 面板接口与规格一致，代码中无跨模块 UI 引用
- [ ] Review with human before proceeding

---

## Task 11: `ConfigStore` 配置读写与单测

**Description:** 实现 `AppConfig` 与 `ConfigStore`（纯文本 `key=value` UTF-8 读写），缺失/损坏/非法值回退默认。

**Acceptance criteria:**
- [x] `AppConfig` 字段与 `SPEC-app-shell.md` 一致，默认值正确
- [x] 保存后读取往返一致（含中文与空格路径）；未知键忽略；部分键缺失时其余字段生效
- [x] 文件缺失、内容损坏、字段非法（如非数字）均安全回退默认值
- [x] `tests/test_config_store.cpp` 覆盖以上用例并通过；链接进 `markpad_core`

**Verification:**
- [x] 构建成功：`cmake --build build -j`
- [x] 测试通过：`ctest --test-dir build -R config --output-on-failure`

**Dependencies:** Task 1

**Files likely touched:**
- `src/app/config_store.h`
- `src/app/config_store.cpp`
- `tests/test_config_store.cpp`
- `CMakeLists.txt`

**Estimated scope:** Small (4 files)

---

## Task 12: `MainFrame` 三栏阅读骨架与接线

**Description:** 用 `MainFrame` 替换临时宿主：左侧 `FileTreePanel` + 中间 `ReaderPanel` + 右侧 `OutlinePanel` 的横向 `wxSplitterWindow`；文件/视图/帮助菜单与快捷键；状态栏三字段、窗口标题与脏标记；按 `SPEC-app-shell.md` 接线表完成阅读相关接线；关闭确认；空状态。此任务暂不接版本历史与配置持久化。

**Acceptance criteria:**
- [x] 三栏布局默认宽 220/自适应/220；菜单与快捷键按规格（打开文件夹 Cmd+O、刷新目录、保存 Cmd+S、关闭文档 Cmd+Shift+W、退出 Cmd+Q、模式 Cmd+1/2/3、关于）
- [x] 接线完整：文件树选中→阅读器打开（失败回滚选中）；文档打开→标题/状态/大纲/文件树同步；保存/脏状态/模式/大纲变更/标题点击全部联动
- [x] 保存/关闭文档/刷新目录菜单项启用状态正确；关闭窗口有脏状态时弹确认且取消 veto；打开新文件夹前关闭旧文档（取消则中止）
- [x] 状态栏三字段与窗口标题（含 `*` 脏标记）正确更新
- [ ] 手动走查通过：打开文件夹→选择文件→预览→源码编辑保存→分栏→大纲点击/滚动高亮→脏状态取消与选中回滚→空状态

**Verification:**
- [x] 构建成功：`cmake --build build -j`
- [x] 全量 `ctest` 通过
- [ ] 手动检查：按 `SPEC-app-shell.md` 验收标准 1–4、7、8（除 git/重启相关内容）走查（临时运行期 harness 已验证三栏宽度与缩放、文件树点击打开、模式切换与菜单单选/状态栏同步、编辑脏标记、保存、大纲点击切预览、关闭文档/树选中清除、空状态及标题/状态栏；原生保存/取消弹窗与目录选择对话框需人工目视确认）

**Dependencies:** Task 5、Task 6、Task 8、Task 10

**Files likely touched:**
- `src/app/main_frame.h`
- `src/app/main_frame.cpp`
- `src/main.cpp`
- `CMakeLists.txt`

**Estimated scope:** Large（4 文件；若单任务过大，可拆为“布局/菜单/状态栏”与“接线/关闭确认”两段）

---

## Task 13: `MainFrame` 配置持久化与启动恢复

**Description:** 接入 `ConfigStore`：启动加载窗口几何/分栏尺寸/`lastWorkspace` 并安全恢复（无效时回退默认）；打开工作区、关闭窗口时写配置；启动时自动打开仍存在的上次工作区。

**Acceptance criteria:**
- [x] 启动恢复窗口位置/尺寸（越界回退默认）、左右分栏宽度、上次工作区（存在时自动打开，失败清空并保持空状态）
- [x] 退出时写入全部配置；打开工作区时立即写入 `lastWorkspace`
- [x] 配置文件路径为 `wxStandardPaths::GetUserDataDir()/config.ini`；配置损坏时以默认值正常启动
- [x] 配置写入失败不阻塞退出
- [ ] 手动验证：调整窗口/分栏、打开工作区后重启恢复；删除/损坏配置文件后正常启动

**Verification:**
- [x] 构建成功：`cmake --build build -j`
- [x] 全量 `ctest` 通过
- [ ] 手动检查：重启恢复流程（临时运行期 harness 已验证配置路径、窗口位置/尺寸与分栏宽度恢复及缩放保持、上次工作区恢复、无效/损坏配置回退与清空、退出写配置、配置文件写入失败不阻塞关闭；实际 GUI 重启与目录选择对话框需人工目视确认）

**Dependencies:** Task 11、Task 12

**Files likely touched:**
- `src/app/main_frame.h`
- `src/app/main_frame.cpp`
- `CMakeLists.txt`

**Estimated scope:** Medium (3 files)

---

## Checkpoint: After Tasks 11–13

- [x] 构建成功，全量 `ctest` 通过（含 config）
- [ ] 阅读纵向切片端到端手动验收通过（文件树 / 模式 / 编辑保存 / 大纲 / 脏状态确认 / 重启恢复）
- [ ] Review with human before proceeding

> 临时运行期 harness 已覆盖文件树/模式/编辑保存/大纲联动/无脏关闭/重启恢复/配置损坏与写入失败等路径；原生保存-不保存-取消弹窗、wxDirDialog 与目视界面走查留待人工确认。另修复了 `ReaderPanel` 异步脚本回调在窗口销毁时可能竞态崩溃的问题（同步脚本加防重入守卫，析构时清理消息处理器并停止 WebView）。

---

## Task 14: git 仓库层（`RunGit` + 检测/初始化）

**Description:** 实现 `src/git/git_client.{h,cpp}`（argv 方式执行 git，不经过 shell）与 `GitService` 仓库层（`FindRepoRoot`/`OpenWorkspace`/`InitRepository`/`RelativePath`/`IsRepo`/`RepoRoot`），建立 `test_git_service.cpp` 临时仓库测试夹具（隔离全局配置）。

**Acceptance criteria:**
- [x] `RunGit` 通过 argv 执行（无 shell 拼接），自动附加 `-C repoDir`、`-c core.quotepath=false`，正确返回 `started`/`exitCode`/`out`/`err`
- [x] `FindRepoRoot` 支持仓库目录、子目录、仓库外；`OpenWorkspace` 指向子目录时使用顶层仓库
- [x] `InitRepository` 创建仓库与空初始提交；`RelativePath` 对仓库内外路径行为正确；不存在 git 或失败时返回错误不崩溃
- [x] `markpad_git` 不依赖 wx；测试用例通过（仓库内/子目录/仓库外/初始化）

**Verification:**
- [x] 构建成功：`cmake --build build -j`
- [x] 测试通过：`ctest --test-dir build -R git --output-on-failure`

**Dependencies:** Task 1

**Files likely touched:**
- `src/git/git_client.h`
- `src/git/git_client.cpp`
- `src/git/git_service.h`
- `src/git/git_service.cpp`
- `tests/test_git_service.cpp`
- `CMakeLists.txt`

**Estimated scope:** Medium (6 files)

---

## Task 15: `GitService` 文件提交与快照

**Description:** 实现单文件提交能力：`HasChanges`、`SnapshotFile`（`snapshot: <relPath> @ <YYYY-MM-DD HH:MM:SS>` 本地时间）、`CommitFile`（自定义信息、空信息拒绝、无变化报错），仅作用于目标文件，缺失身份时追加 `-c user.name=MarkPad -c user.email=markpad@localhost`。

**Acceptance criteria:**
- [x] 快照提交信息格式正确；仅当前文件进入提交，其他已暂存/已修改文件状态保持不变
- [x] 内容与 HEAD 无差异时快照/提交不产生空提交（快照视为成功，手动提交报“无变化”）
- [x] 空提交信息被拒绝；自定义提交信息生效
- [x] 无 `user.name`/`user.email` 时用兜底身份完成提交；命令失败返回错误而非崩溃

**Verification:**
- [x] 构建成功：`cmake --build build -j`
- [x] 测试通过：`ctest --test-dir build -R git --output-on-failure`（新增用例覆盖隔离提交、无变化、身份兜底）

**Dependencies:** Task 14

**Files likely touched:**
- `src/git/git_service.h`
- `src/git/git_service.cpp`
- `tests/test_git_service.cpp`

**Estimated scope:** Medium (3 files)

---

## Task 16: `GitService` 历史、diff 与还原

**Description:** 实现 `FileHistory`（`--follow`、最新在前、字段解析、中文路径与提交信息）、`DiffSince`（历史版本 vs 当前工作区 unified diff）与 `RestoreFile`（写回旧内容并创建 `restore: <relPath> to <shortHash>` 提交，保留全部历史；内容一致时不新建提交）。

**Acceptance criteria:**
- [x] 历史按时间倒序、字段完整；中文文件名与中文提交信息不乱码
- [x] `DiffSince` 返回与当前工作区的 diff；无差异时输出为空；非法 hash/文件返回错误
- [x] `RestoreFile` 写回旧内容、生成 `restore:` 提交，既有提交全部保留；内容已一致时不新增提交；非法 hash 报错且不改动文件
- [x] 新增用例全部通过

**Verification:**
- [x] 构建成功：`cmake --build build -j`
- [x] 测试通过：`ctest --test-dir build -R git --output-on-failure`
- [x] 检查无 `reset --hard`/`amend`/`rebase` 等历史重写调用

**Dependencies:** Task 15

**Files likely touched:**
- `src/git/git_service.h`
- `src/git/git_service.cpp`
- `tests/test_git_service.cpp`

**Estimated scope:** Medium (3 files)

---

## Checkpoint: After Tasks 14–16

- [x] 构建成功，全量 `ctest` 通过（含 git）
- [x] `markpad_git` 无 wx 依赖、无 shell 拼接、无历史重写命令
- [ ] Review with human before proceeding

---

## Task 17: `HistoryPanel` 版本历史面板

**Description:** 实现 `src/git/history_panel.{h,cpp}`：提交信息输入框与「提交当前文档」按钮、历史列表（时间/短 hash/提交信息）、只读 diff 视图（增绿删红）、「还原到此版本」流程、空状态与未启用状态（含初始化按钮）、错误条、自动快照开关状态、工作区初始化询问。

**Acceptance criteria:**
- [x] `HistoryPanel` API 与 `SPEC-git-history.md` 一致（含 `confirmDiscardUnsaved`/`onRestoreCompleted`/`onStatusMessage` 回调）
- [x] 手动提交：空信息/无文档/无变化均有明确提示；成功清空输入并刷新并通知状态栏
- [x] 历史列表与 diff 正确展示（无文档/无历史/未启用/无差异各自空状态）；中文正常显示
- [x] 还原流程：确认 → 检查未保存修改回调 → 写回并提交 → 触发 `onRestoreCompleted` → 刷新并通知；取消或失败路径安全
- [x] 非仓库工作区弹窗询问初始化；选择暂不使用显示未启用提示与「初始化 Git 仓库」按钮；自动快照失败不阻塞并显示错误条

**Verification:**
- [x] 构建成功：`cmake --build build -j`
- [x] 全量 `ctest` 通过
- [ ] 手动检查：在 Task 18 集成后验证完整面板交互（临时运行期 harness 已覆盖非仓库初始化询问/暂不/初始化按钮、自动快照开关/无变化、手动提交空信息/无变化/成功、历史列表与中文提交信息、diff 样式/增绿删红、还原成功/取消/未保存放弃、快照失败不阻塞；原生界面目视走查待人工确认）

**Dependencies:** Task 16

**Files likely touched:**
- `src/git/history_panel.h`
- `src/git/history_panel.cpp`
- `CMakeLists.txt`

**Estimated scope:** Medium (3 files)

---

## Task 18: `MainFrame` 版本管理集成

**Description:** 把 `HistoryPanel` 接入主窗口底部纵向 splitter（默认显示 200px），新增「版本管理」菜单（保存时自动快照、显示版本历史复选），按接线表连接 `ReaderPanel`/`FileTreePanel` 与 `HistoryPanel`，并把 `autoSnapshot`/`historyVisible`/`historyHeight` 纳入配置持久化。

**Acceptance criteria:**
- [x] 纵向 splitter 上为三栏、下为历史面板；窗口缩放保持底部高度与中间阅读器自适应；默认显示、可切换显隐并持久化
- [x] 打开工作区 → `HistoryPanel.SetWorkspace`；文档打开 → `SetDocument`；保存 → `OnDocumentSaved`（自动快照）；还原 → `ReloadFromDisk`；状态通知写入状态栏字段 2
- [x] 「版本管理」菜单复选项状态与配置/面板同步，切换立即生效并写配置
- [ ] 手动走查通过：非仓库询问初始化/暂不使用、自动快照生成与关闭、手动提交、历史 diff、还原（含阅读器脏状态确认）、中文全流程

**Verification:**
- [x] 构建成功：`cmake --build build -j`
- [x] 全量 `ctest` 通过
- [ ] 手动检查：`SPEC-app-shell.md` 验收标准 2、4、5、6、9、11 相关部分（临时运行期 harness 已覆盖纵向 splitter 布局/缩放/显隐持久化、菜单复选同步与即时写配置、中文文件打开与历史列表/diff、自动快照开关与保存通知、手动提交/还原接线及配置关闭落盘；原生界面目视走查待人工确认）

**Dependencies:** Task 13、Task 17

**Files likely touched:**
- `src/app/main_frame.h`
- `src/app/main_frame.cpp`
- `CMakeLists.txt`

**Estimated scope:** Medium (3 files)

---

## Checkpoint: After Tasks 17–18

- [x] 构建成功，全量 `ctest` 通过
- [ ] Git 纵向切片端到端手动验收通过（快照/手动提交/历史/diff/还原/中文/初始化询问；临时运行期 harness 已覆盖各流程，原生界面目视确认待人工）
- [ ] Review with human before proceeding

---

## Task 19: 端到端验收与缺陷修复

**Description:** 在 macOS 上实际启动应用，按 `SPEC-app-shell.md` 的 12 条端到端验收标准完整走查，修复发现的问题；复核边界（无 wx 依赖泄漏、无 raw HTML 执行、git 仅增历史、配置回退、中文显示）。

**Acceptance criteria:**
- [x] `SPEC-app-shell.md` 12 条验收标准完成运行期端到端走查（170 项断言全部通过，覆盖重启恢复、非 git 文件夹、中文全流程；真实 `.app` 额外验证空状态启动、配置损坏回退、窗口几何/分栏/配置落盘；原生界面目视、实体快捷键与系统目录选择框受屏幕录制/辅助功能权限限制，留待人工确认）
- [x] 全量 `ctest` 通过；`markpad_core`/`markpad_git` 无 wx 头文件依赖
- [x] 走查中未发现产品缺陷（无需新增回归测试；边界复核：无 shell/历史重写、raw HTML 转义与 CSP、git 还原保留旧历史、配置非法值回退）
- [x] 无未提交的调试代码/临时宿主残留（`src/main.cpp` 仅保留正式入口）

**Verification:**
- [x] 构建成功：`cmake --build build -j`
- [x] 全量测试通过：`ctest --test-dir build --output-on-failure`（7/7）
- [ ] 手动检查：原生界面目视与实体快捷键确认（运行期 12 条验收已全部通过；无屏幕录制与辅助功能权限，未截图/未模拟实体按键）

**Dependencies:** Task 1–18

**Files likely touched:** 按实际缺陷涉及文件（单个修复 ≤ 5 文件，超出则拆分）

**Estimated scope:** 视缺陷而定

---

## Checkpoint: Complete

- [ ] 所有任务与检查点勾选完成（Task 19 已完成运行期验收，原生界面目视与人工 Review 待确认）
- [x] 全量 `ctest` 通过（7/7），12 条验收标准运行期端到端通过
- [x] 规格书与实现一致（如有偏差已先更新规格）
- [x] Ready for review
