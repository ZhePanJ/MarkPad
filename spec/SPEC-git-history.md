# Spec: MarkPad git-history — V1

## Objective

基于系统 `git` CLI 的版本管理（混合模式）：打开工作区时检测仓库（不存在可询问初始化）；保存文档时自动创建快照提交（可开关）；支持手动填写提交信息提交当前文档；展示当前文档的历史版本与 diff；可将文件还原到任一历史版本（以新提交记录，不重写历史）。

## Interfaces

纯逻辑层（不依赖 wx，链接进静态库 `markpad_git`）：

```cpp
namespace markpad::git {

struct CommitInfo {
    std::string hash;
    std::string shortHash;
    std::string date;      // ISO 8601
    std::string subject;   // 提交信息首行
};

struct CommandResult {
    bool started = false;  // 进程是否成功启动
    int exitCode = -1;
    std::string out;       // stdout（原始字节，UTF-8）
    std::string err;       // stderr
    bool Ok() const { return started && exitCode == 0; }
};

// 以 argv 方式执行 git（禁止拼接 shell）；自动附加 -C repoDir、-c core.quotepath=false。
CommandResult RunGit(const std::string& repoDir, const std::vector<std::string>& args);

class GitService {
public:
    // 仓库
    std::string FindRepoRoot(const std::string& dir) const;       // 空串 = 不在仓库中
    bool OpenWorkspace(const std::string& dir);                   // 设置当前仓库根目录，返回是否找到仓库
    bool InitRepository(const std::string& dir, std::string* error); // git init + 空初始提交
    bool IsRepo() const;
    std::string RepoRoot() const;
    std::string RelativePath(const std::string& absPath) const;   // 相对仓库根；不在仓库内返回 ""

    // 针对单个文件的提交/历史/对比/还原（relPath 为相对仓库根路径）
    bool HasChanges(const std::string& relPath) const;
    bool SnapshotFile(const std::string& relPath, std::string* error); // 内容无变化时视为成功且不提交
    bool CommitFile(const std::string& relPath, const std::string& message, std::string* error);
    std::vector<CommitInfo> FileHistory(const std::string& relPath, std::string* error) const;
    CommandResult DiffSince(const std::string& commitHash, const std::string& relPath) const;
    bool RestoreFile(const std::string& relPath, const std::string& commitHash, std::string* error);
};

}  // namespace markpad::git
```

面板 `src/git/history_panel.h`（wx，位于主窗口底部）：

```cpp
namespace markpad {

class HistoryPanel : public wxWindow {
public:
    explicit HistoryPanel(wxWindow* parent);

    void SetWorkspace(const std::string& rootDir);  // 检测仓库；非仓库则弹窗询问是否初始化
    void SetDocument(const std::string& absPath);   // 当前文档变化（空串 = 无文档）
    void SetAutoSnapshotEnabled(bool enabled);
    bool IsAutoSnapshotEnabled() const;
    void OnDocumentSaved(const std::string& absPath); // app-shell 在保存成功后调用
    void Refresh();                                  // 重新加载历史列表与 diff
    void InitRepositoryAndEnable();                  // 供 app-shell 菜单项调用（未启用时）

    // 由 app-shell 接线
    std::function<bool()> confirmDiscardUnsaved;            // 阅读器有未保存修改时询问是否放弃
    std::function<void()> onRestoreCompleted;               // 还原成功后让阅读器 ReloadFromDisk
    std::function<void(const std::string& text)> onStatusMessage; // 状态栏通知（成功/失败信息）
};

}  // namespace markpad
```

## Behavior

### git 调用约定

- 只调用系统 `git`，不引入 libgit2；所有命令通过 argv 数组（fork/exec 或等价 API）执行，**禁止** shell 字符串拼接。
- 固定附加 `-C <repoRoot>` 与 `-c core.quotepath=false`（保证中文路径可读）；输出按原始字节收集为 UTF-8。
- 提交身份：若 `git config user.name` / `user.email` 缺失，仅在本次提交命令追加 `-c user.name=MarkPad -c user.email=markpad@localhost`，不改写用户配置。
- 所有针对文件的提交都只作用于目标文件（`git add -- <relPath>` + `git commit -m <msg> -- <relPath>` 形式），不得带上其他已暂存/未暂存改动。
- 内容与 HEAD 无差异时不创建空提交，按成功处理。

### 工作区与仓库

