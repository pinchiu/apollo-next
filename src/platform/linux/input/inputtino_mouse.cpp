/**
 * @file src/platform/linux/input/inputtino_mouse.cpp
 * @brief Definitions for inputtino mouse input handling.
 */

// standard includes
#include <cmath>
#include <optional>

// platform includes
#ifdef SUNSHINE_BUILD_X11
  #include <X11/Xlib.h>
#endif

// lib includes
#include <inputtino/input.hpp>

// local includes
#include "inputtino_common.h"
#include "inputtino_mouse.h"
#include "src/config.h"
#include "src/logging.h"
#include "src/platform/common.h"
#include "src/utility.h"

using namespace std::literals;

namespace platf::mouse {
  void move(input_raw_t *raw, int deltaX, int deltaY) {
    if (raw->mouse) {
      (*raw->mouse).move(deltaX, deltaY);
    }
  }

  void move_abs(input_raw_t *raw, const touch_port_t &touch_port, float x, float y) {
    if (raw->mouse && touch_port.width > 0 && touch_port.height > 0) {
      const auto local_x = x - static_cast<float>(touch_port.env_offset_x);
      const auto local_y = y - static_cast<float>(touch_port.env_offset_y);
      (*raw->mouse).move_abs(static_cast<int>(std::lround(local_x)), static_cast<int>(std::lround(local_y)), touch_port.width, touch_port.height);
    }
  }

  void button(input_raw_t *raw, int button, bool release) {
    if (!raw->mouse) {
      return;
    }

    inputtino::Mouse::MOUSE_BUTTON btn_type;
    switch (button) {
      case BUTTON_LEFT:
        btn_type = inputtino::Mouse::LEFT;
        break;
      case BUTTON_MIDDLE:
        btn_type = inputtino::Mouse::MIDDLE;
        break;
      case BUTTON_RIGHT:
        btn_type = inputtino::Mouse::RIGHT;
        break;
      case BUTTON_X1:
        btn_type = inputtino::Mouse::SIDE;
        break;
      case BUTTON_X2:
        btn_type = inputtino::Mouse::EXTRA;
        break;
      default:
        BOOST_LOG(warning) << "Unknown mouse button: " << button;
        return;
    }

    if (release) {
      (*raw->mouse).release(btn_type);
    } else {
      (*raw->mouse).press(btn_type);
    }
  }

  void scroll(input_raw_t *raw, int high_res_distance) {
    if (raw->mouse) {
      (*raw->mouse).vertical_scroll(high_res_distance);
    }
  }

  void hscroll(input_raw_t *raw, int high_res_distance) {
    if (raw->mouse) {
      (*raw->mouse).horizontal_scroll(high_res_distance);
    }
  }

  std::optional<util::point_t> get_location(input_raw_t * /*raw*/) {
#ifdef SUNSHINE_BUILD_X11
    auto *display = XOpenDisplay(nullptr);
    if (!display) {
      return std::nullopt;
    }

    const auto root = DefaultRootWindow(display);
    Window root_return {};
    Window child_return {};
    int root_x = 0;
    int root_y = 0;
    int window_x = 0;
    int window_y = 0;
    unsigned int mask = 0;
    const auto queried = XQueryPointer(display, root, &root_return, &child_return, &root_x, &root_y, &window_x, &window_y, &mask);
    XCloseDisplay(display);

    if (!queried) {
      return std::nullopt;
    }

    return util::point_t {
      static_cast<double>(root_x),
      static_cast<double>(root_y)
    };
#else
    return std::nullopt;
#endif
  }
}  // namespace platf::mouse
