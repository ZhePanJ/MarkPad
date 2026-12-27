#include "outline/outline_tree.h"

namespace markpad {

std::vector<OutlineNode> BuildOutlineTree(const std::vector<Heading>& outline)
{
    std::vector<OutlineNode> roots;
    struct Frame {
        int level;
        OutlineNode* node;
    };
    std::vector<Frame> stack;
    for (const Heading& heading : outline) {
        OutlineNode node;
        node.heading = heading;
        while (!stack.empty() && stack.back().level >= heading.level) {
            stack.pop_back();
        }
        if (stack.empty()) {
            roots.push_back(std::move(node));
            stack.push_back({heading.level, &roots.back()});
        } else {
            OutlineNode* parent = stack.back().node;
            parent->children.push_back(std::move(node));
            stack.push_back({heading.level, &parent->children.back()});
        }
    }
    return roots;
}

}  // namespace markpad
