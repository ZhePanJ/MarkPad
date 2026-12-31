#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace markpad {

struct Heading {
    int level = 0;
    std::string text;
    std::string id;
    int line = 0;  // 原文起始行（0-based）
};

struct BlockSpan {
    size_t start = 0;  // 规范化原文中的起始字节偏移
    size_t end = 0;    // 结束字节偏移（不含）
};

struct RenderResult {
    std::string html;
    std::vector<Heading> outline;
    std::vector<BlockSpan> blocks;
};

// withSourceRanges 为 true 时为块级元素添加 data-source-start/end 属性。
RenderResult RenderMarkdown(std::string_view markdown, bool withSourceRanges = false);
std::string Slugify(std::string_view text);

}  // namespace markpad
