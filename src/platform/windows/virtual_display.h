#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>
#include <windows.h>

#ifndef FILE_DEVICE_UNKNOWN
  /**
   * @def FILE_DEVICE_UNKNOWN
   * @brief Device type used by SudoVDA IOCTL codes when not provided by Windows headers.
   */
  #define FILE_DEVICE_UNKNOWN 0x00000022
#endif

// clang-format off
#include <ddk/d4iface.h>
#include <ddk/d4drvif.h>
#include <sudovda/sudovda.h>
// clang-format on

/**
 * @brief SudoVDA virtual display driver client interface.
 */
namespace VDisplay {
  /**
   * @brief Result of opening and validating the SudoVDA driver device.
   */
  enum class DRIVER_STATUS {
    UNKNOWN = 1,  ///< Driver status has not been determined.
    OK = 0,  ///< Driver is available and protocol-compatible.
    FAILED = -1,  ///< Driver device could not be opened.
    VERSION_INCOMPATIBLE = -2,  ///< Driver protocol version is incompatible.
    WATCHDOG_FAILED = -3  ///< Consecutive driver watchdog pings failed.
  };

  /**
   * @brief Open the SudoVDA driver device and verify protocol compatibility.
   *
   * @return Driver status.
   */
  DRIVER_STATUS openVDisplayDevice();

  /**
   * @brief Stop the watchdog thread and close the SudoVDA driver handle.
   */
  void closeVDisplayDevice();

  /**
   * @brief Start the driver watchdog ping thread.
   *
   * @param failCb Callback invoked when consecutive watchdog pings fail.
   * @return True if the watchdog was configured or disabled by the driver.
   */
  bool startPingThread(std::function<void()> failCb);

  /**
   * @brief Stop and join the driver watchdog ping thread.
   */
  void stopPingThread();

  /**
   * @brief Select the DXGI render adapter used for virtual displays by name.
   *
   * @param adapterName DXGI adapter description.
   * @return True on success.
   */
  bool setRenderAdapterByName(const std::wstring &adapterName);

  /**
   * @brief Create a virtual display with a stable client identity.
   *
   * @param s_client_uid Client identifier used as the serial number.
   * @param s_client_name Client name used as the device name.
   * @param width Display width in pixels.
   * @param height Display height in pixels.
   * @param fps Display refresh rate in millihertz.
   * @param guid Stable monitor GUID.
   * @return GDI device name of the created display, or empty on failure.
   */
  std::wstring createVirtualDisplay(
    const char *s_client_uid,
    const char *s_client_name,
    uint32_t width,
    uint32_t height,
    uint32_t fps,
    const GUID &guid
  );

  /**
   * @brief Remove a virtual display by its stable monitor GUID.
   *
   * @param guid Monitor GUID passed to createVirtualDisplay().
   * @return True on success.
   */
  bool removeVirtualDisplay(const GUID &guid);

  /**
   * @brief Change resolution and refresh rate of a display.
   *
   * @param deviceName GDI device name.
   * @param width Display width in pixels.
   * @param height Display height in pixels.
   * @param refresh_rate Refresh rate in millihertz.
   * @return True on success.
   */
  bool changeDisplaySettings(const wchar_t *deviceName, int width, int height, int refresh_rate);

  /**
   * @brief Change display settings, optionally rearranging isolated displays.
   *
   * @param deviceName GDI device name.
   * @param width Display width in pixels.
   * @param height Display height in pixels.
   * @param refresh_rate Refresh rate in millihertz.
   * @param apply_isolated Whether to rearrange displays into an isolated lower-right layout.
   * @return True on success.
   */
  bool changeDisplaySettings2(const wchar_t *deviceName, int width, int height, int refresh_rate, bool apply_isolated = false);

  /**
   * @brief Query whether HDR advanced color is active for a display.
   *
   * @param displayName GDI device name.
   * @return True if HDR advanced color is active.
   */
  bool getDisplayHDRByName(const wchar_t *displayName);

  /**
   * @brief Enable or disable HDR advanced color for a display.
   *
   * @param displayName GDI device name.
   * @param enableAdvancedColor Whether to enable advanced color.
   * @return True on success.
   */
  bool setDisplayHDRByName(const wchar_t *displayName, bool enableAdvancedColor);

  /**
   * @brief Get the GDI device name of the primary display.
   *
   * @return Primary display GDI device name, or empty if not found.
   */
  std::wstring getPrimaryDisplay();

  /**
   * @brief Make the specified display the primary display.
   *
   * @param primaryDeviceName GDI device name to make primary.
   * @return True on success.
   */
  bool setPrimaryDisplay(const wchar_t *primaryDeviceName);
}  // namespace VDisplay

/**
 * @brief Apollo-compatible alias for the virtual display namespace.
 */
namespace VDISPLAY = VDisplay;
