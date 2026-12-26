#ifndef VICTORIOS_SYS_INPUT_H
#define VICTORIOS_SYS_INPUT_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/// @brief Event type indicating an event-frame synchronisation marker.
/// @satisfies VICTORIOS-CORE-003-04
#define EV_SYN 0x00U

/// @brief Event type indicating a key or pointer button state transition.
/// @satisfies VICTORIOS-CORE-003-04
#define EV_KEY 0x01U

/// @brief Event type indicating a relative pointer axis or wheel delta.
/// @satisfies VICTORIOS-CORE-003-04
#define EV_REL 0x02U

/// @brief Value indicating a key or pointer button release.
/// @satisfies VICTORIOS-CORE-003-04
#define KEY_RELEASE 0

/// @brief Value indicating a key or pointer button press.
/// @satisfies VICTORIOS-CORE-003-04
#define KEY_PRESS 1

/// @brief Primary pointer button code.
/// @satisfies VICTORIOS-CORE-003-04
#define BTN_LEFT 0x110U

/// @brief Secondary pointer button code.
/// @satisfies VICTORIOS-CORE-003-04
#define BTN_RIGHT 0x111U

/// @brief Middle pointer button code.
/// @satisfies VICTORIOS-CORE-003-04
#define BTN_MIDDLE 0x112U

/// @brief Relative horizontal pointer axis identifier.
/// @satisfies VICTORIOS-CORE-003-04
#define REL_X 0x00U

/// @brief Relative vertical pointer axis identifier.
/// @satisfies VICTORIOS-CORE-003-04
#define REL_Y 0x01U

/// @brief Relative scroll-wheel axis identifier.
/// @satisfies VICTORIOS-CORE-003-04
#define REL_WHEEL 0x08U

/// @brief Fixed `16 B` raw keyboard and mouse event read from `/dev/input0`.
/// @satisfies VICTORIOS-CORE-003-04
struct input_event {
    /// @brief Monotonic tick timestamp recorded at event capture.
    uint64_t timestamp_ticks;
    /// @brief Event category (`EV_SYN`, `EV_KEY`, or `EV_REL`).
    uint16_t type;
    /// @brief Set 1 key code, button code, or relative axis identifier.
    uint16_t code;
    /// @brief Key state (`KEY_RELEASE`/`KEY_PRESS`) or signed relative delta.
    int32_t value;
};

#ifdef __cplusplus
}
#endif

#endif