- `SetWorkspace(root)`：用 `git rev-parse --show-toplevel` 检测（`root` 可以是已有仓库的子目录，使用其顶层仓库）。
  - 若已在仓库：启用版本管理，刷新界面。
  - 若不在仓库：弹窗询问「是否为该文件夹初始化 Git 仓库以启用版本管理？」。
    - 选择初始化：执行 `git init` 并创建空初始提交（`--allow-empty -m "chore: initialize repository"`），启用版本管理。
    - 选择暂不：进入未启用状态；面板显示提示「当前文件夹未启用 Git 版本管理」与「初始化 Git 仓库」按钮。
- `InitRepositoryAndEnable()`：执行初始化 + 空初始提交，成功后切换为启用状态。
- 若系统找不到 `git` 或命令启动失败：面板进入不可用状态并显示明确错误（不崩溃）。

### 自动快照

- 默认开启；`SetAutoSnapshotEnabled` 可切换，由 `app-shell` 持久化配置。
- `OnDocumentSaved(absPath)`：当自动快照开启且仓库启用且文件在仓库内 → `SnapshotFile(relPath)`：
  - 提交信息：`snapshot: <relPath> @ <YYYY-MM-DD HH:MM:SS>`（本地时间）。
  - 成功后刷新历史列表并 `onStatusMessage("已创建快照 <shortHash>")`。
  - 失败（含 git 进程错误）**不阻塞、不撤销文件保存**：面板顶部显示错误条并 `onStatusMessage("快照失败：<原因>")`。
- 自动快照关闭时，`OnDocumentSaved` 仅刷新历史与 diff（工作区内容已变化）。

### 手动提交

- 面板顶部提供提交信息输入框与「提交当前文档」按钮。
- 提交信息去除首尾空白后为空 → 提示「提交信息不能为空」，不执行。
- 无当前文档 → 按钮禁用。
- 调用 `CommitFile(relPath, message)`：无变化 → 提示「没有需要提交的修改」；成功 → 清空输入框、刷新、通知状态栏「已提交 <shortHash>」；失败 → 弹 `wxMessageBox` 错误。
- 手动提交同样不包含其他文件的暂存/未暂存改动。

### 历史列表与 diff

- `SetDocument(absPath)`：记录当前文档并刷新；空串或无仓库时展示相应空状态。
- 历史列表按当前文档查询（`git log --follow`，最新在前），列：时间、短 hash、提交信息。中文路径与提交信息必须正确显示。
- 选中某历史版本 → 展示「该版本与当前工作区文件」的 unified diff（`git diff <hash> -- <relPath>`）；新增行绿色、删除行红色，等宽字体只读视图；无差异时提示「与当前内容无差异」。
- 刷新触发：`SetDocument`、打开仓库、保存后、手动提交、还原后、`Refresh()`。刷新后尽量保持原选中 commit（仍存在时）并更新 diff。
- 空状态：无文档「打开一个 Markdown 文件查看版本历史」；有文档但无提交历史「该文档暂无版本记录」；未启用仓库见上文。

### 还原

- 仅当选中了某个历史版本且有当前文档时「还原到此版本」按钮可用。
- 点击流程：
  1. 确认：`wxMessageBox` 告知将 `<file>` 还原到 `<shortHash>` 并创建新提交（取消则中止）；若 `confirmDiscardUnsaved` 返回 `false`（阅读器有未保存修改且用户取消）则中止。
  2. 读取 `git show <hash>:<relPath>` 内容写回工作区文件；写回后若内容与 HEAD 一致则不新建提交，否则提交 `restore: <relPath> to <shortHash>`（同样仅作用于该文件）。
  3. 调用 `onRestoreCompleted()`（app-shell 让阅读器 `ReloadFromDisk()`）并刷新，通知状态栏「已还原到 <shortHash>」。
  4. 任一步失败：弹窗错误；若文件已改写但提交失败，仍调用 `onRestoreCompleted()` 让界面与磁盘一致并报告错误。
- 还原以新提交记录，不修改/删除既有提交（禁止 `reset --hard`、`rebase`、强制推送等）。

## Commands

```
安装依赖:  brew install cmake wxwidgets
配置:      cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
构建:      cmake --build build -j
测试:      ctest --test-dir build --output-on-failure
单测:      ctest --test-dir build -R git --output-on-failure
运行:      open build/MarkPad.app
```

## Project Structure

```
src/git/
  git_client.{h,cpp}     argv 进程执行 + RunGit（纯逻辑，markpad_git）
  git_service.{h,cpp}    仓库检测、提交、历史、diff、还原（纯逻辑，markpad_git）
  history_panel.{h,cpp}  底部历史面板（wx，编入 MarkPad 可执行目标）
tests/
  test_git_service.cpp   基于临时 git 仓库的集成测试
```

