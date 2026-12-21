/**
 * @file src/platform/linux/input/inputtino_gamepad.cpp
 * @brief Definitions for inputtino gamepad input handling.
 */

// standard includes
#include <algorithm>
#include <array>
#include <cstdint>
#include <format>
#include <iterator>
#include <limits>
#include <memory>
#include <mutex>
#include <string>
#include <variant>
#include <vector>

// lib includes
#include <inputtino/input.hpp>

// local includes
#include "inputtino_common.h"
#include "inputtino_gamepad.h"
#include "src/config.h"
#include "src/logging.h"
#include "src/platform/common.h"
#include "src/utility.h"

using namespace std::literals;

namespace platf::gamepad {
  namespace {
    /**
     * @brief Look up a connected gamepad while guarding the slot bounds.
     *
     * @param raw Global input backend that owns the gamepad slots.
     * @param nr Global gamepad slot index.
     * @return Shared gamepad state, or nullptr when the slot is empty or invalid.
     */
    std::shared_ptr<joypad_state> get(input_raw_t *raw, int nr) {
      if (!raw || nr < 0 || nr >= static_cast<int>(raw->gamepads.size())) {
        return nullptr;
      }
      return raw->gamepads[nr];
    }

    /**
     * @brief Create a virtual Xbox One controller.
     *
     * @return Created controller result.
     */
    auto create_xbox_one() {
      return inputtino::XboxOneJoypad::create({
        .name = "Sunshine X-Box One (virtual) pad",
        // https://github.com/torvalds/linux/blob/master/drivers/input/joystick/xpad.c#L147
        .vendor_id = 0x045E,
        .product_id = 0x02EA,
        .version = 0x0408,
      });
    }

    /**
     * @brief Create a virtual Switch Pro controller.
     *
     * @return Created controller result.
     */
    auto create_switch() {
      return inputtino::SwitchJoypad::create({
        .name = "Sunshine Nintendo (virtual) pad",
        // https://github.com/torvalds/linux/blob/master/drivers/hid/hid-ids.h#L981
        .vendor_id = 0x057e,
        .product_id = 0x2009,
        .version = 0x8111,
      });
    }

    /**
     * @brief Create a virtual DualSense controller with a stable per-slot MAC address.
     *
     * @param globalIndex Global gamepad slot index, or a negative value for probing.
     * @return Created controller result.
     */
    auto create_ds5(int globalIndex) {
      std::string device_mac;
      if (globalIndex >= 0 && globalIndex <= 255) {
        // A stable virtual device MAC keeps controller identity consistent across sessions.
        device_mac = std::format("02:00:00:00:00:{:02x}", globalIndex);
      }

      return inputtino::PS5Joypad::create({
        .name = "Sunshine PS5 (virtual) pad",
        .vendor_id = 0x054C,
        .product_id = 0x0CE6,
        .version = 0x8111,
        .device_phys = device_mac,
        .device_uniq = device_mac,
      });
    }

