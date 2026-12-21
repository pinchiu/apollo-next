/**
 * @file src/platform/linux/input/inputtino_common.h
 * @brief Declarations for inputtino common input handling.
 */
#pragma once

// standard includes
#include <array>
#include <cmath>
#include <cstdint>
#include <memory>
#include <mutex>
#include <numbers>
#include <optional>
#include <unordered_set>
#include <variant>
#include <vector>

// lib includes
#include <inputtino/input.hpp>

// local includes
#include "src/config.h"
#include "src/logging.h"
#include "src/platform/common.h"
#include "src/utility.h"

using namespace std::literals;

namespace platf {
  /**
   * @brief Virtual gamepad device variants supported by inputtino.
   */
  using joypads_t = std::variant<inputtino::XboxOneJoypad, inputtino::SwitchJoypad, inputtino::PS5Joypad>;

  /**
   * @brief State and client feedback routing for one virtual gamepad.
   */
  struct joypad_state {
    /**
     * @brief Destroy the virtual gamepad before its feedback state.
     */
    ~joypad_state() {
      joypad.reset();
    }

    std::unique_ptr<joypads_t> joypad;  ///< Active virtual gamepad device.
    std::mutex feedback_mutex;  ///< Synchronizes feedback routing with device callbacks.
    feedback_queue_t feedback_queue;  ///< Feedback queue for the attached client.
    std::uint8_t client_relative_index {0};  ///< Client-relative controller index reported in feedback messages.
    gamepad_feedback_msg_t last_rumble {};  ///< Most recent rumble feedback sent to the client.
    gamepad_feedback_msg_t last_rgb_led {};  ///< Most recent RGB LED feedback sent to the client.
    bool has_last_rumble {false};  ///< Whether last_rumble contains a valid sample.
    bool has_last_rgb_led {false};  ///< Whether last_rgb_led contains a valid sample.
    std::array<std::optional<std::uint32_t>, 2> touch_ids {};  ///< Client pointer IDs assigned to PS5 touchpad slots.
  };

  /**
   * @brief Global virtual input devices shared by all clients.
   */
  struct input_raw_t {
    /**
     * @brief Create the shared virtual mouse and keyboard devices.
     */
    input_raw_t():
        mouse(inputtino::Mouse::create({
          .name = "Mouse passthrough",
          .vendor_id = 0xBEEF,
          .product_id = 0xDEAD,
          .version = 0x111,
        })),
        keyboard(inputtino::Keyboard::create({
          .name = "Keyboard passthrough",
          .vendor_id = 0xBEEF,
          .product_id = 0xDEAD,
          .version = 0x111,
        })),
        gamepads(MAX_GAMEPADS) {
      if (!mouse) {
        BOOST_LOG(warning) << "Unable to create virtual mouse: " << mouse.getErrorMessage();
      }
      if (!keyboard) {
        BOOST_LOG(warning) << "Unable to create virtual keyboard: " << keyboard.getErrorMessage();
      }
    }

    /**
     * @brief Destroy the shared virtual devices and gamepads.
     */
    ~input_raw_t() {
      for (auto &gamepad : gamepads) {
        if (gamepad) {
          gamepad->joypad.reset();
        }
      }
    }

    // All devices are wrapped in Result because it might be that we aren't able to create them (ex: udev permission denied)
    inputtino::Result<inputtino::Mouse> mouse;  ///< Shared relative and absolute virtual mouse.
    inputtino::Result<inputtino::Keyboard> keyboard;  ///< Shared virtual keyboard.

    /**
     * A list of gamepads that are currently connected.
     * The pointer is shared because that state will be shared with background threads that deal with rumble and LED
     */
    std::vector<std::shared_ptr<joypad_state>> gamepads;  ///< Virtual gamepad slots indexed by global gamepad ID.
  };

  /**
   * @brief Per-client virtual touchscreen and pen tablet devices.
   */
  struct client_input_raw_t: public client_input_t {
    /**
     * @brief Create the per-client touch and pen devices.
     *
     * @param input Global input backend that owns the shared devices.
     */
    explicit client_input_raw_t(input_t &input):
        global {static_cast<input_raw_t *>(input.get())},
        touch(inputtino::TouchScreen::create({
          .name = "Touch passthrough",
          .vendor_id = 0xBEEF,
          .product_id = 0xDEAD,
          .version = 0x111,
        })),
        pen(inputtino::PenTablet::create({
          .name = "Pen passthrough",
          .vendor_id = 0xBEEF,
          .product_id = 0xDEAD,
          .version = 0x111,
        })) {
      if (!touch) {
        BOOST_LOG(warning) << "Unable to create virtual touch screen: " << touch.getErrorMessage();
      }
      if (!pen) {
        BOOST_LOG(warning) << "Unable to create virtual pen tablet: " << pen.getErrorMessage();
      }
    }

    input_raw_t *global;  ///< Global input backend shared by all clients.

    // Device state and handles for pen and touch input must be stored in the per-client
    // input context, because each connected client may be sending their own independent
    // pen/touch events. To maintain separation, we expose separate pen and touch devices
    // for each client.
    inputtino::Result<inputtino::TouchScreen> touch;  ///< Virtual touchscreen for this client.
    inputtino::Result<inputtino::PenTablet> pen;  ///< Virtual pen tablet for this client.
    std::unordered_set<std::uint32_t> active_touches;  ///< Pointer IDs of currently active touch contacts.
  };

  /**
   * @brief Convert degrees to radians.
   *
   * @param degree Angle in degrees.
   * @return Angle in radians.
   */
  inline float deg2rad(float degree) {
    return degree * (std::numbers::pi_v<float> / 180.0F);
  }
}  // namespace platf
