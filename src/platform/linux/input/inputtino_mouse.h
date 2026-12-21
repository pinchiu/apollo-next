/**
 * @file src/platform/linux/input/inputtino_mouse.h
 * @brief Declarations for inputtino mouse input handling.
 */
#pragma once

// standard includes
#include <optional>

// local includes
#include "inputtino_common.h"
#include "src/platform/common.h"

namespace platf::mouse {
  /**
   * @brief Move the virtual mouse by a relative delta.
   *
   * @param raw Global input backend that owns the virtual mouse.
   * @param deltaX Relative horizontal movement.
   * @param deltaY Relative vertical movement.
   */
  void move(input_raw_t *raw, int deltaX, int deltaY);

  /**
   * @brief Move the virtual mouse to an absolute position.
   *
   * @param raw Global input backend that owns the virtual mouse.
   * @param touch_port Bounds used to scale the absolute position.
   * @param x Horizontal absolute coordinate.
   * @param y Vertical absolute coordinate.
   */
  void move_abs(input_raw_t *raw, const touch_port_t &touch_port, float x, float y);

  /**
   * @brief Press or release a mouse button on the virtual mouse.
   *
   * @param raw Global input backend that owns the virtual mouse.
   * @param button Mouse button identifier.
   * @param release Whether this is a button release.
   */
  void button(input_raw_t *raw, int button, bool release);

  /**
   * @brief Apply vertical scrolling to the virtual mouse.
   *
   * @param raw Global input backend that owns the virtual mouse.
   * @param high_res_distance High-resolution scroll distance.
   */
  void scroll(input_raw_t *raw, int high_res_distance);

  /**
   * @brief Apply horizontal scrolling to the virtual mouse.
   *
   * @param raw Global input backend that owns the virtual mouse.
   * @param high_res_distance High-resolution scroll distance.
   */
  void hscroll(input_raw_t *raw, int high_res_distance);

  /**
   * @brief Query the host pointer location for input tests.
   *
   * @param raw Global input backend that owns the virtual mouse.
   * @return Screen coordinates of the pointer, or std::nullopt when unavailable.
   */
  std::optional<util::point_t> get_location(input_raw_t *raw);
}  // namespace platf::mouse
