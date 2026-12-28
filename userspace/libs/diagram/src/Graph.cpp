#include <diagram/Graph.hpp>
/// Directed graph traversal.
namespace diagram {
/// @brief Check bounds before looking up a position.
const Position* Graph::find(unsigned id) const noexcept
{
    return ((id <= capacity) && present[id]) ? &positions[id] : nullptr;
}
/// @brief Reserve a unique identifier.
bool Graph::insert(unsigned id) noexcept
{
    if ((id == 0U) || (id > capacity) || present[id]) {
        return false;
    }
    present[id] = true;
    ++size;
    return true;
}
/// @brief Commit both links after validation.
Link Graph::connect(unsigned from, unsigned to) noexcept
{
    if (find(from) == nullptr) {
        return Link::missingSource;
    }
    if (find(to) == nullptr) {
        return Link::missingTarget;
    }
    if (used == edgeLimit) {
        return Link::full;
    }
    ++used;
    arcs[0][used]  = { to, heads[0][from] };
    arcs[1][used]  = { from, heads[1][to] };
    heads[0][from] = used;
    heads[1][to]   = used;
    return Link::added;
}
/// @brief Mark queued vertices before expansion to bound queue length.
Reach Graph::closure(unsigned start, bool reverse) const noexcept
{
    Reach result;
    if (find(start) == nullptr) {
        return result;
    }
    const unsigned direction { static_cast<unsigned>(reverse) };
    unsigned queue[capacity] {};
    queue[0]           = start;
    result.seen[start] = true;
    result.count       = 1U;
    for (unsigned index = 0U; index < result.count; ++index) {
        unsigned edge { heads[direction][queue[index]] };
        while (edge != 0U) {
            const Arc& arc { arcs[direction][edge] };
            if (!result.seen[arc.neighbour]) {
                result.seen[arc.neighbour] = true;
                queue[result.count]        = arc.neighbour;
                ++result.count;
            }
            edge = arc.next;
        }
    }
    return result;
}
}
