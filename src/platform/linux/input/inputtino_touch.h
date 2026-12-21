/**
 * @file src/platform/linux/input/inputtino_touch.h
 * @brief Declarations for inputtino touch input handling.
 */
#pragma once

// local includes
#include "inputtino_common.h"
#include "src/platform/common.h"

namespace platf::touch {
  /**
   * @brief Apply a touch event to a client's virtual touchscreen.
   *
   * @param raw Per-client input context that owns the virtual touchscreen.
   * @param touch_port Touch coordinate bounds for the streamed display.
   * @param touch Touch event reported by the client.
   */
  void update(client_input_raw_t *raw, const touch_port_t &touch_port, const touch_input_t &touch);
}  // namespace platf::touch
