#include <diagram/Graph.hpp>
/// Deterministic hierarchical layout.
namespace diagram {
/// @brief Select a ready vertex or break a cycle at the first pending identifier.
/// @param pending Unplaced vertices.
/// @param incoming Unplaced parent counts.
/// @return The smallest available identifier.
/// @satisfies VICTORIOS-DIAGRAM-010
static unsigned choose(const bool* pending, const unsigned* incoming) noexcept
{
    unsigned fallback {};
    for (unsigned id = 1U; id <= capacity; ++id) {
        if (pending[id]) {
            if (incoming[id] == 0U) {
                return id;
            }
            if (fallback == 0U) {
                fallback = id;
            }
        }
    }
    return fallback;
}
/// @brief Compute longest path layers and assign rows in identifier order.
void Graph::layout() noexcept
{
    unsigned incoming[capacity + 1U] {};
    bool pending[capacity + 1U] {};
    for (unsigned id = 1U; id <= capacity; ++id) {
        pending[id]   = present[id];
        positions[id] = {};
        for (unsigned edge = heads[1][id]; edge != 0U; edge = arcs[1][edge].next) {
            ++incoming[id];
        }
    }
    for (unsigned index = 0U; index < size; ++index) {
        const unsigned id { choose(pending, incoming) };
        pending[id] = false;
        const unsigned nextLayer { positions[id].layer + 1U };
        for (unsigned edge = heads[0][id]; edge != 0U; edge = arcs[0][edge].next) {
            const unsigned to { arcs[0][edge].neighbour };
            if (pending[to]) {
                --incoming[to];
                if (positions[to].layer < nextLayer) {
                    positions[to].layer = nextLayer;
                }
            }
        }
    }
    unsigned rows[capacity] {};
    for (unsigned id = 1U; id <= capacity; ++id) {
        if (present[id]) {
            unsigned& row { rows[positions[id].layer] };
            positions[id].row = row;
            ++row;
        }
    }
}
}
