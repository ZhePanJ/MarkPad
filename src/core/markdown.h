#pragma once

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

struct RenderResult {
    std::string html;
    std::vector<Heading> outline;
};

RenderResult RenderMarkdown(std::string_view markdown);
std::string Slugify(std::string_view text);

}  // namespace markpad
