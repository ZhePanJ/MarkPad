# Spec: MarkPad document-annotations — V1

## Objective

为 Markdown 文档增加高亮与评论标注能力，并在**不修改文档内容**的前提下可靠地记住标注位置。标注持久化在文档之外的旁路文件；文档被编辑、重排或外部修改后，通过「文本证据 + 位置提示 + 结构路径」重新定位，无法可靠恢复时进入孤立状态而不是静默丢失或错挂。

依赖 `markdown-core` 提供的块级源码范围、`reader-editor` 的源码/预览显示与文档生命周期、`workspace-tree` 的工作区路径。锚点与重定位算法为纯逻辑，不依赖 wx，可独立单测。

## Scope (V1)

- 标注对象：文档中的**单个 Markdown 块内**的连续文本范围（段落、标题、列表项、引用、代码块等），可以整块或块内一部分；跨块选区不支持。
- 标注内容：纯文本评论（可为空，表示仅高亮）；单一强调色即可，不设多色/标签/作者。
- 显示：源码编辑器与预览视图中同步高亮；点击高亮可查看、编辑、删除评论。
- 存储：旁路 JSON，**绝不向 Markdown 文档写入任何标记**。
- 重定位：文档变量后自动重定位；歧义或找不到时进入 orphan（孤立）状态并保留评论。

## Position Model: Selector Bundle

单个标注的位置不存单一偏移量，而是存一组选择器，字段如下（所有偏移均针对 **LF 规范化后的 UTF-8 内容**）：

| 字段 | 含义 |
|---|---|
| `quote` | 被标注的原文文本，重定位的核心证据 |
| `prefix` | `quote` 前紧邻的上下文，最多 64 个 Unicode 码点 |
| `suffix` | `quote` 后紧邻的上下文，最多 64 个 Unicode 码点 |
| `startOffset` / `endOffset` | 规范化内容中的 UTF-8 字节偏移，仅作位置提示 |
| `startLine` | 0-based 起始行，调试与降级参考 |
| `headingPath` | 标注所在位置的标题路径（各级标题文本，从顶层开始） |
| `blockIndex` | 所属块在该标题章节内的序号（0-based） |
| `contentHash` | 创建/上次成功重定位时整篇规范化内容的指纹（如 SHA-256 或 FNV-1a 64，实现自定） |

`quote` 为空不允许创建标注；`prefix`/`suffix` 按实际可用长度截取，靠近文档开头/结尾时可以为空。

## Re-anchoring Algorithm

打开文档、保存、外部重载或预览防抖重渲染时，对每条标注的 `anchor` 与当前内容执行一次重定位。

### 0. 规范化

- 读取内容后统一把 CRLF / CR 换成 LF，再计算字节偏移。
- 匹配与相似度比较在 Unicode 码点序列上进行（不是 UTF-8 字节，也不是 UTF-16），避免中文字符与索引错位；与源码编辑器交互时在边界换算为 UTF-8 字节偏移。

### 1. 快速路径

若 `Hash(当前规范化内容) == anchor.contentHash`，直接使用 `startOffset`/`endOffset`，不做搜索与打分。

### 2. 生成候选

- 在当前内容中查找 `quote` 的全部精确出现位置（KMP 或标准查找均可）。
- V1 不做模糊匹配：找不到精确 `quote` 即判定 orphan。
- 每个出现位置生成一个候选，候选区间为 `[i, i + len(quote))`。

### 3. 计算分项

对每个候选位置 `i`：

**上下文相似度 `context`**

- 实际前缀窗口 = `文档[max(0, i - len(P)), i)`，与存储的 `P` **右对齐**比较；
- 实际后缀窗口 = `文档[i + len(Q), min(n, i + len(Q) + len(S)))`，与存储的 `S` **左对齐**比较；
- 单侧相似度使用归一化 Levenshtein：

```
lev(a, b) = 经典编辑距离（插入/删除/替换代价均为 1）
sim(a, b) = 1 - lev(a, b) / max(len(a), len(b))     // 全空时为 1
```

```
context = (len(P) * prefSim + len(S) * sufSim) / (len(P) + len(S))
```

- `len(P) == 0` 时前缀权重为 0，只用 suffix；`len(S) == 0` 同理；两者都为空则 `context` 取中性值 0.5。

**距离分 `distance`**

```
distance = exp(-|candStart - oldStart| / D)     // D = 1024 码点
```

