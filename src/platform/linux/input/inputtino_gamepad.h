/**
 * @file src/platform/linux/input/inputtino_gamepad.h
 * @brief Declarations for inputtino gamepad input handling.
 */
#pragma once

// standard includes
#include <vector>

// local includes
#include "inputtino_common.h"
#include "src/platform/common.h"

namespace platf::gamepad {
  /**
   * @brief Virtual controller profiles produced by the inputtino backend.
   */
  enum ControllerType {
    XboxOneWired,  ///< Xbox One wired controller.
    DualSenseWired,  ///< DualSense wired controller.
    SwitchProWired  ///< Switch Pro wired controller.
  };

  /**
   * @brief Allocate a virtual gamepad for a client controller slot.
   *
   * @param raw Global input backend that owns the gamepad slots.
   * @param id Global and client-relative controller identifiers.
   * @param metadata Controller metadata reported by the client.
   * @param feedback_queue Queue used to deliver rumble and LED feedback to the client.
   * @return 0 on success, or -1 when the virtual device cannot be created.
   */
  int alloc(input_raw_t *raw, const gamepad_id_t &id, const gamepad_arrival_t &metadata, feedback_queue_t feedback_queue);

  /**
   * @brief Route an existing gamepad's feedback to a resumed client session.
   *
   * @param raw Global input backend that owns the gamepad slots.
   * @param id Global and client-relative controller identifiers.
   * @param feedback_queue Queue used to deliver feedback to the resumed client.
   * @return 0 when the gamepad exists and was rebound, otherwise -1.
   */
  int rebind(input_raw_t *raw, const gamepad_id_t &id, feedback_queue_t feedback_queue);

  /**
   * @brief Destroy a virtual gamepad in the given slot.
   *
   * @param raw Global input backend that owns the gamepad slots.
   * @param nr Global gamepad slot index.
   */
  void free(input_raw_t *raw, int nr);

  /**
   * @brief Apply a button, stick, and trigger state to a virtual gamepad.
   *
   * @param raw Global input backend that owns the gamepad slots.
   * @param nr Global gamepad slot index.
   * @param gamepad_state Current gamepad state reported by the client.
   */
  void update(input_raw_t *raw, int nr, const gamepad_state_t &gamepad_state);

  /**
   * @brief Apply a touchpad event to a virtual gamepad.
   *
   * @param raw Global input backend that owns the gamepad slots.
   * @param touch Gamepad touch event reported by the client.
   */
  void touch(input_raw_t *raw, const gamepad_touch_t &touch);

  /**
   * @brief Apply a motion sensor sample to a virtual gamepad.
   *
   * @param raw Global input backend that owns the gamepad slots.
   * @param motion Gamepad motion event reported by the client.
   */
  void motion(input_raw_t *raw, const gamepad_motion_t &motion);

  /**
   * @brief Apply a battery report to a virtual gamepad.
   *
   * @param raw Global input backend that owns the gamepad slots.
   * @param battery Gamepad battery event reported by the client.
   */
  void battery(input_raw_t *raw, const gamepad_battery_t &battery);

  /**
   * @brief Get the virtual gamepad profiles supported by inputtino.
   *
   * @param input Pointer to the platform input backend, or nullptr during configuration parsing.
   * @return Vector of supported gamepad options and availability metadata.
   */
  std::vector<supported_gamepad_t> &supported_gamepads(input_t *input);
}  // namespace platf::gamepad
