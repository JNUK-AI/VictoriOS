#include <diagram/Geometry.hpp>
/// Portable diagram primitives.
namespace diagram {
/// @brief Test the point without subtracting potentially extreme coordinates.
unsigned pick(const Box* boxes, unsigned count, int x, int y) noexcept
{
    if (boxes == nullptr) {
        return 0U;
    }
    while (count > 0U) {
        --count;
        const Box& box { boxes[count] };
        if ((box.id != 0U) && (x >= box.left) && (x < box.right) && (y >= box.top) && (y < box.bottom)) {
            return box.id;
        }
    }
    return 0U;
}
}
