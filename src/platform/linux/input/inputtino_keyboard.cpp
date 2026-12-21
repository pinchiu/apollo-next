/**
 * @file src/platform/linux/input/inputtino_keyboard.cpp
 * @brief Definitions for inputtino keyboard input handling.
 */

// standard includes
#include <algorithm>
#include <cctype>
#include <cstdint>
#include <iomanip>
#include <map>
#include <sstream>
#include <string>

// lib includes
#include <inputtino/input.hpp>
#include <libevdev/libevdev.h>

// local includes
#include "inputtino_common.h"
#include "inputtino_keyboard.h"
#include "src/config.h"
#include "src/logging.h"
#include "src/platform/common.h"
#include "src/utility.h"

using namespace std::literals;

namespace platf::keyboard {
  /**
   * @brief Format a UTF-32 string as uppercase hexadecimal Unicode code points.
   *
   * ex: ['👱'] = "1F471" // see UTF encoding at https://www.compart.com/en/unicode/U+1F471
   *
   * adapted from: https://stackoverflow.com/a/7639754
   *
   * @param str UTF-32 string to encode.
   * @return Uppercase hexadecimal representation of the code points.
   */
  std::string to_hex(const std::basic_string<char32_t> &str) {
    std::stringstream ss;
    ss << std::hex << std::setfill('0');
    for (const auto &ch : str) {
      ss << static_cast<uint32_t>(ch);
    }

    std::string hex_unicode(ss.str());
    std::ranges::transform(hex_unicode, hex_unicode.begin(), [](unsigned char ch) {
      return static_cast<char>(std::toupper(ch));
    });
    return hex_unicode;
  }

  /**
   * @brief Map Linux key codes to Moonlight keyboard codes.
   */
  static const std::map<short, short> key_mappings = {
    {KEY_BACKSPACE, 0x08},
    {KEY_TAB, 0x09},
    {KEY_ENTER, 0x0D},
    {KEY_LEFTSHIFT, 0x10},
    {KEY_LEFTCTRL, 0x11},
    {KEY_CAPSLOCK, 0x14},
    {KEY_ESC, 0x1B},
    {KEY_SPACE, 0x20},
    {KEY_PAGEUP, 0x21},
    {KEY_PAGEDOWN, 0x22},
    {KEY_END, 0x23},
    {KEY_HOME, 0x24},
    {KEY_LEFT, 0x25},
    {KEY_UP, 0x26},
    {KEY_RIGHT, 0x27},
    {KEY_DOWN, 0x28},
    {KEY_SYSRQ, 0x2C},
    {KEY_INSERT, 0x2D},
    {KEY_DELETE, 0x2E},
    {KEY_0, 0x30},
    {KEY_1, 0x31},
    {KEY_2, 0x32},
    {KEY_3, 0x33},
    {KEY_4, 0x34},
    {KEY_5, 0x35},
    {KEY_6, 0x36},
    {KEY_7, 0x37},
    {KEY_8, 0x38},
    {KEY_9, 0x39},
    {KEY_A, 0x41},
    {KEY_B, 0x42},
    {KEY_C, 0x43},
    {KEY_D, 0x44},
    {KEY_E, 0x45},
    {KEY_F, 0x46},
    {KEY_G, 0x47},
    {KEY_H, 0x48},
    {KEY_I, 0x49},
    {KEY_J, 0x4A},
    {KEY_K, 0x4B},
    {KEY_L, 0x4C},
    {KEY_M, 0x4D},
    {KEY_N, 0x4E},
    {KEY_O, 0x4F},
    {KEY_P, 0x50},
    {KEY_Q, 0x51},
    {KEY_R, 0x52},
    {KEY_S, 0x53},
    {KEY_T, 0x54},
    {KEY_U, 0x55},
    {KEY_V, 0x56},
    {KEY_W, 0x57},
    {KEY_X, 0x58},
    {KEY_Y, 0x59},
    {KEY_Z, 0x5A},
    {KEY_LEFTMETA, 0x5B},
    {KEY_RIGHTMETA, 0x5C},
    {KEY_KP0, 0x60},
    {KEY_KP1, 0x61},
    {KEY_KP2, 0x62},
    {KEY_KP3, 0x63},
    {KEY_KP4, 0x64},
    {KEY_KP5, 0x65},
    {KEY_KP6, 0x66},
    {KEY_KP7, 0x67},
    {KEY_KP8, 0x68},
    {KEY_KP9, 0x69},
    {KEY_KPASTERISK, 0x6A},
    {KEY_KPPLUS, 0x6B},
    {KEY_KPMINUS, 0x6D},
    {KEY_KPDOT, 0x6E},
    {KEY_KPSLASH, 0x6F},
    {KEY_F1, 0x70},
    {KEY_F2, 0x71},
    {KEY_F3, 0x72},
    {KEY_F4, 0x73},
    {KEY_F5, 0x74},
    {KEY_F6, 0x75},
    {KEY_F7, 0x76},
    {KEY_F8, 0x77},
    {KEY_F9, 0x78},
    {KEY_F10, 0x79},
    {KEY_F11, 0x7A},
    {KEY_F12, 0x7B},
    {KEY_NUMLOCK, 0x90},
    {KEY_SCROLLLOCK, 0x91},
    {KEY_LEFTSHIFT, 0xA0},
    {KEY_RIGHTSHIFT, 0xA1},
    {KEY_LEFTCTRL, 0xA2},
    {KEY_RIGHTCTRL, 0xA3},
    {KEY_LEFTALT, 0xA4},
    {KEY_RIGHTALT, 0xA5},
    {KEY_SEMICOLON, 0xBA},
    {KEY_EQUAL, 0xBB},
    {KEY_COMMA, 0xBC},
    {KEY_MINUS, 0xBD},
    {KEY_DOT, 0xBE},
    {KEY_SLASH, 0xBF},
    {KEY_GRAVE, 0xC0},
    {KEY_LEFTBRACE, 0xDB},
    {KEY_BACKSLASH, 0xDC},
    {KEY_RIGHTBRACE, 0xDD},
    {KEY_APOSTROPHE, 0xDE},
    {KEY_102ND, 0xE2}
  };

