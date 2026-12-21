/**
 * @file src/platform/linux/input/inputtino_pen.cpp
 * @brief Definitions for inputtino pen input handling.
 */

// standard includes
#include <algorithm>
#include <cmath>
#include <numbers>

// lib includes
#include <inputtino/input.hpp>

// local includes
#include "inputtino_common.h"
#include "inputtino_pen.h"
#include "src/config.h"
#include "src/logging.h"
#include "src/platform/common.h"
#include "src/utility.h"

using namespace std::literals;

namespace platf::pen {
  void update(client_input_raw_t *raw, [[maybe_unused]] const touch_port_t &touch_port, const pen_input_t &pen) {
    if (!raw || !raw->pen) {
      return;
    }

    auto &pen_tablet = *raw->pen;
    const auto buttons = pen.eventType == LI_TOUCH_EVENT_CANCEL_ALL ? 0 : pen.penButtons;

    // First set the buttons
    pen_tablet.set_btn(inputtino::PenTablet::PRIMARY, (buttons & LI_PEN_BUTTON_PRIMARY) != 0);
    pen_tablet.set_btn(inputtino::PenTablet::SECONDARY, (buttons & LI_PEN_BUTTON_SECONDARY) != 0);
    pen_tablet.set_btn(inputtino::PenTablet::TERTIARY, (buttons & LI_PEN_BUTTON_TERTIARY) != 0);

    // Set the tool
    inputtino::PenTablet::TOOL_TYPE tool;
    switch (pen.toolType) {
      case LI_TOOL_TYPE_PEN:
        tool = inputtino::PenTablet::PEN;
        break;
      case LI_TOOL_TYPE_ERASER:
        tool = inputtino::PenTablet::ERASER;
        break;
      default:
        tool = inputtino::PenTablet::SAME_AS_BEFORE;
        break;
    }

    // Normalize rotation value to 0-359 degree range
    auto rotation = pen.rotation;
    if (rotation != LI_ROT_UNKNOWN) {
      rotation %= 360;
    }

    // Here we receive:
    //  - Rotation: degrees from vertical in Y dimension (parallel to screen, 0..360)
    //  - Tilt: degrees from vertical in Z dimension (perpendicular to screen, 0..90)
    float tilt_x = 0;
    float tilt_y = 0;
    // Convert polar coordinates into Y tilt angles
    if (pen.tilt != LI_TILT_UNKNOWN && rotation != LI_ROT_UNKNOWN) {
      auto rotation_rads = deg2rad(static_cast<float>(rotation));
      auto tilt_rads = deg2rad(static_cast<float>(pen.tilt));
      auto r = std::sin(tilt_rads);
      auto z = std::cos(tilt_rads);

      tilt_x = std::atan2(std::sin(-rotation_rads) * r, z) * 180.0F / std::numbers::pi_v<float>;
      tilt_y = std::atan2(std::cos(-rotation_rads) * r, z) * 180.0F / std::numbers::pi_v<float>;
    }

    const bool is_touching = pen.eventType == LI_TOUCH_EVENT_DOWN || pen.eventType == LI_TOUCH_EVENT_MOVE;
    const auto pressure_or_distance = std::clamp(pen.pressureOrDistance, 0.0F, 1.0F);

    pen_tablet.place_tool(
      tool,
      std::clamp(pen.x, 0.0F, 1.0F),
      std::clamp(pen.y, 0.0F, 1.0F),
      is_touching ? pressure_or_distance : -1.0F,
      is_touching ? -1.0F : pressure_or_distance,
      tilt_x,
      tilt_y
    );
  }
}  // namespace platf::pen