`candStart` 与 `oldStart` 换算为码点下标后计算距离。指数衰减只作为软偏好，允许整篇前移/后移。

**结构分 `structure`**

- 候选所在标题路径与 `headingPath` 完全相同：1.0；
- 共享至少一个非空标题前缀：0.5；
- 否则：0；
- 双方均无标题（空路径）视作相同：1.0。

### 4. 总分与判定

```
total = 0.65 * context + 0.25 * distance + 0.10 * structure
```

取总分最高的候选 `best`，第二高为 `second`：

- 接受条件：`best >= 0.70`，且无第二候选或 `best - second >= 0.15`；
- 否则判为 **orphan**；
- 接受后把标注的 `anchor` 更新为新位置的全部字段，并用当前内容哈希刷新 `contentHash`。

### 5. Orphan 处理

- orphan 标注保留在存储与界面列表中，标记为「原位置已变更」，不自动删除、不静默关联。
- 用户可手动重新关联（在当前文档重新选择范围）或删除。
- 任何重定位失败都不得导致评论文本丢失。

## Persistence

- 存储在文档之外。工作区内默认路径：`<workspace>/.markpad/annotations/<文档相对路径>.json`（例如 `docs/guide.md` → `.markpad/annotations/docs/guide.md.json`）。
- 无工作区或单文件打开时的退化路径：应用数据目录下按文档绝对路径的哈希命名。
- 旁路文件与文档 Git 历史相互独立；`.markpad/` 是否加入 `.gitignore` 由用户决定，代码不自动修改仓库配置。

建议结构：

```json
{
  "version": 1,
  "document": "docs/guide.md",
  "annotations": [
    {
      "id": "uuid-string",
      "comment": "评论内容",
      "createdAt": "2026-12-30T10:00:00Z",
      "updatedAt": "2026-12-30T10:00:00Z",
      "anchor": {
        "quote": "被标注的原文",
        "prefix": "前文",
        "suffix": "后文",
        "startOffset": 1200,
        "endOffset": 1206,
        "startLine": 30,
        "headingPath": ["第一章", "背景"],
        "blockIndex": 3,
        "contentHash": "hash-string"
      }
    }
  ]
}
```

约束：

- 文件缺失视为无标注；JSON 损坏或字段非法时该文档按无标注处理，不得崩溃，且不得覆盖原损坏文件（备份或跳过写入后提示）。
- 写入采用「临时文件 + 原子重命名」，保留其他标注；删除最后一条标注时可写空列表或删除旁路文件。
- `version` 用于后续迁移；当前仅支持 `1`。

## Markdown 与视图映射

- 扩展 `markdown-core`：块级输出（标题、段落、列表项、引用、代码块、表格等）携带源码起止字节范围，渲染出的预览 HTML 元素带 `data-source-start` / `data-source-end` 属性。这是源码与预览双向映射的基础，不依赖在 DOM 纯文本里盲搜。
- 源码视图：使用 Scintilla indicator 按字节范围高亮；选区创建标注时从编辑器读取字节范围，再换算为规范化内容偏移。
- 预览视图：注入脚本根据 `data-source-*` 属性与 DOM 文本偏移定位并包裹高亮；点击高亮通过现有脚本消息通道上报标注 id（新增消息类型）；预览重渲染后重新注入高亮。
- 从渲染后的 HTML 反推源码范围时需处理行内格式（加粗、行内代码等）拆分文本节点的情况；V1 限定单块内选区，映射始终在同一块范围内完成。
- 选区跨越不同块时拒绝创建并提示「暂不支持跨块标注」。

## Behavior

### 加载与显示

- 打开文档：读取旁路文件，对每条标注执行重定位；可定位的立即在源码与预览高亮，无法定位的进入 orphan 列表。
- 切换模式（Source / Preview / Split）时保持同一组标注与高亮。
- 关闭文档：保存未落盘的标注修改后释放当前文档状态。

### 创建与编辑

- 源码或预览中选择单块内文本 → 菜单/右键「添加标注」→ 输入评论 → 保存到旁路文件并刷新两处高亮。
- 点击已有高亮打开评论编辑，可修改评论或删除标注；删除同时移除两处高亮。
- 评论为空的标注为纯高亮，不显示空评论弹层。
- 标注操作不改变文档内容和文档脏状态，不触发 `onDirtyChanged` / `onDocumentSaved`，也不写入 Git 快照触发的文档变更流程。