## Code Style

- 同 `SPEC-markdown-core.md` 约定；`markpad_git` 不包含 wx 头文件。
- 时间格式：本地时间 `YYYY-MM-DD HH:MM:SS`（快照消息）；日志日期取 `%aI`（ISO 8601）。

```cpp
CommandResult RunGit(const std::string& repoDir, const std::vector<std::string>& args)
{
    // 组装 argv: {"git", "-C", repoDir, "-c", "core.quotepath=false", args...}
    // fork/exec，读取 stdout/stderr，等待退出码；不使用 /bin/sh
}
```

## Testing Strategy

- 集成测试 `tests/test_git_service.cpp`：每个用例在临时目录创建独立仓库（通过 `RunGit` 执行 `git init` 等），测试结束清理；通过环境变量隔离全局配置（如 `GIT_CONFIG_GLOBAL`/`GIT_CONFIG_NOSYSTEM`）验证无身份兜底。
- 用例覆盖：
  - `FindRepoRoot`：仓库内/子目录/仓库外；`OpenWorkspace` 指向仓库子目录时使用顶层仓库。
  - `InitRepository`：生成 `.git` 与初始提交，可重复检测。
  - `SnapshotFile`：新文件首次快照成功；其他已暂存/已修改文件不进入该提交且暂存状态保持；无变化再次快照不新增提交。
  - `CommitFile`：自定义提交信息生效；空信息拒绝；无变化返回“无需提交”。
  - `FileHistory`：最新在前、字段正确；中文文件名与中文提交信息不乱码。
  - `DiffSince`：展示新增/修改内容；与当前无差异时输出为空。
  - `RestoreFile`：写回旧内容并生成 `restore:` 提交，历史保留全部旧提交；内容已一致时不新增提交；文件不存在/非法 hash 返回错误不崩溃。
  - 无 `user.name`/`user.email` 时使用 MarkPad 兜底身份完成提交。
  - 非仓库目录上的操作返回错误而非崩溃。
- 面板交互（初始化询问、手动提交、diff 着色、还原确认与刷新、空状态、错误提示）在 macOS 上手动验收。

## Boundaries

- Always: git 命令使用 argv 且只作用于目标文件；提交前检查内容变化；快照/还原失败时给出可见反馈；保留全部历史（只增不改）。
- Ask first: 任何新的 git 写操作类型（如提交全部、丢弃改动、分支操作）；引入 libgit2 或其他 git 库；修改 `HistoryPanel` 回调签名。
- Never: 通过 shell 拼接命令（防止命令注入）；使用 `reset --hard`、`clean -f`、`rebase`、`amend`、`push --force`；覆盖未保存编辑而不经用户确认；把 git 失败当作静默忽略。

## Success Criteria

- 打开包含 Markdown 的普通文件夹时被询问是否初始化；选择初始化后仓库可用且历史面板工作；选择暂不使用则面板显示未启用提示与初始化按钮。
- 打开已有仓库（或其子目录）直接启用版本管理，不重复初始化。
- 自动快照开启时保存文档生成 `snapshot: <relPath> @ <时间>` 提交，仅包含当前文件；git 仓库中其他文件改动不受影响。
- 连续保存无改动内容不产生空提交。
- 关闭自动快照后保存不产生提交；重新开启后恢复。
- 手动填写提交信息提交当前文档成功；空信息与无改动均有明确提示。
- 历史列表按时间倒序显示当前文档的提交；中文文件名、中文提交信息正常显示。
- 选中历史版本可看到与当前工作区的 diff（增删行着色）；还原经确认后文件内容回到该版本，阅读器同步刷新，并生成新的 `restore:` 提交，旧提交全部保留。
- 还原时阅读器有未保存修改会要求确认放弃；取消则文件不变。
- 无 git 可用或命令失败时界面给出错误提示，不崩溃、不丢已保存内容。
- `test_git_service` 全部通过。

## Out of Scope (Deferred)

- 分支、合并、冲突解决、远端 push/pull/fetch、标签 —— V1 不做。
- 暂存区（stage/unstage）UI、提交任意文件集合、提交全部改动 —— 仅操作当前文档。
- 行级还原、amend、rebase、历史重写 —— 明确禁止。
- 异步/后台 git 操作与进度提示 —— V1 同步执行。
- 自动检测未提交变更徽标、文件树 Git 状态图标 —— V2。
- Git LFS、子模块、非 UTF-8 文本 diff、二进制 diff。

## Open Questions

无。
