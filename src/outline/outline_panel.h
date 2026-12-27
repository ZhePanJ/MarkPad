#pragma once

#include <functional>
#include <string>
#include <vector>

#include <wx/window.h>

#include "core/markdown.h"

class wxBoxSizer;

namespace markpad::ui {
class PaintPanel;
}

namespace markpad {

struct OutlineNode;

struct OutlineRow {
    std::string id;
    std::string text;
    int level = 1;
    bool placeholder = false;
};

class OutlineListView;

class OutlinePanel : public wxWindow {
public:
    explicit OutlinePanel(wxWindow* parent);

    void SetOutline(const std::vector<Heading>& outline);   // 全量重建
    void SetActiveHeading(const std::string& id);           // 高亮当前章节；id 不存在则忽略

    std::function<void(const std::string& id)> onHeadingSelected; // 用户点击标题时触发

private:
    void Rebuild(const std::vector<OutlineNode>& nodes);
    void HandleRowClick(const OutlineRow& row);

    OutlineListView* m_view = nullptr;
    ui::PaintPanel* m_header = nullptr;
    ui::PaintPanel* m_footer = nullptr;
    std::vector<OutlineRow> m_rows;
    std::string m_activeId;
    int m_headingCount = 0;
};

}  // namespace markpad
