#pragma once
/// Directed graph and layout.
namespace diagram {
/// Largest stable identifier.
/// @satisfies VICTORIOS-DIAGRAM-003
inline constexpr unsigned capacity = 4096U;
/// Maximum edge count.
/// @satisfies VICTORIOS-DIAGRAM-005
inline constexpr unsigned edgeLimit = 16384U;
/// Result of inserting an edge.
/// @satisfies VICTORIOS-DIAGRAM-004
enum class Link {
    added, ///< Both directions indexed.
    missingSource, ///< Unknown origin.
    missingTarget, ///< Unknown destination.
    full ///< Storage exhausted.
};
/// Grid coordinates.
/// @satisfies VICTORIOS-DIAGRAM-008
struct Position final {
    /// Horizontal dependency level.
    /// @satisfies VICTORIOS-DIAGRAM-008
    unsigned layer {};
    /// Vertical rank.
    /// @satisfies VICTORIOS-DIAGRAM-008
    unsigned row {};
};
/// Reflexive reachability set.
/// @satisfies VICTORIOS-DIAGRAM-006
struct Reach final {
    /// Membership flags.
    /// @satisfies VICTORIOS-DIAGRAM-006
    bool seen[capacity + 1U] {};
    /// Number of distinct vertices.
    /// @satisfies VICTORIOS-DIAGRAM-006
    unsigned count {};
    /// @brief Compare membership and size.
    /// @param other Second result.
    /// @return True for identical sets.
    /// @satisfies VICTORIOS-DIAGRAM-006
    bool operator==(const Reach& other) const = default;
};
/// Directed graph with caller-owned storage.
/// @satisfies VICTORIOS-DIAGRAM-003
class Graph final {
public:
    /// @brief Register an isolated vertex.
    /// @param id Stable identifier.
    /// @return False for duplicates or invalid identifiers.
    /// @satisfies VICTORIOS-DIAGRAM-003
    bool insert(unsigned id) noexcept;
    /// @brief Index a directed edge in both directions.
    /// @param from Origin identifier.
    /// @param to Destination identifier.
    /// @return Insertion status without partial updates.
    /// @satisfies VICTORIOS-DIAGRAM-004
    Link connect(unsigned from, unsigned to) noexcept;
    /// @brief Locate a vertex.
    /// @param id Stable identifier.
    /// @return Borrowed position or null for an absent vertex.
    /// @satisfies VICTORIOS-DIAGRAM-008
    const Position* find(unsigned id) const noexcept;
    /// @brief Visit each reachable vertex once.
    /// @param start Starting identifier.
    /// @param reverse Follow incoming edges when true.
    /// @return Membership flags or an empty set for an unknown start.
    /// @satisfies VICTORIOS-DIAGRAM-007
    Reach closure(unsigned start, bool reverse) const noexcept;
    /// @brief Recompute the grid after changes.
    /// @satisfies VICTORIOS-DIAGRAM-009
    void layout() noexcept;

private:
    /// One adjacency entry.
    /// @satisfies VICTORIOS-DIAGRAM-005
    struct Arc final {
        /// Endpoint.
        /// @satisfies VICTORIOS-DIAGRAM-005
        unsigned neighbour {};
        /// Next entry or zero.
        /// @satisfies VICTORIOS-DIAGRAM-005
        unsigned next {};
    };
    /// Registered vertices.
    /// @satisfies VICTORIOS-DIAGRAM-003
    bool present[capacity + 1U] {};
    /// Vertex count.
    /// @satisfies VICTORIOS-DIAGRAM-003
    unsigned size {};
    /// Edge count.
    /// @satisfies VICTORIOS-DIAGRAM-005
    unsigned used {};
    /// First edge per direction and vertex.
    /// @satisfies VICTORIOS-DIAGRAM-005
    unsigned heads[2][capacity + 1U] {};
    /// Forward and reverse lists.
    /// @satisfies VICTORIOS-DIAGRAM-005
    Arc arcs[2][edgeLimit + 1U] {};
    /// Grid positions.
    /// @satisfies VICTORIOS-DIAGRAM-008
    Position positions[capacity + 1U] {};
};
}
