/**
 * @file tests/unit/test_input.cpp
 * @brief Tests for input packet batching, retained stream input, and virtual gamepad lifecycle behavior.
 */

// test includes
#include "../tests_common.h"

// standard includes
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <future>
#include <limits>
#include <memory>
#include <string>
#include <thread>
#include <utility>
#include <vector>

// lib includes
extern "C" {
#include <moonlight-common-c/src/Input.h>
}

// local includes
#include "src/config.h"
#include "src/input.h"
#include "src/utility.h"
#include "src/video.h"
#ifdef SUNSHINE_BUILD_WAYLAND
  #include "src/platform/linux/display_geometry.h"
  #include "src/platform/linux/wayland.h"
#endif

namespace {
  /**
   * @brief Protocol metadata for a fixed-size input packet.
   */
  struct input_packet_spec_t {
    std::uint32_t magic;  ///< Packet type identifier.
    std::size_t size;  ///< Complete fixed packet size.
  };

  /**
   * @brief Create raw input bytes with a caller-selected header and buffer size.
   *
   * @param magic Packet type identifier.
   * @param declared_size Packet size declared after the size field.
   * @param actual_size Number of bytes available in the packet buffer.
   * @return Raw packet bytes.
   */
  std::vector<std::uint8_t> make_input_packet(std::uint32_t magic, std::uint32_t declared_size, std::size_t actual_size) {
    std::vector<std::uint8_t> packet(actual_size);
    const NV_INPUT_HEADER header {
      util::endian::big(declared_size),
      util::endian::little(magic),
    };
    if (!packet.empty()) {
      std::memcpy(packet.data(), &header, std::min(packet.size(), sizeof(header)));
    }
    return packet;
  }

  /**
   * @brief Queue one fixed-size client packet without running the input worker.
   *
   * @tparam Packet Moonlight packet type.
   * @param stream_input Stream receiving the packet.
   * @param packet Packet payload to serialize.
   * @param magic Protocol packet type identifier.
   * @param source Optional mailbox identifying the sending transport.
   */
  template<class Packet>
  void queue_input_packet(const std::shared_ptr<input::input_t> &stream_input, Packet packet, std::uint32_t magic, const safe::mail_t &source = {}) {
    packet.header.size = util::endian::big<std::uint32_t>(sizeof(packet) - sizeof(packet.header.size));
    packet.header.magic = util::endian::little(magic);
    std::vector<std::uint8_t> bytes(sizeof(packet));
    std::memcpy(bytes.data(), &packet, sizeof(packet));
    input::passthrough(stream_input, std::move(bytes), source);
  }

  /**
   * @brief Verify batching a repeated packet around a potentially different packet.
   *
   * @tparam Packet Fixed-size protocol packet type.
   * @param original Packet repeated before and after the different packet.
   * @param different Packet that may introduce a batching boundary.
   * @param magic Protocol identifier shared by the packets.
   * @param expected Expected number of dispatched packets.
   */
  template<class Packet>
  void expect_packet_dispatches(Packet original, Packet different, std::uint32_t magic, std::size_t expected) {
    SCOPED_TRACE(magic);
    auto stream_input = input::alloc(std::make_shared<safe::mail_raw_t>(), "packet-batching");
    ASSERT_NE(stream_input, nullptr);
    std::size_t dispatch_count = 0;
    input::testing::set_input_packet_hook([magic, &dispatch_count](std::uint32_t dispatched_magic) {
      EXPECT_EQ(dispatched_magic, magic);
      ++dispatch_count;
    });
    for (auto packet : {original, different, original}) {
      queue_input_packet(stream_input, packet, magic);
    }
    input::testing::process_queued_messages(stream_input);
    input::testing::set_input_packet_hook({});
    EXPECT_EQ(dispatch_count, expected);
    EXPECT_EQ(input::testing::queued_input_packet_count(stream_input), 0);
  }

  /**
   * @brief Fixture that installs a platform input backend and records keyboard output.
   */
  class InputGamepadSessionTest: public ::testing::Test {
  protected:
    /**
     * @brief Preserve configuration and install test-owned input hooks.
     */
    void SetUp() override {
      original_input_ = config::input;
      config::input.controller = true;
      config::input.keyboard = true;
      config::input.mouse = true;
      config::input.gamepad = "auto";

      auto platform_input = platf::input();
      ASSERT_TRUE(platform_input);
      input::testing::set_platform_input(std::move(platform_input));
      input::testing::set_keyboard_sink([this](const input::testing::keyboard_event_t &event) {
        keyboard_events_.push_back(event);
      });
    }

    /**
     * @brief Destroy retained test sessions and restore configuration.
     */
    void TearDown() override {
      input::testing::set_keyboard_sink({});
      input::testing::set_input_packet_hook({});
      input::testing::set_input_task_sink({});
      input::terminate_gamepads();
      input::testing::set_platform_input({});
      input::testing::reset_keyboard_state();
      config::input = std::move(original_input_);
    }

    /**
     * @brief Take the recorded keyboard events without converting them.
     *
     * @return Events recorded since the last call.
     */
    std::vector<input::testing::keyboard_event_t> taken_keyboard_events() {
      return std::exchange(keyboard_events_, {});
    }

  private:
    std::vector<input::testing::keyboard_event_t> keyboard_events_;  ///< Keyboard output recorded for the current test.
    config::input_t original_input_;  ///< Input configuration restored after each test.
  };
}  // namespace

