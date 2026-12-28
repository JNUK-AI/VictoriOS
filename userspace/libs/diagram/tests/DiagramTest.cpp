#include <algorithm>
#include <diagram/Geometry.hpp>
#include <diagram/Graph.hpp>
#include <fstream>
#include <gtest/gtest.h>
#include <memory>
#include <vector>

namespace {
/// Test boundaries, empty rectangles, misses and paint order.
TEST(Diagram, Picking)
{
    diagram::Box boxes[] = { { 1, 0, 0, 10, 10 }, { 2, 5, 5, 15, 15 }, { 3, 6, 6, 6, 9 }, { 0, 0, 0, 20, 20 } };
    EXPECT_EQ(diagram::pick(boxes, 4, 0, 0), 1U);
    EXPECT_EQ(diagram::pick(boxes, 4, 6, 6), 2U);
    EXPECT_EQ(diagram::pick(boxes, 4, 10, 0), 0U);
    EXPECT_EQ(diagram::pick(boxes, 4, 0, 10), 0U);
    EXPECT_EQ(diagram::pick(nullptr, 0, 1, 1), 0U);
    EXPECT_EQ(diagram::pick(boxes, 4, 15, 15), 0U);
}

/// Reject missing endpoints and retain disconnected vertices.
TEST(Diagram, Unresolved)
{
    auto graph = std::make_unique<diagram::Graph>();
    EXPECT_FALSE(graph->insert(0));
    EXPECT_FALSE(graph->insert(diagram::capacity + 1));
    ASSERT_TRUE(graph->insert(4));
    EXPECT_FALSE(graph->insert(4));
    EXPECT_EQ(graph->connect(4, 5), diagram::Link::missingTarget);
    EXPECT_EQ(graph->connect(5, 4), diagram::Link::missingSource);
    graph->layout();
    EXPECT_NE(graph->find(4), nullptr);
    EXPECT_EQ(graph->find(5), nullptr);
    EXPECT_EQ(graph->closure(4, false).count, 1U);
    EXPECT_EQ(graph->closure(5, true).count, 0U);
}

/// Check cycle termination and deterministic cycle breaking.
TEST(Diagram, Cycle)
{
    auto graph = std::make_unique<diagram::Graph>();
    for (unsigned id : { 3U, 1U, 2U, 4U })
        ASSERT_TRUE(graph->insert(id));
    ASSERT_EQ(graph->connect(1, 2), diagram::Link::added);
    ASSERT_EQ(graph->connect(2, 3), diagram::Link::added);
    ASSERT_EQ(graph->connect(3, 1), diagram::Link::added);
    graph->layout();
    EXPECT_EQ(graph->closure(2, false).count, 3U);
    EXPECT_EQ(graph->closure(2, true).count, 3U);
    EXPECT_EQ(graph->find(1)->layer, 0U);
    EXPECT_EQ(graph->find(3)->layer, 2U);
    EXPECT_NE(graph->find(1)->row, graph->find(4)->row);
}

/// Replay the independent graph twice with opposite record order.
TEST(Diagram, Centurion)
{
    std::ifstream file(DIAGRAM_DATA);
    unsigned size {}, start {}, links {};
    ASSERT_TRUE(file >> size >> start >> links);
    ASSERT_EQ(size, 1245U);
    ASSERT_EQ(links, 3680U);
    std::vector<std::pair<unsigned, unsigned>> edges(links);
    for (auto& [from, to] : edges)
        ASSERT_TRUE(file >> from >> to);
    auto a = std::make_unique<diagram::Graph>();
    auto b = std::make_unique<diagram::Graph>();
    for (unsigned id = 1; id <= size; ++id) {
        ASSERT_TRUE(a->insert(id));
        ASSERT_TRUE(b->insert(size + 1 - id));
    }
    for (auto [from, to] : edges)
        ASSERT_EQ(a->connect(from, to), diagram::Link::added);
    std::reverse(edges.begin(), edges.end());
    for (auto [from, to] : edges)
        ASSERT_EQ(b->connect(from, to), diagram::Link::added);
    a->layout();
    b->layout();
    for (bool reverse : { false, true }) {
        const auto actual = a->closure(start, reverse);
        unsigned count {};
        ASSERT_TRUE(file >> count);
        ASSERT_EQ(actual.count, count);
        for (unsigned i = 0; i < count; ++i) {
            unsigned id {};
            ASSERT_TRUE(file >> id);
            EXPECT_TRUE(actual.seen[id]);
        }
    }
    for (unsigned id = 1; id <= size; ++id) {
        ASSERT_NE(a->find(id), nullptr);
        ASSERT_NE(b->find(id), nullptr);
        EXPECT_EQ(a->find(id)->layer, b->find(id)->layer);
        EXPECT_EQ(a->find(id)->row, b->find(id)->row);
        EXPECT_TRUE(a->closure(id, true) == b->closure(id, true));
        EXPECT_TRUE(a->closure(id, false) == b->closure(id, false));
    }
    for (auto [from, to] : edges)
        EXPECT_LT(a->find(from)->layer, a->find(to)->layer);
}
}