### 文档变化

- 编辑器输入时：源码 indicator 随文本自动移动；防抖重渲染时对当前内存文本重定位并刷新预览高亮；不因此写旁路文件，直到保存或标注本身被编辑。
- 保存/外部重载后：以新内容重定位全部标注，并持久化更新后的 `anchor`。
- 文档被其他工具重写导致 `quote` 消失：进入 orphan，界面提示但不弹侵入式对话框。

## Proposed Interfaces

纯逻辑模块 `src/annotations/`（不依赖 wx）：

- `anchor`：选择器结构、Levenshtein、归一化相似度、重定位打分、orphan 判定结果。
- `annotation_store`：旁路文件路径解析、JSON 读写、原子保存、损坏文件容错。

UI 侧由 `reader-editor`、`markdown-core` 与 `app-shell` 承接：

- `markdown-core` 增加块级源码范围元数据；
- `reader-panel` 负责选区创建、Scintilla 高亮、预览注入与点击回调；
- `app-shell` 负责菜单动作与评论编辑对话框接线。

## Project Structure

```
src/annotations/
  anchor.{h,cpp}             选择器、相似度、重定位（纯逻辑）
  annotation_store.{h,cpp}   旁路 JSON 存取（纯逻辑，可注入文件 IO）
tests/
  test_annotations_anchor.cpp
  test_annotation_store.cpp
spec/
  SPEC-document-annotations.md
```

## Testing Strategy

- 纯逻辑单测：
  - `lev` 与归一化相似度：空串、全同、单字符替换、插入、整段改写、中文码点计算。
  - 重定位：未变更快速路径；前文插入段落导致偏移变化；附近小改仍能命中；重复 `quote` 由上下文/距离区分；重复文本分数接近时判 orphan；`quote` 被删除判 orphan；标题重命名后由上下文兜底；距离权重随偏移衰减。
  - 加权上下文：前缀为空、后缀为空、上下文长度不等时的权重计算。
  - 存储：读写往返、文件缺失、非法 JSON 不崩溃且不覆盖、原子写入、最后一条删除。
- UI 行为在 macOS 手动验收（见 Success Criteria）；映射依赖解析器新增的范围元数据，可先用固定 HTML 样本做纯逻辑映射测试。

## Boundaries

- Always: 文档零写入；orphan 永不丢评论、永不静默错挂；旁路写入原子化；UTF-8 / Unicode 边界安全。
- Ask first: 引入新的 Markdown 扩展或评论文法；改变现有 `RenderResult` 公共结构；修改 `.gitignore` 或仓库配置。
- Never: 把标注写入 Markdown 源码；在没有用户确认时删除 orphan 或覆盖损坏的旁路文件；让标注操作影响文档脏状态和保存流程。

## Success Criteria

- 打开带标注的文档，未变更时无需搜索直接命中高亮；源码与预览高亮范围一致。
- 在文档前部插入/删除段落并保存后，标注仍指向原文本；预览重渲染后高亮正确。
- 文档中同一短语出现多次时，依据上下文与距离选中正确一处；无法区分时进入 orphan 并保留评论。
- 被标注文本删除后，标注进入 orphan，界面可见且可手动重新关联或删除，评论不丢失。
- 单块内选区可创建评论并持久化；再次打开文档后恢复；文档源码与 Git diff 中不出现任何标注痕迹。
- 跨块选区被拒绝并给出提示；损坏的旁路文件不影响文档正常打开。
- 标注增删改不触发文档未保存状态。

## Out of Scope (Deferred)

- 跨块、跨标题的多段选区标注。
- `quote` 模糊匹配（编辑距离滑窗候选）、空白折叠匹配。
- 多颜色、标签、作者、回复线程、建议修改（CriticMarkup 等）。
- 标注导出的 Markdown/HTML、跨设备同步、多人协作冲突自动合并。
- 外部文件被删除/改名后的标注迁移。
- 在编辑器中实时模糊重锚（输入过程中仅做偏移跟随与防抖重定位）。

## Open Questions

- `.markpad/` 是否应默认引导用户加入 `.gitignore`，还是提供项目级开关（允许随仓库共享标注）？
- 预览高亮是否采用单一强调色还是跟随主题自动配色？留待实现阶段视觉确认。