TEST(InputPacketValidationTest, RejectsEveryBufferShorterThanTheHeader) {
  for (std::size_t actual_size = 0; actual_size < sizeof(NV_INPUT_HEADER); ++actual_size) {
    const auto packet = make_input_packet(UTF8_TEXT_EVENT_MAGIC, sizeof(std::uint32_t), actual_size);
    EXPECT_FALSE(input::testing::is_valid_input_packet(packet)) << "actual_size=" << actual_size;
  }
}

TEST(InputPacketValidationTest, RejectsDeclaredSizesOutsideTheAvailableBuffer) {
  constexpr std::uint32_t unknown_magic = 0x12345678;
  for (std::uint32_t declared_size = 0; declared_size < sizeof(std::uint32_t); ++declared_size) {
    const auto packet = make_input_packet(unknown_magic, declared_size, sizeof(NV_INPUT_HEADER));
    EXPECT_FALSE(input::testing::is_valid_input_packet(packet)) << "declared_size=" << declared_size;
  }

  const auto truncated_packet = make_input_packet(unknown_magic, sizeof(std::uint32_t) + 1, sizeof(NV_INPUT_HEADER));
  EXPECT_FALSE(input::testing::is_valid_input_packet(truncated_packet));

  const auto overflowing_size = make_input_packet(
    unknown_magic,
    std::numeric_limits<std::uint32_t>::max(),
    sizeof(NV_INPUT_HEADER)
  );
  EXPECT_FALSE(input::testing::is_valid_input_packet(overflowing_size));
}

TEST(InputPacketValidationTest, ValidatesUnicodePacketBoundsWithoutOverflow) {
  const auto empty_packet = make_input_packet(UTF8_TEXT_EVENT_MAGIC, sizeof(std::uint32_t), sizeof(NV_INPUT_HEADER));
  EXPECT_TRUE(input::testing::is_valid_input_packet(empty_packet));

  constexpr std::uint32_t maximum_declared_size = sizeof(std::uint32_t) + UTF8_TEXT_EVENT_MAX_COUNT;
  const auto maximum_packet = make_input_packet(
    UTF8_TEXT_EVENT_MAGIC,
    maximum_declared_size,
    sizeof(std::uint32_t) + maximum_declared_size
  );
  EXPECT_TRUE(input::testing::is_valid_input_packet(maximum_packet));

  const auto oversized_text = make_input_packet(
    UTF8_TEXT_EVENT_MAGIC,
    maximum_declared_size + 1,
    sizeof(std::uint32_t) + maximum_declared_size + 1
  );
  EXPECT_FALSE(input::testing::is_valid_input_packet(oversized_text));

  const auto truncated_text = make_input_packet(UTF8_TEXT_EVENT_MAGIC, maximum_declared_size, sizeof(NV_INPUT_HEADER));
  EXPECT_FALSE(input::testing::is_valid_input_packet(truncated_text));
}

TEST(InputPacketValidationTest, EnforcesEveryFixedPacketSize) {
  constexpr std::array packet_specs {
    input_packet_spec_t {MOUSE_MOVE_REL_MAGIC_GEN5, sizeof(NV_REL_MOUSE_MOVE_PACKET)},
    input_packet_spec_t {MOUSE_MOVE_ABS_MAGIC, sizeof(NV_ABS_MOUSE_MOVE_PACKET)},
    input_packet_spec_t {MOUSE_BUTTON_DOWN_EVENT_MAGIC_GEN5, sizeof(NV_MOUSE_BUTTON_PACKET)},
    input_packet_spec_t {MOUSE_BUTTON_UP_EVENT_MAGIC_GEN5, sizeof(NV_MOUSE_BUTTON_PACKET)},
    input_packet_spec_t {SCROLL_MAGIC_GEN5, sizeof(NV_SCROLL_PACKET)},
    input_packet_spec_t {SS_HSCROLL_MAGIC, sizeof(SS_HSCROLL_PACKET)},
    input_packet_spec_t {KEY_DOWN_EVENT_MAGIC, sizeof(NV_KEYBOARD_PACKET)},
    input_packet_spec_t {KEY_UP_EVENT_MAGIC, sizeof(NV_KEYBOARD_PACKET)},
    input_packet_spec_t {MULTI_CONTROLLER_MAGIC_GEN5, sizeof(NV_MULTI_CONTROLLER_PACKET)},
    input_packet_spec_t {SS_TOUCH_MAGIC, sizeof(SS_TOUCH_PACKET)},
    input_packet_spec_t {SS_PEN_MAGIC, sizeof(SS_PEN_PACKET)},
    input_packet_spec_t {SS_CONTROLLER_ARRIVAL_MAGIC, sizeof(SS_CONTROLLER_ARRIVAL_PACKET)},
    input_packet_spec_t {SS_CONTROLLER_TOUCH_MAGIC, sizeof(SS_CONTROLLER_TOUCH_PACKET)},
    input_packet_spec_t {SS_CONTROLLER_MOTION_MAGIC, sizeof(SS_CONTROLLER_MOTION_PACKET)},
    input_packet_spec_t {SS_CONTROLLER_BATTERY_MAGIC, sizeof(SS_CONTROLLER_BATTERY_PACKET)},
  };

  for (const auto &[magic, size] : packet_specs) {
    const auto declared_size = static_cast<std::uint32_t>(size - sizeof(std::uint32_t));
    const auto valid_packet = make_input_packet(magic, declared_size, size);
    EXPECT_TRUE(input::testing::is_valid_input_packet(valid_packet)) << "magic=" << magic;

    const auto trailing_bytes = make_input_packet(magic, declared_size, size + 8);
    EXPECT_TRUE(input::testing::is_valid_input_packet(trailing_bytes)) << "magic=" << magic;

    const auto wrong_declared_size = make_input_packet(magic, declared_size - 1, size);
    EXPECT_FALSE(input::testing::is_valid_input_packet(wrong_declared_size)) << "magic=" << magic;

    const auto oversized_declared_size = make_input_packet(magic, declared_size + 1, size + 1);
    EXPECT_FALSE(input::testing::is_valid_input_packet(oversized_declared_size)) << "magic=" << magic;

    const auto truncated_packet = make_input_packet(magic, declared_size, size - 1);
    EXPECT_FALSE(input::testing::is_valid_input_packet(truncated_packet)) << "magic=" << magic;
  }
}