    /**
     * @brief Select the virtual controller profile for a client controller.
     *
     * @param id Controller identifiers used for logging.
     * @param metadata Controller metadata reported by the client.
     * @return Selected virtual controller profile.
     */
    ControllerType select_controller_type(const gamepad_id_t &id, const gamepad_arrival_t &metadata) {
      const bool model_is_playstation = metadata.model == gamepad_model_t::dualshock4 || metadata.model == gamepad_model_t::dualsense;
      const bool model_is_xbox = metadata.model == gamepad_model_t::xbox_360 || metadata.model == gamepad_model_t::xbox_one || metadata.model == gamepad_model_t::xbox_series;

      if (config::input.gamepad == "xone"sv) {
        BOOST_LOG(info) << "Gamepad " << id.globalIndex << " will be Xbox One controller (manual selection)"sv;
        return XboxOneWired;
      }
      if (config::input.gamepad == "ds5"sv) {
        BOOST_LOG(info) << "Gamepad " << id.globalIndex << " will be DualSense 5 controller (manual selection)"sv;
        return DualSenseWired;
      }
      if (config::input.gamepad == "switch"sv) {
        BOOST_LOG(info) << "Gamepad " << id.globalIndex << " will be Nintendo Pro controller (manual selection)"sv;
        return SwitchProWired;
      }
      if (model_is_playstation) {
        BOOST_LOG(info) << "Gamepad " << id.globalIndex << " will be DualSense 5 controller (auto-selected by client-reported model)"sv;
        return DualSenseWired;
      }
      if (metadata.model == gamepad_model_t::switch_pro) {
        BOOST_LOG(info) << "Gamepad " << id.globalIndex << " will be Nintendo Pro controller (auto-selected by client-reported model)"sv;
        return SwitchProWired;
      }
      if (model_is_xbox) {
        BOOST_LOG(info) << "Gamepad " << id.globalIndex << " will be Xbox One controller (auto-selected by client-reported model)"sv;
        return XboxOneWired;
      }
      if (metadata.type == LI_CTYPE_XBOX) {
        BOOST_LOG(info) << "Gamepad " << id.globalIndex << " will be Xbox One controller (auto-selected by client-reported type)"sv;
        return XboxOneWired;
      }
      if (metadata.type == LI_CTYPE_PS) {
        BOOST_LOG(info) << "Gamepad " << id.globalIndex << " will be DualSense 5 controller (auto-selected by client-reported type)"sv;
        return DualSenseWired;
      }
      if (metadata.type == LI_CTYPE_NINTENDO) {
        BOOST_LOG(info) << "Gamepad " << id.globalIndex << " will be Nintendo Pro controller (auto-selected by client-reported type)"sv;
        return SwitchProWired;
      }
      if (config::input.motion_as_ds4 && (metadata.capabilities & (LI_CCAP_ACCEL | LI_CCAP_GYRO))) {
        BOOST_LOG(info) << "Gamepad " << id.globalIndex << " will be DualSense 5 controller (auto-selected by motion sensor presence)"sv;
        return DualSenseWired;
      }
      if (config::input.touchpad_as_ds4 && (metadata.capabilities & LI_CCAP_TOUCHPAD)) {
        BOOST_LOG(info) << "Gamepad " << id.globalIndex << " will be DualSense 5 controller (auto-selected by touchpad presence)"sv;
        return DualSenseWired;
      }
      BOOST_LOG(info) << "Gamepad " << id.globalIndex << " will be Xbox One controller (default)"sv;
      return XboxOneWired;
    }

    /**
     * @brief Warn when the client controller has features the selected profile cannot emulate.
     *
     * @param id Controller identifiers used for logging.
     * @param metadata Controller metadata reported by the client.
     * @param selected Selected virtual controller profile.
     */
    void warn_unsupported_features(const gamepad_id_t &id, const gamepad_arrival_t &metadata, ControllerType selected) {
      if (selected == XboxOneWired || selected == SwitchProWired) {
        if (metadata.capabilities & (LI_CCAP_ACCEL | LI_CCAP_GYRO)) {
          BOOST_LOG(warning) << "Gamepad " << id.globalIndex << " has motion sensors, but they are not usable when emulating a joypad different from DS5"sv;
        }
        if (metadata.capabilities & LI_CCAP_TOUCHPAD) {
          BOOST_LOG(warning) << "Gamepad " << id.globalIndex << " has a touchpad, but it is not usable when emulating a joypad different from DS5"sv;
        }
        if (metadata.capabilities & LI_CCAP_RGB_LED) {
          BOOST_LOG(warning) << "Gamepad " << id.globalIndex << " has an RGB LED, but it is not usable when emulating a joypad different from DS5"sv;
        }
      } else if (selected == DualSenseWired) {
        if (!(metadata.capabilities & (LI_CCAP_ACCEL | LI_CCAP_GYRO))) {
          BOOST_LOG(warning) << "Gamepad " << id.globalIndex << " is emulating a DualSense 5 controller, but the client gamepad doesn't have motion sensors active"sv;
        }
        if (!(metadata.capabilities & LI_CCAP_TOUCHPAD)) {
          BOOST_LOG(warning) << "Gamepad " << id.globalIndex << " is emulating a DualSense 5 controller, but the client gamepad doesn't have a touchpad"sv;
        }
      }
    }
  }  // namespace

