#pragma once

#include <vector>

#include "core/markdown.h"

namespace markpad {

struct OutlineNode {
    Heading heading;
    std::vector<OutlineNode> children;
};

// 按标题层级构造嵌套树：level 更深的标题成为前一个较浅标题的子节点。
std::vector<OutlineNode> BuildOutlineTree(const std::vector<Heading>& outline);

}  // namespace markpad