TEST(InputPacketValidationTest, PreservesUnknownPacketHandlingWithinDeclaredBounds) {
  constexpr std::uint32_t unknown_magic = 0x12345678;
  const auto packet = make_input_packet(unknown_magic, sizeof(std::uint32_t), sizeof(NV_INPUT_HEADER));
  EXPECT_TRUE(input::testing::is_valid_input_packet(packet));
}

TEST_F(InputGamepadSessionTest, RejectsMalformedBatchablePacketsAtQueueIngress) {
  ASSERT_FALSE(task_pool.running());
  const std::shared_ptr<input::input_t> empty_input;
  EXPECT_EQ(input::testing::queued_input_packet_count(empty_input), 0);

  auto stream_input = input::alloc(std::make_shared<safe::mail_raw_t>(), "packet-validation-client");
  ASSERT_NE(stream_input, nullptr);

  auto short_header = make_input_packet(SS_PEN_MAGIC, sizeof(std::uint32_t), sizeof(NV_INPUT_HEADER) - 1);
  input::passthrough(stream_input, std::move(short_header));
  EXPECT_EQ(input::testing::queued_input_packet_count(stream_input), 0);

  constexpr std::array batchable_packet_specs {
    input_packet_spec_t {MOUSE_MOVE_REL_MAGIC_GEN5, sizeof(NV_REL_MOUSE_MOVE_PACKET)},
    input_packet_spec_t {MOUSE_MOVE_ABS_MAGIC, sizeof(NV_ABS_MOUSE_MOVE_PACKET)},
    input_packet_spec_t {SCROLL_MAGIC_GEN5, sizeof(NV_SCROLL_PACKET)},
    input_packet_spec_t {SS_HSCROLL_MAGIC, sizeof(SS_HSCROLL_PACKET)},
    input_packet_spec_t {MULTI_CONTROLLER_MAGIC_GEN5, sizeof(NV_MULTI_CONTROLLER_PACKET)},
    input_packet_spec_t {SS_TOUCH_MAGIC, sizeof(SS_TOUCH_PACKET)},
    input_packet_spec_t {SS_PEN_MAGIC, sizeof(SS_PEN_PACKET)},
    input_packet_spec_t {SS_CONTROLLER_TOUCH_MAGIC, sizeof(SS_CONTROLLER_TOUCH_PACKET)},
    input_packet_spec_t {SS_CONTROLLER_MOTION_MAGIC, sizeof(SS_CONTROLLER_MOTION_PACKET)},
  };

  std::size_t valid_packet_count = 0;
  for (const auto &[magic, size] : batchable_packet_specs) {
    const auto declared_size = static_cast<std::uint32_t>(size - sizeof(std::uint32_t));

    auto truncated_packet = make_input_packet(magic, declared_size, size - 1);
    input::passthrough(stream_input, std::move(truncated_packet));
    EXPECT_EQ(input::testing::queued_input_packet_count(stream_input), valid_packet_count) << "magic=" << magic;

    auto valid_packet = make_input_packet(magic, declared_size, size);
    input::passthrough(stream_input, std::move(valid_packet));
    ++valid_packet_count;
    EXPECT_EQ(input::testing::queued_input_packet_count(stream_input), valid_packet_count) << "magic=" << magic;

    auto oversized_declared_size = make_input_packet(magic, declared_size + 1, size + 1);
    input::passthrough(stream_input, std::move(oversized_declared_size));
    EXPECT_EQ(input::testing::queued_input_packet_count(stream_input), valid_packet_count) << "magic=" << magic;
  }
}