  int alloc(input_raw_t *raw, const gamepad_id_t &id, const gamepad_arrival_t &metadata, feedback_queue_t feedback_queue) {
    if (!raw || id.globalIndex < 0 || id.globalIndex >= static_cast<int>(raw->gamepads.size())) {
      BOOST_LOG(warning) << "Invalid gamepad slot [" << id.globalIndex << ']';
      return -1;
    }

    // Tear down a stale device before reusing the slot.
    free(raw, id.globalIndex);

    const auto selected = select_controller_type(id, metadata);
    warn_unsupported_features(id, metadata, selected);

    auto gamepad = std::make_shared<joypad_state>();
    gamepad->feedback_queue = feedback_queue;
    gamepad->client_relative_index = id.clientRelativeIndex;

    auto on_rumble_fn = [weak = std::weak_ptr<joypad_state> {gamepad}](int low_freq, int high_freq) {
      const auto state = weak.lock();
      if (!state) {
        return;
      }

      std::lock_guard lock {state->feedback_mutex};
      const auto low = static_cast<std::uint16_t>(std::clamp<int>(low_freq, 0, std::numeric_limits<std::uint16_t>::max()));
      const auto high = static_cast<std::uint16_t>(std::clamp<int>(high_freq, 0, std::numeric_limits<std::uint16_t>::max()));

      // Don't resend duplicate rumble data
      if (state->has_last_rumble && state->last_rumble.type == gamepad_feedback_e::rumble && state->last_rumble.data.rumble.lowfreq == low && state->last_rumble.data.rumble.highfreq == high) {
        return;
      }

      auto msg = gamepad_feedback_msg_t::make_rumble(state->client_relative_index, low, high);
      if (state->feedback_queue) {
        state->feedback_queue->raise(msg);
      }
      state->last_rumble = msg;
      state->has_last_rumble = true;
    };

    switch (selected) {
      case XboxOneWired:
        {
          auto x_one = create_xbox_one();
          if (!x_one) {
            BOOST_LOG(warning) << "Unable to create virtual Xbox One controller: " << x_one.getErrorMessage();
            return -1;
          }
          (*x_one).set_on_rumble(on_rumble_fn);
          gamepad->joypad = std::make_unique<joypads_t>(std::move(*x_one));
          raw->gamepads[id.globalIndex] = std::move(gamepad);
          return 0;
        }
      case SwitchProWired:
        {
          auto switch_pro = create_switch();
          if (!switch_pro) {
            BOOST_LOG(warning) << "Unable to create virtual Switch Pro controller: " << switch_pro.getErrorMessage();
            return -1;
          }
          (*switch_pro).set_on_rumble(on_rumble_fn);
          gamepad->joypad = std::make_unique<joypads_t>(std::move(*switch_pro));
          raw->gamepads[id.globalIndex] = std::move(gamepad);
          return 0;
        }
      case DualSenseWired:
        {
          auto ds5 = create_ds5(id.globalIndex);
          if (!ds5) {
            BOOST_LOG(warning) << "Unable to create virtual DualSense 5 controller: " << ds5.getErrorMessage();
            return -1;
          }

          (*ds5).set_on_rumble(on_rumble_fn);
          (*ds5).set_on_led([weak = std::weak_ptr<joypad_state> {gamepad}](int r, int g, int b) {
            const auto state = weak.lock();
            if (!state) {
              return;
            }

            std::lock_guard lock {state->feedback_mutex};
            const auto red = static_cast<std::uint8_t>(std::clamp(r, 0, 255));
            const auto green = static_cast<std::uint8_t>(std::clamp(g, 0, 255));
            const auto blue = static_cast<std::uint8_t>(std::clamp(b, 0, 255));

            // Don't resend duplicate LED data
            if (state->has_last_rgb_led && state->last_rgb_led.type == gamepad_feedback_e::set_rgb_led && state->last_rgb_led.data.rgb_led.r == red && state->last_rgb_led.data.rgb_led.g == green && state->last_rgb_led.data.rgb_led.b == blue) {
              return;
            }

            auto msg = gamepad_feedback_msg_t::make_rgb_led(state->client_relative_index, red, green, blue);
            if (state->feedback_queue) {
              state->feedback_queue->raise(msg);
            }
            state->last_rgb_led = msg;
            state->has_last_rgb_led = true;
          });

          (*ds5).set_on_trigger_effect([weak = std::weak_ptr<joypad_state> {gamepad}](const inputtino::PS5Joypad::TriggerEffect &trigger_effect) {
            const auto state = weak.lock();
            if (!state) {
              return;
            }

            std::lock_guard lock {state->feedback_mutex};
            if (state->feedback_queue) {
              state->feedback_queue->raise(gamepad_feedback_msg_t::make_adaptive_triggers(state->client_relative_index, trigger_effect.event_flags, trigger_effect.type_left, trigger_effect.type_right, trigger_effect.left, trigger_effect.right));
            }
          });

          // Activate the motion sensors
          if (feedback_queue) {
            feedback_queue->raise(gamepad_feedback_msg_t::make_motion_event_state(id.clientRelativeIndex, LI_MOTION_TYPE_ACCEL, 100));
            feedback_queue->raise(gamepad_feedback_msg_t::make_motion_event_state(id.clientRelativeIndex, LI_MOTION_TYPE_GYRO, 100));
          }

          gamepad->joypad = std::make_unique<joypads_t>(std::move(*ds5));
          raw->gamepads[id.globalIndex] = std::move(gamepad);
          return 0;
        }
    }
    return -1;
  }

