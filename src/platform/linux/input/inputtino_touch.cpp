/**
 * @file src/platform/linux/input/inputtino_touch.cpp
 * @brief Definitions for inputtino touch input handling.
 */

// standard includes
#include <algorithm>
#include <cstdint>

// lib includes
#include <inputtino/input.hpp>

// local includes
#include "inputtino_common.h"
#include "inputtino_touch.h"
#include "src/config.h"
#include "src/logging.h"
#include "src/platform/common.h"
#include "src/utility.h"

using namespace std::literals;

namespace platf::touch {
  namespace {
    /**
     * @brief Convert a Moonlight rotation value into an inputtino orientation angle.
     *
     * @param rotation Rotation in degrees, or LI_ROT_UNKNOWN.
     * @return Orientation in the range -90 to 90 degrees.
     */
    int touch_orientation(std::uint16_t rotation) {
      if (rotation == LI_ROT_UNKNOWN) {
        return 0;
      }

      // Convert our 0..360 range to -90..90 relative to Y axis
      int adjusted_angle = static_cast<int>(rotation % 360);
      if (adjusted_angle > 90 && adjusted_angle < 270) {
        // Lower hemisphere
        adjusted_angle = 180 - adjusted_angle;
      }

      // Wrap the value if it's out of range
      if (adjusted_angle > 90) {
        adjusted_angle -= 360;
      } else if (adjusted_angle < -90) {
        adjusted_angle += 360;
      }
      return adjusted_angle;
    }
  }  // namespace

  void update(client_input_raw_t *raw, [[maybe_unused]] const touch_port_t &touch_port, const touch_input_t &touch) {
    if (!raw || !raw->touch) {
      return;
    }

    auto &touchscreen = *raw->touch;
    switch (touch.eventType) {
      case LI_TOUCH_EVENT_HOVER:
      case LI_TOUCH_EVENT_DOWN:
      case LI_TOUCH_EVENT_MOVE:
        {
          raw->active_touches.insert(touch.pointerId);
          touchscreen.place_finger(
            static_cast<int>(touch.pointerId),
            std::clamp(touch.x, 0.0F, 1.0F),
            std::clamp(touch.y, 0.0F, 1.0F),
            std::clamp(touch.pressureOrDistance, 0.0F, 1.0F),
            touch_orientation(touch.rotation)
          );
          break;
        }
      case LI_TOUCH_EVENT_CANCEL:
      case LI_TOUCH_EVENT_UP:
      case LI_TOUCH_EVENT_HOVER_LEAVE:
        {
          if (raw->active_touches.erase(touch.pointerId) > 0) {
            touchscreen.release_finger(static_cast<int>(touch.pointerId));
          }
          break;
        }
      case LI_TOUCH_EVENT_CANCEL_ALL:
        {
          for (const auto pointer_id : raw->active_touches) {
            touchscreen.release_finger(static_cast<int>(pointer_id));
          }
          raw->active_touches.clear();
          break;
        }
      case LI_TOUCH_EVENT_BUTTON_ONLY:
      default:
        break;
    }
  }
}  // namespace platf::touch