TEST_F(InputGamepadSessionTest, SerializesArrivalAndStatePacketsForOneController) {
  ASSERT_FALSE(task_pool.running());
  config::input.gamepad = "auto";

  auto stream_input = input::alloc(std::make_shared<safe::mail_raw_t>(), "simultaneous-controller-packets");
  ASSERT_NE(stream_input, nullptr);
  std::vector<std::shared_ptr<input::input_t>> scheduled;
  input::testing::set_input_task_sink([&](std::shared_ptr<input::input_t> input) {
    scheduled.push_back(std::move(input));
  });

  SS_CONTROLLER_ARRIVAL_PACKET arrival {};
  arrival.header.size = util::endian::big<std::uint32_t>(sizeof(arrival) - sizeof(arrival.header.size));
  arrival.header.magic = util::endian::little(SS_CONTROLLER_ARRIVAL_MAGIC);
  arrival.controllerNumber = 0;
  arrival.type = LI_CTYPE_NINTENDO;

  NV_MULTI_CONTROLLER_PACKET state {};
  state.header.size = util::endian::big<std::uint32_t>(sizeof(state) - sizeof(state.header.size));
  state.header.magic = util::endian::little(MULTI_CONTROLLER_MAGIC_GEN5);
  state.controllerNumber = 0;
  state.activeGamepadMask = 1;

  std::vector<std::uint8_t> arrival_bytes(sizeof(arrival));
  std::memcpy(arrival_bytes.data(), &arrival, sizeof(arrival));
  input::passthrough(stream_input, std::move(arrival_bytes));
  ASSERT_EQ(scheduled.size(), 1);
  EXPECT_EQ(scheduled.front(), stream_input);

  std::promise<void> arrival_started;
  std::promise<void> release_arrival;
  const auto release_signal = release_arrival.get_future().share();
  input::testing::set_input_packet_hook([&](std::uint32_t magic) {
    if (magic == SS_CONTROLLER_ARRIVAL_MAGIC) {
      arrival_started.set_value();
      release_signal.wait();
    }
  });

  std::jthread worker {input::testing::process_queued_messages, stream_input};
  const auto arrival_status = arrival_started.get_future().wait_for(std::chrono::seconds {5});
  if (arrival_status != std::future_status::ready) {
    release_arrival.set_value();
    worker.join();
    FAIL() << "Controller arrival packet did not reach the dispatch hook";
  }

  std::vector<std::uint8_t> state_bytes(sizeof(state));
  std::memcpy(state_bytes.data(), &state, sizeof(state));
  input::passthrough(stream_input, std::move(state_bytes));
  EXPECT_EQ(scheduled.size(), 1);
  EXPECT_EQ(input::testing::queued_input_packet_count(stream_input), 1);

  auto other_input = input::alloc(std::make_shared<safe::mail_raw_t>(), "independent-input-stream");
  if (!other_input) {
    release_arrival.set_value();
    worker.join();
    FAIL() << "Could not create independent input stream";
  }
  input::passthrough(other_input, make_input_packet(0x12345678, sizeof(std::uint32_t), sizeof(NV_INPUT_HEADER)));
  EXPECT_EQ(scheduled.size(), 2);
  if (scheduled.size() == 2) {
    EXPECT_EQ(scheduled.back(), other_input);
  }
  release_arrival.set_value();
  worker.join();
  input::testing::set_input_packet_hook({});
  input::testing::process_queued_messages(other_input);

  EXPECT_EQ(input::testing::queued_input_packet_count(stream_input), 0);
  EXPECT_EQ(input::testing::queued_input_packet_count(other_input), 0);
}

TEST_F(InputGamepadSessionTest, YieldsAfterBoundedPacketBatch) {
  ASSERT_FALSE(task_pool.running());
  auto stream_input = input::alloc(std::make_shared<safe::mail_raw_t>(), "bounded-input-batch");
  ASSERT_NE(stream_input, nullptr);

  std::vector<std::shared_ptr<input::input_t>> scheduled;
  input::testing::set_input_task_sink([&](std::shared_ptr<input::input_t> input) {
    scheduled.push_back(std::move(input));
  });

  constexpr std::uint32_t unknown_magic = 0x12345678;
  constexpr std::size_t packet_count = 33;
  for (std::size_t n = 0; n < packet_count; ++n) {
    input::passthrough(stream_input, make_input_packet(unknown_magic, sizeof(std::uint32_t), sizeof(NV_INPUT_HEADER)));
  }
  ASSERT_EQ(scheduled.size(), 1);

  input::testing::process_queued_messages(scheduled.front());
  EXPECT_EQ(input::testing::queued_input_packet_count(stream_input), 1);
  ASSERT_EQ(scheduled.size(), 2);
  input::testing::process_queued_messages(scheduled.back());
  EXPECT_EQ(input::testing::queued_input_packet_count(stream_input), 0);
  EXPECT_EQ(scheduled.size(), 2);
}

