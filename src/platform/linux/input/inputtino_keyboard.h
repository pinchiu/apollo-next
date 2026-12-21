/**
 * @file src/platform/linux/input/inputtino_keyboard.h
 * @brief Declarations for inputtino keyboard input handling.
 */
#pragma once

// standard includes
#include <cstdint>

// local includes
#include "inputtino_common.h"

namespace platf::keyboard {
  /**
   * @brief Press or release a key on the virtual keyboard.
   *
   * @param raw Global input backend that owns the virtual keyboard.
   * @param modcode Portable key code to update.
   * @param release Whether this is a key release.
   * @param flags Keyboard event flags reported by the client.
   * @param extended Whether the client identified an extended key.
   */
  void update(input_raw_t *raw, uint16_t modcode, bool release, uint8_t flags, bool extended);

  /**
   * @brief Type UTF-8 text through the virtual keyboard.
   *
   * @param raw Global input backend that owns the virtual keyboard.
   * @param utf8 UTF-8 text to type.
   * @param size Number of bytes in the text buffer.
   */
  void unicode(input_raw_t *raw, const char *utf8, int size);
}  // namespace platf::keyboard
