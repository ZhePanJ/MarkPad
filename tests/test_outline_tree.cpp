#include "test_util.h"

#include <string>
#include <vector>

#include "outline/outline_tree.h"

using markpad::BuildOutlineTree;
using markpad::Heading;
using markpad::OutlineNode;

namespace {

Heading MakeHeading(int level, const std::string& text)
{
    Heading heading;
    heading.level = level;
    heading.text = text;
    heading.id = "h-" + text;
    return heading;
}

std::vector<Heading> Headings(std::initializer_list<Heading> items)
{
    return std::vector<Heading>(items);
}

void CollectPreOrder(const std::vector<OutlineNode>& nodes, std::vector<std::string>& out)
{
    for (const OutlineNode& node : nodes) {
        out.push_back(node.heading.text);
        CollectPreOrder(node.children, out);
    }
}

void CollectLevels(const std::vector<OutlineNode>& nodes, std::vector<std::string>& out,
                   int depth)
{
    for (const OutlineNode& node : nodes) {
        out.push_back(std::to_string(depth) + ":" + std::to_string(node.heading.level) + ":" +
                      node.heading.text);
        CollectLevels(node.children, out, depth + 1);
    }
}

void TestMultipleTopLevelHeadings()
{
    const std::vector<OutlineNode> tree =
        BuildOutlineTree(Headings({MakeHeading(1, "a"), MakeHeading(1, "b"),
                                   MakeHeading(1, "c")}));
    CHECK_EQ(tree.size(), static_cast<size_t>(3));
    CHECK_EQ(tree[0].heading.text, std::string("a"));
    CHECK_EQ(tree[1].heading.text, std::string("b"));
    CHECK_EQ(tree[2].heading.text, std::string("c"));
    CHECK(tree[0].children.empty());
    CHECK(tree[1].children.empty());
    CHECK(tree[2].children.empty());
}

void TestTypicalDocumentHierarchy()
{
    const std::vector<OutlineNode> tree = BuildOutlineTree(Headings({
        MakeHeading(1, "title"),
        MakeHeading(2, "intro"),
        MakeHeading(2, "usage"),
        MakeHeading(3, "install"),
        MakeHeading(1, "api"),
        MakeHeading(2, "methods"),
    }));
    CHECK_EQ(tree.size(), static_cast<size_t>(2));
    CHECK_EQ(tree[0].heading.text, std::string("title"));
    CHECK_EQ(tree[0].children.size(), static_cast<size_t>(2));
    CHECK_EQ(tree[0].children[0].heading.text, std::string("intro"));
    CHECK(tree[0].children[0].children.empty());
    CHECK_EQ(tree[0].children[1].heading.text, std::string("usage"));
    CHECK_EQ(tree[0].children[1].children.size(), static_cast<size_t>(1));
    CHECK_EQ(tree[0].children[1].children[0].heading.text, std::string("install"));
    CHECK(tree[0].children[1].children[0].children.empty());

    CHECK_EQ(tree[1].heading.text, std::string("api"));
    CHECK_EQ(tree[1].children.size(), static_cast<size_t>(1));
    CHECK_EQ(tree[1].children[0].heading.text, std::string("methods"));
}

void TestFirstHeadingNotH1()
{
    const std::vector<OutlineNode> tree =
        BuildOutlineTree(Headings({MakeHeading(2, "top"), MakeHeading(3, "child"),
                                   MakeHeading(2, "sibling")}));
    CHECK_EQ(tree.size(), static_cast<size_t>(2));
    CHECK_EQ(tree[0].heading.text, std::string("top"));
    CHECK_EQ(tree[0].children.size(), static_cast<size_t>(1));
    CHECK_EQ(tree[0].children[0].heading.text, std::string("child"));
    CHECK_EQ(tree[1].heading.text, std::string("sibling"));
    CHECK(tree[1].children.empty());
}

void TestLevelJump()
{
    const std::vector<OutlineNode> tree = BuildOutlineTree(Headings({
        MakeHeading(1, "h1"),
        MakeHeading(3, "h3"),
        MakeHeading(2, "h2"),
        MakeHeading(4, "h4"),
    }));
    CHECK_EQ(tree.size(), static_cast<size_t>(1));
    CHECK_EQ(tree[0].heading.text, std::string("h1"));
    CHECK_EQ(tree[0].children.size(), static_cast<size_t>(2));
    CHECK_EQ(tree[0].children[0].heading.text, std::string("h3"));
    CHECK(tree[0].children[0].children.empty());
    CHECK_EQ(tree[0].children[1].heading.text, std::string("h2"));
    CHECK_EQ(tree[0].children[1].children.size(), static_cast<size_t>(1));
    CHECK_EQ(tree[0].children[1].children[0].heading.text, std::string("h4"));
}

void TestEmptyInput()
{
    const std::vector<OutlineNode> tree = BuildOutlineTree({});
    CHECK(tree.empty());
}

void TestOrderAndNoLostNodes()
{
    const std::vector<Heading> input = Headings({
        MakeHeading(1, "a"),
        MakeHeading(3, "b"),
        MakeHeading(2, "c"),
        MakeHeading(4, "d"),
        MakeHeading(1, "e"),
        MakeHeading(2, "f"),
        MakeHeading(2, "g"),
        MakeHeading(6, "h"),
    });
    const std::vector<OutlineNode> tree = BuildOutlineTree(input);

    std::vector<std::string> flattened;
    CollectPreOrder(tree, flattened);
    CHECK_EQ(flattened.size(), input.size());
    for (size_t i = 0; i < input.size() && i < flattened.size(); ++i) {
        CHECK_EQ(flattened[i], input[i].text);
    }

    std::vector<std::string> levels;
    CollectLevels(tree, levels, 0);
    const std::vector<std::string> expected = {
        "0:1:a", "1:3:b", "1:2:c", "2:4:d", "0:1:e", "1:2:f", "1:2:g", "2:6:h",
    };
    CHECK_EQ(levels.size(), expected.size());
    for (size_t i = 0; i < expected.size() && i < levels.size(); ++i) {
        CHECK_EQ(levels[i], expected[i]);
    }
}

void TestSameOrHigherLevelPops()
{
    const std::vector<OutlineNode> tree = BuildOutlineTree(Headings({
        MakeHeading(2, "a"),
        MakeHeading(4, "b"),
        MakeHeading(3, "c"),
        MakeHeading(3, "d"),
        MakeHeading(2, "e"),
    }));
    CHECK_EQ(tree.size(), static_cast<size_t>(2));
    CHECK_EQ(tree[0].heading.text, std::string("a"));
    CHECK_EQ(tree[0].children.size(), static_cast<size_t>(3));
    if (tree[0].children.size() == 3) {
        CHECK_EQ(tree[0].children[0].heading.text, std::string("b"));
        CHECK_EQ(tree[0].children[1].heading.text, std::string("c"));
        CHECK_EQ(tree[0].children[2].heading.text, std::string("d"));
        CHECK(tree[0].children[0].children.empty());
        CHECK(tree[0].children[1].children.empty());
        CHECK(tree[0].children[2].children.empty());
    }
    CHECK_EQ(tree[1].heading.text, std::string("e"));
    CHECK(tree[1].children.empty());
}

}  // namespace

int main()
{
    TestMultipleTopLevelHeadings();
    TestTypicalDocumentHierarchy();
    TestFirstHeadingNotH1();
    TestLevelJump();
    TestEmptyInput();
    TestOrderAndNoLostNodes();
    TestSameOrHigherLevelPops();
    return TEST_MAIN_RESULT();
}