TEST_F(InputGamepadSessionTest, BatchesContinuousPacketsWithoutCrossingStateChanges) {
  ASSERT_FALSE(task_pool.running());
  config::input.mouse = false;
  config::input.controller = false;
  config::input.native_pen_touch = false;
  input::testing::set_input_task_sink([](std::shared_ptr<input::input_t>) {
  });

  NV_MULTI_CONTROLLER_PACKET controller {};
  expect_packet_dispatches(controller, controller, MULTI_CONTROLLER_MAGIC_GEN5, 1);
  auto changed_controller = controller;
  changed_controller.controllerNumber = 1;
  expect_packet_dispatches(controller, changed_controller, MULTI_CONTROLLER_MAGIC_GEN5, 2);
  changed_controller = controller;
  changed_controller.activeGamepadMask = 1;
  expect_packet_dispatches(controller, changed_controller, MULTI_CONTROLLER_MAGIC_GEN5, 3);
  changed_controller = controller;
  changed_controller.buttonFlags = 1;
  expect_packet_dispatches(controller, changed_controller, MULTI_CONTROLLER_MAGIC_GEN5, 3);
  changed_controller = controller;
  changed_controller.buttonFlags2 = 1;
  expect_packet_dispatches(controller, changed_controller, MULTI_CONTROLLER_MAGIC_GEN5, 3);

  SS_TOUCH_PACKET touch {};
  touch.eventType = LI_TOUCH_EVENT_MOVE;
  expect_packet_dispatches(touch, touch, SS_TOUCH_MAGIC, 1);
  auto changed_touch = touch;
  changed_touch.pointerId = 1;
  expect_packet_dispatches(touch, changed_touch, SS_TOUCH_MAGIC, 2);
  changed_touch = touch;
  changed_touch.eventType = LI_TOUCH_EVENT_DOWN;
  expect_packet_dispatches(touch, changed_touch, SS_TOUCH_MAGIC, 3);
  changed_touch.eventType = LI_TOUCH_EVENT_HOVER;
  expect_packet_dispatches(touch, changed_touch, SS_TOUCH_MAGIC, 3);

  SS_PEN_PACKET pen {};
  pen.eventType = LI_TOUCH_EVENT_MOVE;
  expect_packet_dispatches(pen, pen, SS_PEN_MAGIC, 1);
  auto changed_pen = pen;
  changed_pen.eventType = LI_TOUCH_EVENT_DOWN;
  expect_packet_dispatches(pen, changed_pen, SS_PEN_MAGIC, 3);
  changed_pen.eventType = LI_TOUCH_EVENT_HOVER;
  expect_packet_dispatches(pen, changed_pen, SS_PEN_MAGIC, 3);
  changed_pen = pen;
  changed_pen.penButtons = 1;
  expect_packet_dispatches(pen, changed_pen, SS_PEN_MAGIC, 3);
  changed_pen = pen;
  changed_pen.toolType = 1;
  expect_packet_dispatches(pen, changed_pen, SS_PEN_MAGIC, 3);

  SS_CONTROLLER_TOUCH_PACKET controller_touch {};
  controller_touch.eventType = LI_TOUCH_EVENT_MOVE;
  expect_packet_dispatches(controller_touch, controller_touch, SS_CONTROLLER_TOUCH_MAGIC, 1);
  auto changed_controller_touch = controller_touch;
  changed_controller_touch.controllerNumber = 1;
  expect_packet_dispatches(controller_touch, changed_controller_touch, SS_CONTROLLER_TOUCH_MAGIC, 2);
  changed_controller_touch = controller_touch;
  changed_controller_touch.pointerId = 1;
  expect_packet_dispatches(controller_touch, changed_controller_touch, SS_CONTROLLER_TOUCH_MAGIC, 2);
  changed_controller_touch = controller_touch;
  changed_controller_touch.eventType = LI_TOUCH_EVENT_DOWN;
  expect_packet_dispatches(controller_touch, changed_controller_touch, SS_CONTROLLER_TOUCH_MAGIC, 3);
  changed_controller_touch.eventType = LI_TOUCH_EVENT_HOVER;
  expect_packet_dispatches(controller_touch, changed_controller_touch, SS_CONTROLLER_TOUCH_MAGIC, 3);

  SS_CONTROLLER_MOTION_PACKET motion {};
  expect_packet_dispatches(motion, motion, SS_CONTROLLER_MOTION_MAGIC, 1);
  auto changed_motion = motion;
  changed_motion.controllerNumber = 1;
  expect_packet_dispatches(motion, changed_motion, SS_CONTROLLER_MOTION_MAGIC, 2);
  changed_motion = motion;
  changed_motion.motionType = 1;
  expect_packet_dispatches(motion, changed_motion, SS_CONTROLLER_MOTION_MAGIC, 2);
}

TEST_F(InputGamepadSessionTest, ReusesRetainedInputAcrossPauseAndDestroysItOnTermination) {
  const std::string session_id = "paired-client-certificate";
  auto first_mail = std::make_shared<safe::mail_raw_t>();
  auto first = input::alloc(first_mail, session_id);
  ASSERT_NE(first, nullptr);

  const std::weak_ptr<input::input_t> paused = first;
  first.reset();
  EXPECT_FALSE(paused.expired());

  auto resumed_mail = std::make_shared<safe::mail_raw_t>();
  auto resumed = input::alloc(resumed_mail, session_id);
  ASSERT_NE(resumed, nullptr);
  EXPECT_EQ(paused.lock(), resumed);

  input::terminate_gamepads(session_id);
  auto replacement = input::alloc(std::make_shared<safe::mail_raw_t>(), session_id);
  EXPECT_NE(replacement, resumed);
}

/**
 * @brief Overlapping stream connections share retained input state until the last disconnect.
 */
TEST_F(InputGamepadSessionTest, SharesRetainedInputUntilLastDisconnectAndRecreatesOnResume) {
  const auto first = input::alloc(std::make_shared<safe::mail_raw_t>(), "first");
  ASSERT_NE(first, nullptr);
  auto second = input::alloc(std::make_shared<safe::mail_raw_t>(), "second");
  ASSERT_NE(second, nullptr);
  input::reset(first);

  std::shared_ptr<input::input_t> queued;
  input::testing::set_input_task_sink([&queued](auto input) {
    queued = std::move(input);
  });
  NV_SCROLL_PACKET scroll {};
  scroll.scrollAmt1 = util::endian::big<std::int16_t>(120);
  queue_input_packet(second, scroll, SCROLL_MAGIC_GEN5);
  input::testing::set_input_task_sink({});
  ASSERT_EQ(queued, second);
  ASSERT_EQ(input::testing::queued_input_packet_count(second), 1);
  input::reset(second);
  EXPECT_EQ(input::testing::queued_input_packet_count(second), 0);
  input::testing::process_queued_messages(queued);

  const auto resumed = input::alloc(std::make_shared<safe::mail_raw_t>(), "second");
  EXPECT_NE(resumed, nullptr);
  input::reset(resumed);
}

