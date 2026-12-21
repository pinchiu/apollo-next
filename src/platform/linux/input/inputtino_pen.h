/**
 * @file src/platform/linux/input/inputtino_pen.h
 * @brief Declarations for inputtino pen input handling.
 */
#pragma once

// local includes
#include "inputtino_common.h"
#include "src/platform/common.h"

namespace platf::pen {
  /**
   * @brief Apply a pen event to a client's virtual pen tablet.
   *
   * @param raw Per-client input context that owns the virtual pen tablet.
   * @param touch_port Touch coordinate bounds for the streamed display.
   * @param pen Pen event reported by the client.
   */
  void update(client_input_raw_t *raw, const touch_port_t &touch_port, const pen_input_t &pen);
}  // namespace platf::pen