  int rebind(input_raw_t *raw, const gamepad_id_t &id, feedback_queue_t feedback_queue) {
    const auto gamepad = get(raw, id.globalIndex);
    if (!gamepad || !gamepad->joypad) {
      return -1;
    }

    std::lock_guard lock {gamepad->feedback_mutex};
    gamepad->feedback_queue = std::move(feedback_queue);
    gamepad->client_relative_index = id.clientRelativeIndex;
    gamepad->has_last_rumble = false;
    gamepad->has_last_rgb_led = false;

    if (std::holds_alternative<inputtino::PS5Joypad>(*gamepad->joypad)) {
      auto &ds5 = std::get<inputtino::PS5Joypad>(*gamepad->joypad);
      for (std::size_t slot = 0; slot < gamepad->touch_ids.size(); ++slot) {
        if (gamepad->touch_ids[slot].has_value()) {
          ds5.release_finger(static_cast<int>(slot));
          gamepad->touch_ids[slot].reset();
        }
      }

      if (gamepad->feedback_queue) {
        gamepad->feedback_queue->raise(gamepad_feedback_msg_t::make_motion_event_state(id.clientRelativeIndex, LI_MOTION_TYPE_ACCEL, 100));
        gamepad->feedback_queue->raise(gamepad_feedback_msg_t::make_motion_event_state(id.clientRelativeIndex, LI_MOTION_TYPE_GYRO, 100));
      }
    }

    return 0;
  }

  void free(input_raw_t *raw, int nr) {
    if (!raw || nr < 0 || nr >= static_cast<int>(raw->gamepads.size())) {
      return;
    }

    // Destroying the device stops its background threads while the state is still alive.
    if (raw->gamepads[nr]) {
      raw->gamepads[nr]->joypad.reset();
    }
    raw->gamepads[nr].reset();
  }

  void update(input_raw_t *raw, int nr, const gamepad_state_t &gamepad_state) {
    const auto gamepad = get(raw, nr);
    if (!gamepad || !gamepad->joypad) {
      return;
    }

    std::visit([&gamepad_state](auto &pad) {
      pad.set_pressed_buttons(gamepad_state.buttonFlags);
      pad.set_stick(inputtino::Joypad::LS, gamepad_state.lsX, gamepad_state.lsY);
      pad.set_stick(inputtino::Joypad::RS, gamepad_state.rsX, gamepad_state.rsY);
      pad.set_triggers(gamepad_state.lt, gamepad_state.rt);
    },
               *gamepad->joypad);
  }

  void touch(input_raw_t *raw, const gamepad_touch_t &touch) {
    const auto gamepad = get(raw, touch.id.globalIndex);
    if (!gamepad || !gamepad->joypad || !std::holds_alternative<inputtino::PS5Joypad>(*gamepad->joypad)) {
      return;
    }

    auto &ds5 = std::get<inputtino::PS5Joypad>(*gamepad->joypad);
    auto &ids = gamepad->touch_ids;

    auto release_slot = [&ds5, &ids](std::size_t slot) {
      ds5.release_finger(static_cast<int>(slot));
      ids[slot].reset();
    };

    if (touch.eventType == LI_TOUCH_EVENT_CANCEL_ALL) {
      for (std::size_t slot = 0; slot < ids.size(); ++slot) {
        if (ids[slot].has_value()) {
          release_slot(slot);
        }
      }
      return;
    }

    auto slot_match = std::ranges::find(ids, touch.pointerId);
    if (touch.eventType == LI_TOUCH_EVENT_UP || touch.eventType == LI_TOUCH_EVENT_CANCEL) {
      if (slot_match != ids.end()) {
        release_slot(static_cast<std::size_t>(std::distance(ids.begin(), slot_match)));
      }
      return;
    }

    if (touch.pressure <= 0.5F) {
      if (slot_match != ids.end()) {
        release_slot(static_cast<std::size_t>(std::distance(ids.begin(), slot_match)));
      }
      return;
    }

    if (slot_match == ids.end()) {
      slot_match = std::ranges::find_if(ids, [](const auto &id) {
        return !id.has_value();
      });
      if (slot_match == ids.end()) {
        BOOST_LOG(warning) << "No free PS5 touchpad slot for pointer " << touch.pointerId;
        return;
      }
      *slot_match = touch.pointerId;
    }

    const auto slot = static_cast<std::size_t>(std::distance(ids.begin(), slot_match));
    const auto x = static_cast<std::uint16_t>(std::lround(std::clamp(touch.x, 0.0F, 1.0F) * static_cast<float>(inputtino::PS5Joypad::touchpad_width)));
    const auto y = static_cast<std::uint16_t>(std::lround(std::clamp(touch.y, 0.0F, 1.0F) * static_cast<float>(inputtino::PS5Joypad::touchpad_height)));
    ds5.place_finger(static_cast<int>(slot), x, y);
  }