/**
 * @brief Dropping queued releases must clear both aggregate and side-specific modifiers on resume.
 */
TEST_F(InputGamepadSessionTest, ClearsModifiersWhenDisconnectDropsKeyReleases) {
  config::input.key_repeat_delay = std::chrono::milliseconds {0};
  config::input.key_rightalt_to_key_win = false;
  input::testing::set_input_task_sink([](auto) {
  });
  auto first = input::alloc(std::make_shared<safe::mail_raw_t>(), "held-modifiers");
  for (const auto key : {0xA0, 0xA2, 0xA4}) {  // Left Shift, Ctrl and Alt.
    input::testing::send_keyboard_packet(first, key, 0, 0, false);
    NV_KEYBOARD_PACKET release {};
    release.keyCode = key;
    queue_input_packet(first, release, KEY_UP_EVENT_MAGIC);
  }
  ASSERT_EQ(input::testing::queued_input_packet_count(first), 3);
  input::reset(first);
  input::testing::process_queued_messages(first);

  auto resumed = input::alloc(std::make_shared<safe::mail_raw_t>(), "held-modifiers");
  ASSERT_EQ(first, resumed);
  const auto expect_synthetic_modifiers = [&]() {
    taken_keyboard_events();
    input::testing::send_keyboard_packet(resumed, 'C', MODIFIER_SHIFT | MODIFIER_CTRL | MODIFIER_ALT, 0, false);
    const auto events = taken_keyboard_events();
    // Each modifier must be pressed and released around the C press.
    ASSERT_EQ(events.size(), 7U);
    const std::array<std::uint16_t, 7> expected_keys {0x10, 0x11, 0x12, 'C', 0x10, 0x11, 0x12};
    for (std::size_t index = 0; index < events.size(); ++index) {
      EXPECT_EQ(events[index].key_code, expected_keys[index]);
      EXPECT_EQ(events[index].release, index > 3);
    }
    input::testing::send_keyboard_packet(resumed, 'C', 0, 0, true);
  };
  expect_synthetic_modifiers();
  // Stale left-side state would keep the aggregate flags set after releasing the right side.
  for (const auto key : {0xA1, 0xA3, 0xA5}) {
    input::testing::send_keyboard_packet(resumed, key, 0, 0, false);
    input::testing::send_keyboard_packet(resumed, key, 0, 0, true);
  }
  expect_synthetic_modifiers();
  input::reset(resumed);
}

/**
 * @brief A previous transport timing out must not discard packets from the same client's new transport.
 */
TEST_F(InputGamepadSessionTest, PreservesQueuedInputAcrossOverlappingConnectionsForOneClient) {
  input::testing::set_input_task_sink([](auto) {
  });
  const auto previous_mail = std::make_shared<safe::mail_raw_t>();
  const auto current_mail = std::make_shared<safe::mail_raw_t>();
  auto previous = input::alloc(previous_mail, "same-client");
  NV_KEYBOARD_PACKET packet {};
  packet.keyCode = 'W';
  queue_input_packet(previous, packet, KEY_DOWN_EVENT_MAGIC, previous_mail);
  auto current = input::alloc(current_mail, "same-client");
  ASSERT_EQ(previous, current);

  // Neither an old queued press nor a late packet should reach the replacement.
  queue_input_packet(previous, packet, KEY_DOWN_EVENT_MAGIC, previous_mail);
  packet.keyCode = 'A';
  queue_input_packet(current, packet, KEY_DOWN_EVENT_MAGIC, current_mail);
  queue_input_packet(current, packet, KEY_UP_EVENT_MAGIC, current_mail);
  input::reset(previous, previous_mail);
  EXPECT_EQ(input::testing::queued_input_packet_count(current), 2);
  taken_keyboard_events();
  input::testing::process_queued_messages(current);
  const auto events = taken_keyboard_events();
  ASSERT_EQ(events.size(), 2U);
  EXPECT_EQ(events[0].key_code, 'A');
  EXPECT_FALSE(events[0].release);
  EXPECT_EQ(events[1].key_code, 'A');
  EXPECT_TRUE(events[1].release);

  input::reset(current, current_mail);
}

/**
 * @brief A resumed connection needs a fresh worker task even if an old packet task hasn't run yet.
 */
TEST_F(InputGamepadSessionTest, SchedulesFreshPacketTaskOnImmediateResume) {
  std::size_t scheduled = 0;
  input::testing::set_input_task_sink([&scheduled](auto) {
    ++scheduled;
  });
  auto first = input::alloc(std::make_shared<safe::mail_raw_t>(), "rapid-resume");
  NV_KEYBOARD_PACKET packet {};
  packet.keyCode = 'X';
  queue_input_packet(first, packet, KEY_DOWN_EVENT_MAGIC);
  ASSERT_EQ(scheduled, 1);
  input::reset(first);

  auto resumed = input::alloc(std::make_shared<safe::mail_raw_t>(), "rapid-resume");
  ASSERT_EQ(first, resumed);
  packet.keyCode = 'A';
  queue_input_packet(resumed, packet, KEY_DOWN_EVENT_MAGIC);
  queue_input_packet(resumed, packet, KEY_UP_EVENT_MAGIC);
  EXPECT_EQ(scheduled, 2);
  taken_keyboard_events();
  input::testing::process_queued_messages(resumed);
  const auto events = taken_keyboard_events();
  ASSERT_EQ(events.size(), 2U);
  EXPECT_EQ(events[0].key_code, 'A');
  EXPECT_FALSE(events[0].release);
  EXPECT_EQ(events[1].key_code, 'A');
  EXPECT_TRUE(events[1].release);
  input::reset(resumed);
}