  void update(input_raw_t *raw, uint16_t modcode, bool release, [[maybe_unused]] uint8_t flags, [[maybe_unused]] bool extended) {
    if (!raw->keyboard) {
      return;
    }

    const auto key = static_cast<short>(modcode);
    if (release) {
      (*raw->keyboard).release(key);
    } else {
      (*raw->keyboard).press(key);
    }
  }

  /**
   * @brief Decode a UTF-8 byte sequence into UTF-32 Unicode code points without Boost.Locale.
   *
   * @param utf8 Pointer to UTF-8 encoded input bytes.
   * @param size Byte length of the input sequence.
   * @return Decoded UTF-32 code point string.
   */
  std::u32string decode_utf8_to_utf32(const char *utf8, const int size) {
    std::u32string out;
    const auto *bytes = reinterpret_cast<const unsigned char *>(utf8);
    int i = 0;
    while (i < size) {
      const unsigned char c = bytes[i];
      if ((c & 0x80u) == 0) {
        out.push_back(static_cast<char32_t>(c));
        ++i;
      } else if ((c & 0xE0u) == 0xC0u && i + 1 < size && (bytes[i + 1] & 0xC0u) == 0x80u) {
        const char32_t cp = (static_cast<char32_t>(c & 0x1Fu) << 6) | static_cast<char32_t>(bytes[i + 1] & 0x3Fu);
        if (cp >= 0x80u) {
          out.push_back(cp);
        }
        i += 2;
      } else if ((c & 0xF0u) == 0xE0u && i + 2 < size && (bytes[i + 1] & 0xC0u) == 0x80u && (bytes[i + 2] & 0xC0u) == 0x80u) {
        const char32_t cp = (static_cast<char32_t>(c & 0x0Fu) << 12) |
                            (static_cast<char32_t>(bytes[i + 1] & 0x3Fu) << 6) |
                            static_cast<char32_t>(bytes[i + 2] & 0x3Fu);
        if (cp >= 0x800u && (cp < 0xD800u || cp > 0xDFFFu)) {
          out.push_back(cp);
        }
        i += 3;
      } else if ((c & 0xF8u) == 0xF0u && i + 3 < size && (bytes[i + 1] & 0xC0u) == 0x80u && (bytes[i + 2] & 0xC0u) == 0x80u && (bytes[i + 3] & 0xC0u) == 0x80u) {
        const char32_t cp = (static_cast<char32_t>(c & 0x07u) << 18) |
                            (static_cast<char32_t>(bytes[i + 1] & 0x3Fu) << 12) |
                            (static_cast<char32_t>(bytes[i + 2] & 0x3Fu) << 6) |
                            static_cast<char32_t>(bytes[i + 3] & 0x3Fu);
        if (cp >= 0x10000u && cp <= 0x10FFFFu) {
          out.push_back(cp);
        }
        i += 4;
      } else {
        ++i;
      }
    }
    return out;
  }

  void unicode(input_raw_t *raw, const char *utf8, int size) {
    if (!raw->keyboard || !utf8 || size <= 0) {
      return;
    }

    /* Decode UTF-8 directly to UTF-32 code points */
    auto utf32_str = decode_utf8_to_utf32(utf8, size);
    if (utf32_str.empty()) {
      return;
    }
    /* To HEX string */
    auto hex_unicode = to_hex(utf32_str);
    BOOST_LOG(debug) << "Unicode, typing U+"sv << hex_unicode;

    /* pressing <CTRL> + <SHIFT> + U */
    (*raw->keyboard).press(0xA2);  // LEFTCTRL
    (*raw->keyboard).press(0xA0);  // LEFTSHIFT
    (*raw->keyboard).press(0x55);  // U
    (*raw->keyboard).release(0x55);  // U

    /* input each HEX character */
    for (auto &ch : hex_unicode) {
      auto key_str = "KEY_"s + ch;
      auto keycode = libevdev_event_code_from_name(EV_KEY, key_str.c_str());
      auto wincode = key_mappings.find(static_cast<short>(keycode));
      if (keycode == -1 || wincode == key_mappings.end()) {
        BOOST_LOG(warning) << "Unicode, unable to find keycode for: "sv << ch;
      } else {
        (*raw->keyboard).press(wincode->second);
        (*raw->keyboard).release(wincode->second);
      }
    }

    /* releasing <SHIFT> and <CTRL> */
    (*raw->keyboard).release(0xA0);  // LEFTSHIFT
    (*raw->keyboard).release(0xA2);  // LEFTCTRL
  }
}  // namespace platf::keyboard