  void motion(input_raw_t *raw, const gamepad_motion_t &motion) {
    const auto gamepad = get(raw, motion.id.globalIndex);
    if (!gamepad || !gamepad->joypad || !std::holds_alternative<inputtino::PS5Joypad>(*gamepad->joypad)) {
      return;
    }

    auto &ds5 = std::get<inputtino::PS5Joypad>(*gamepad->joypad);
    switch (motion.motionType) {
      case LI_MOTION_TYPE_ACCEL:
        ds5.set_motion(inputtino::PS5Joypad::ACCELERATION, motion.x, motion.y, motion.z);
        break;
      case LI_MOTION_TYPE_GYRO:
        ds5.set_motion(inputtino::PS5Joypad::GYROSCOPE, deg2rad(motion.x), deg2rad(motion.y), deg2rad(motion.z));
        break;
      default:
        break;
    }
  }

  void battery(input_raw_t *raw, const gamepad_battery_t &battery) {
    const auto gamepad = get(raw, battery.id.globalIndex);
    if (!gamepad || !gamepad->joypad || !std::holds_alternative<inputtino::PS5Joypad>(*gamepad->joypad)) {
      return;
    }

    inputtino::PS5Joypad::BATTERY_STATE state;
    switch (battery.state) {
      case LI_BATTERY_STATE_CHARGING:
        state = inputtino::PS5Joypad::BATTERY_CHARGHING;
        break;
      case LI_BATTERY_STATE_DISCHARGING:
      case LI_BATTERY_STATE_NOT_CHARGING:
        state = inputtino::PS5Joypad::BATTERY_DISCHARGING;
        break;
      case LI_BATTERY_STATE_FULL:
        state = inputtino::PS5Joypad::BATTERY_FULL;
        break;
      case LI_BATTERY_STATE_UNKNOWN:
      case LI_BATTERY_STATE_NOT_PRESENT:
      default:
        return;
    }

    if (battery.percentage != LI_BATTERY_PERCENTAGE_UNKNOWN) {
      const auto percentage = std::min<int>(battery.percentage, 100);
      std::get<inputtino::PS5Joypad>(*gamepad->joypad).set_battery(state, percentage);
    }
  }

  std::vector<supported_gamepad_t> &supported_gamepads(input_t *input) {
    static std::vector<supported_gamepad_t> gps;

    if (!input || !input->get()) {
      gps = {
        supported_gamepad_t {"auto", true, ""},
        supported_gamepad_t {"xone", false, ""},
        supported_gamepad_t {"ds5", false, ""},
        supported_gamepad_t {"switch", false, ""},
      };
      return gps;
    }

    auto ds5 = create_ds5(-1);  // Index -1 will result in a random MAC virtual device, which is fine for probing
    auto switch_pro = create_switch();
    auto x_one = create_xbox_one();

    gps = {
      supported_gamepad_t {"auto", true, ""},
      supported_gamepad_t {"xone", static_cast<bool>(x_one), x_one ? "" : x_one.getErrorMessage()},
      supported_gamepad_t {"ds5", static_cast<bool>(ds5), ds5 ? "" : ds5.getErrorMessage()},
      supported_gamepad_t {"switch", static_cast<bool>(switch_pro), switch_pro ? "" : switch_pro.getErrorMessage()},
    };

    for (auto &[name, is_enabled, reason_disabled] : gps) {
      if (!is_enabled) {
        BOOST_LOG(warning) << "Gamepad " << name << " is disabled due to " << reason_disabled;
      }
    }

    return gps;
  }
}  // namespace platf::gamepad