/**
 * @brief A lost connection's keys must be released before its replacement starts typing.
 */
TEST_F(InputGamepadSessionTest, ReleasesHeldKeysBeforeProcessingReplacementInput) {
  config::input.key_repeat_delay = std::chrono::milliseconds {0};
  config::input.keybindings.clear();
  std::vector<std::uint16_t> releases;
  input::testing::set_keyboard_sink([&releases](const auto &event) {
    if (event.release) {
      releases.push_back(event.key_code);
    }
  });
  auto cleanup = util::fail_guard([]() {
    input::testing::set_keyboard_sink({});
  });

  auto previous = input::alloc(std::make_shared<safe::mail_raw_t>(), "same-client");
  input::testing::send_keyboard_packet(previous, 'W', 0, 0, false);
  auto current = input::alloc(std::make_shared<safe::mail_raw_t>(), "same-client");
  EXPECT_EQ(releases, (std::vector<std::uint16_t> {'W'}));
  input::testing::send_keyboard_packet(current, 'A', 0, 0, false);
  input::reset(previous);
  EXPECT_EQ(releases, (std::vector<std::uint16_t> {'W'}));
  input::reset(current);
  EXPECT_EQ(releases, (std::vector<std::uint16_t> {'W', 'A'}));
}

/**
 * @brief A replacement can disconnect before the old transport times out.
 */
TEST_F(InputGamepadSessionTest, ReleasesReplacementKeysEvenIfPreviousTransportIsStillOpen) {
  const auto previous_mail = std::make_shared<safe::mail_raw_t>();
  const auto current_mail = std::make_shared<safe::mail_raw_t>();
  auto previous = input::alloc(previous_mail, "same-client");
  auto current = input::alloc(current_mail, "same-client");
  taken_keyboard_events();
  input::testing::send_keyboard_packet(current, 'A', 0, 0, false);
  input::reset(current, current_mail);
  const auto events = taken_keyboard_events();
  ASSERT_EQ(events.size(), 2U);
  EXPECT_EQ(events[1].key_code, 'A');
  EXPECT_TRUE(events[1].release);
  input::reset(previous, previous_mail);
  EXPECT_EQ(taken_keyboard_events().size(), 0U);
}

/**
 * @brief Retiring a connection must leave other clients' keys held.
 */
TEST_F(InputGamepadSessionTest, PreservesAnotherClientsHeldInputDuringReconnect) {
  auto other = input::alloc(std::make_shared<safe::mail_raw_t>(), "other");
  auto previous = input::alloc(std::make_shared<safe::mail_raw_t>(), "same-client");
  taken_keyboard_events();
  input::testing::send_keyboard_packet(other, 'B', 0, 0, false);
  const auto current = input::alloc(std::make_shared<safe::mail_raw_t>(), "same-client");

  input::reset(previous);
  input::reset(current);
  const auto events = taken_keyboard_events();
  ASSERT_EQ(events.size(), 1U);
  EXPECT_EQ(events[0].key_code, 'B');
  EXPECT_FALSE(events[0].release);
  input::reset(other);
}

namespace {
  /**
   * @brief Display that only carries geometry, for building a touch port.
   */
  class geometry_display_t: public platf::display_t {
  public:
    /**
     * @brief Report no frames; only the geometry is used.
     *
     * @return Always `capture_e::ok`.
     */
    platf::capture_e capture(const push_captured_image_cb_t &, const pull_free_image_cb_t &, const std::atomic<bool> *) override {
      return platf::capture_e::ok;
    }

    /**
     * @brief Allocate no image; only the geometry is used.
     *
     * @return Always `nullptr`.
     */
    std::shared_ptr<platf::img_t> alloc_img() override {
      return nullptr;
    }

    /**
     * @brief Leave the image untouched; only the geometry is used.
     *
     * @return Always 0.
     */
    int dummy_img(platf::img_t *) override {
      return 0;
    }
  };
}  // namespace

TEST_F(InputGamepadSessionTest, RebuildsTheTouchPortForARotatedDisplay) {
  // The display after turning from 90 to 270 degrees: same 3000x1920 native and 960x1500 logical size.
  geometry_display_t display;
  display.width = 3000;
  display.height = 1920;
  display.logical_width = 960;
  display.logical_height = 1500;
  display.env_width = 3000;
  display.env_height = 1920;
  display.env_logical_width = 960;
  display.env_logical_height = 1500;
  display.transform = 3;

  video::config_t config {};
  config.width = 3000;
  config.height = 1920;

  const auto port = video::make_port(&display, config);
  EXPECT_EQ(port.transform, 3);
  EXPECT_FLOAT_EQ(port.scalar_tpcoords, 2.0F);
}

