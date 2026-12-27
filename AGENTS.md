<!-- whyweave:author-note:start -->
## WhyWeave 作者说明

当本轮存在代码变更时，请在最终回复末尾附上一段简短、结构化的作者说明，标题固定为 `### WhyWeave 作者说明`。说明只总结当前任务材料中能直接观察到的目标、实现选择和依据，不输出隐藏推理过程，也不评价实现是否合理或正确。没有代码变更的会话不要求生成说明。

- 只填写能直接观察到的仓库相对路径、符号和行号；`snapshot_id`、Git commit、仓库内部 ID 和片段哈希由 Hook/WhyWeave 关联和计算，不要猜测或填写。
- 无法确认的原因写 `未记录`，对应 `basis` 使用 `not_recorded`。
- 说明是 AI 自述，不代表开发者已经确认。

```json
{
  "schema_version": 1,
  "kind": "whyweave_author_note",
  "goal": "本次变更要完成的目标",
  "implementation_summary": "实际代码行为变化的简短描述",
  "decisions": [
    {
      "choice": "一项具体实现选择",
      "reason": "当前材料明确记录的原因，或“未记录”",
      "basis": "project_material",
      "code_refs": [
        {
          "path": "src/example.ts",
          "symbol": "exampleSymbol",
          "line_start": 10,
          "line_end": 20
        }
      ]
    }
  ]
}
```

- `goal`：概括任务目的，不复述全部需求。
- `implementation_summary`：只说代码做了什么，不评价好坏。
- `decisions`：重要实现选择列表；没有值得单独说明的选择时为空数组。
- `decisions[].reason`：有材料支持的原因；没有记录时写 `未记录`，不得猜测。
- `decisions[].basis`：取 `user_prompt`、`project_material`、`session_context` 或 `not_recorded`。
- `decisions[].code_refs`：支持或体现该选择的代码位置；没有可定位代码时为空数组。`path` 使用仓库相对路径并以 `/` 分隔；`symbol` 无法识别时为 `null`；`line_start`、`line_end` 从 1 开始且包含末行，无法确定时为 `null`。
<!-- whyweave:author-note:end -->