#ifdef SUNSHINE_BUILD_WAYLAND
TEST_F(InputGamepadSessionTest, FollowsAWlrOutputThroughARotationOnlyReinit) {
  // A 3000x1920 output at scale 2 turned by 90 degrees: 960x1500 logical.
  wl::monitor_t monitor {nullptr};
  monitor.name = "TABLET";
  monitor.wl_mode(nullptr, WL_OUTPUT_MODE_CURRENT, 3000, 1920, 120000);
  monitor.xdg_position(nullptr, 0, 0);
  monitor.xdg_size(nullptr, 960, 1500);
  monitor.wl_listener.geometry(&monitor, nullptr, 0, 0, 0, 0, WL_OUTPUT_SUBPIXEL_UNKNOWN, "", "", WL_OUTPUT_TRANSFORM_90);

  video::config_t config {};
  config.width = 3000;
  config.height = 1920;

  // What wlr capture initialization does with the selected monitor, then the port the video pipeline publishes.
  geometry_display_t display;
  const auto initialize_capture = [&] {
    wl::apply_monitor_geometry(display, monitor);
    platf::desktop_geometry_t desktop;
    desktop.add(monitor.viewport);
    desktop.apply(display);
    return video::make_port(&display, config);
  };

  auto port = initialize_capture();
  EXPECT_EQ(port.transform, WL_OUTPUT_TRANSFORM_90);

  // A same-sized frame keeps capture going while the transform is unchanged.
  EXPECT_FALSE(wl::capture_needs_reinit(3000, 1920, display.width, display.height, monitor.viewport.transform, display.transform));

  // Turning on to 270 degrees changes neither size, so only the geometry event asks for a reinit.
  monitor.wl_listener.geometry(&monitor, nullptr, 0, 0, 0, 0, WL_OUTPUT_SUBPIXEL_UNKNOWN, "", "", WL_OUTPUT_TRANSFORM_270);
  EXPECT_TRUE(wl::capture_needs_reinit(3000, 1920, display.width, display.height, monitor.viewport.transform, display.transform));

  port = initialize_capture();
  EXPECT_EQ(port.transform, WL_OUTPUT_TRANSFORM_270);
  EXPECT_FLOAT_EQ(port.scalar_tpcoords, 2.0F);
}
#endif

TEST_F(InputGamepadSessionTest, TranslatesEditingKeysToCanonicalKeycodes) {
  config::input.keyboard = true;
  config::input.key_repeat_delay = std::chrono::milliseconds {0};

  auto mail = std::make_shared<safe::mail_raw_t>();
  auto session = input::alloc(mail, "editing-keys-client");
  ASSERT_NE(session, nullptr);

  constexpr std::uint8_t non_normalized = 0x01;  // SS_KBE_FLAG_NON_NORMALIZED

  struct editing_key_case {
    std::uint16_t client_key;  ///< Keycode sent by the client.
    std::uint16_t expected_key;  ///< Canonical keycode forwarded to the backend.
  };

  const std::array<editing_key_case, 8> cases {{
    {0x7A, 0x0100},  // SDL scancode Undo
    {0x7B, 0x0101},  // SDL scancode Cut
    {0x7C, 0x0102},  // SDL scancode Copy
    {0x7D, 0x0103},  // SDL scancode Paste
    {0x0100, 0x0100},  // Dedicated Undo
    {0x0101, 0x0101},  // Dedicated Cut
    {0x0102, 0x0102},  // Dedicated Copy
    {0x0103, 0x0103},  // Dedicated Paste
  }};

  for (const auto &editing_key : cases) {
    taken_keyboard_events();

    input::testing::send_keyboard_packet(session, editing_key.client_key, 0, non_normalized, false);
    auto events = taken_keyboard_events();
    ASSERT_EQ(events.size(), 1U);
    EXPECT_EQ(events[0].key_code, editing_key.expected_key);
    EXPECT_FALSE(events[0].release);

    input::testing::send_keyboard_packet(session, editing_key.client_key, 0, non_normalized, true);
    events = taken_keyboard_events();
    ASSERT_EQ(events.size(), 1U);
    EXPECT_EQ(events[0].key_code, editing_key.expected_key);
    EXPECT_TRUE(events[0].release);
  }

  // Without the non-normalized flag, 0x7A-0x7D are the F11-F14 virtual keys and
  // must pass through untranslated.
  taken_keyboard_events();
  input::testing::send_keyboard_packet(session, 0x7A, 0, 0, false);
  auto events = taken_keyboard_events();
  ASSERT_EQ(events.size(), 1U);
  EXPECT_EQ(events[0].key_code, 0x7A);
  EXPECT_FALSE(events[0].release);
  input::testing::send_keyboard_packet(session, 0x7A, 0, 0, true);

  // A normalized F11-F14 keycode (0x807A-0x807D) that also carries the
  // non-normalized flag must remain a function key and not be aliased to an
  // editing key. Only the low byte reaches the backend after prefix stripping.
  const std::array<std::uint16_t, 4> normalized_function_keys {0x807A, 0x807B, 0x807C, 0x807D};
  for (const auto normalized_key : normalized_function_keys) {
    taken_keyboard_events();
    input::testing::send_keyboard_packet(session, normalized_key, 0, non_normalized, false);
    events = taken_keyboard_events();
    ASSERT_EQ(events.size(), 1U);
    EXPECT_EQ(events[0].key_code, normalized_key & 0x00FF);
    EXPECT_FALSE(events[0].release);
    input::testing::send_keyboard_packet(session, normalized_key, 0, non_normalized, true);
  }
}
