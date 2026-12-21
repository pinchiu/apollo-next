// clang-format off
#include <windows.h>
#include <setupapi.h>
#include <initguid.h>
#include <combaseapi.h>
#include <wrl/client.h>
#include <dxgi.h>
#include <dxgi1_6.h>
#include <highlevelmonitorconfigurationapi.h>
#include <physicalmonitorenumerationapi.h>
#include "virtual_display.h"
// clang-format on

#include <algorithm>
#include <chrono>
#include <climits>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <iostream>
#include <mutex>
#include <stop_token>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

using namespace SUDOVDA;

namespace {
  struct coordinates {
    int x;
    int y;
  };

  struct positionwidthheight {
    struct coordinates position;
    int width;
    int height;
    int modeindex;
  };

  struct coordinatesdifferences {
    struct coordinates left;
    struct coordinates right;
    struct coordinates Difference;
    struct coordinates AbsDifference;
  };

  /**
   * @brief Check whether a driver handle refers to an open device.
   *
   * @param handle Handle to validate.
   * @return True if the handle is valid.
   */
  bool is_valid_handle(HANDLE handle) {
    return handle != INVALID_HANDLE_VALUE && handle != nullptr;
  }

  /**
   * @brief Read the current display mode for a GDI device.
   *
   * @param deviceName GDI device name.
   * @param devMode Receives the current mode.
   * @return True on success.
   */
  bool getDeviceSettings(const wchar_t *deviceName, DEVMODEW &devMode) {
    devMode.dmSize = sizeof(DEVMODEW);
    return EnumDisplaySettingsW(deviceName, ENUM_CURRENT_SETTINGS, &devMode) != FALSE;
  }

  /**
   * @brief Find the DXGI adapter and target IDs for a GDI display name.
   *
   * @param displayName GDI device name.
   * @param adapterId Receives the adapter LUID.
   * @param targetId Receives the target ID.
   * @return True if the display was found.
   */
  bool findDisplayIds(const wchar_t *displayName, LUID &adapterId, uint32_t &targetId) {
    UINT32 pathCount = 0;
    UINT32 modeCount = 0;
    if (GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &pathCount, &modeCount)) {
      return false;
    }

    std::vector<DISPLAYCONFIG_PATH_INFO> paths(pathCount);
    std::vector<DISPLAYCONFIG_MODE_INFO> modes(modeCount);
    if (QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &pathCount, paths.data(), &modeCount, modes.data(), nullptr)) {
      return false;
    }

    auto path = std::find_if(paths.begin(), paths.end(), [&displayName](DISPLAYCONFIG_PATH_INFO _path) {
      DISPLAYCONFIG_PATH_SOURCE_INFO sourceInfo = _path.sourceInfo;

      DISPLAYCONFIG_SOURCE_DEVICE_NAME sourceName = {};
      sourceName.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;
      sourceName.header.size = sizeof(sourceName);
      sourceName.header.adapterId = sourceInfo.adapterId;
      sourceName.header.id = sourceInfo.id;

      if (DisplayConfigGetDeviceInfo(&sourceName.header) != ERROR_SUCCESS) {
        return false;
      }

      return std::wstring_view(displayName) == sourceName.viewGdiDeviceName;
    });

    if (path == paths.end()) {
      return false;
    }

    adapterId = path->sourceInfo.adapterId;
    targetId = path->targetInfo.id;

    return true;
  }

  /**
   * @brief Query whether HDR advanced color is active for an adapter LUID and GDI name.
   *
   * @param adapterLuid Adapter LUID.
   * @param displayName GDI device name.
   * @return True if HDR advanced color is active.
   */
  bool getDisplayHDR(const LUID &adapterLuid, const wchar_t *displayName) {
    Microsoft::WRL::ComPtr<IDXGIFactory1> dxgiFactory;
    HRESULT hr = CreateDXGIFactory1(IID_PPV_ARGS(&dxgiFactory));
    if (FAILED(hr)) {
      wprintf(L"[SUDOVDA] CreateDXGIFactory1 failed in getDisplayHDR! hr=0x%lx\n", hr);
      return false;
    }

    for (UINT adapterIdx = 0;; ++adapterIdx) {
      Microsoft::WRL::ComPtr<IDXGIAdapter1> currentAdapter;
      hr = dxgiFactory->EnumAdapters1(adapterIdx, currentAdapter.ReleaseAndGetAddressOf());

      if (hr == DXGI_ERROR_NOT_FOUND) {
        break;
      }
      if (FAILED(hr)) {
        wprintf(L"[SUDOVDA] EnumAdapters1 failed for index %u in getDisplayHDR! hr=0x%lx\n", adapterIdx, hr);
        break;
      }

      DXGI_ADAPTER_DESC1 adapterDesc;
      hr = currentAdapter->GetDesc1(&adapterDesc);
      if (FAILED(hr)) {
        wprintf(L"[SUDOVDA] GetDesc1 (Adapter) failed for index %u in getDisplayHDR! hr=0x%lx\n", adapterIdx, hr);
        continue;
      }

      if (adapterDesc.AdapterLuid.LowPart == adapterLuid.LowPart && adapterDesc.AdapterLuid.HighPart == adapterLuid.HighPart) {
        std::wstring_view displayName_view {displayName};

        for (UINT outputIdx = 0;; ++outputIdx) {
          Microsoft::WRL::ComPtr<IDXGIOutput> dxgiOutput;
          hr = currentAdapter->EnumOutputs(outputIdx, dxgiOutput.ReleaseAndGetAddressOf());

          if (hr == DXGI_ERROR_NOT_FOUND) {
            wprintf(L"[SUDOVDA] No more DXGI outputs on matched adapter for GDI name %ls.\n", displayName);
            break;
          }
          if (FAILED(hr) || !dxgiOutput) {
            continue;
          }

          DXGI_OUTPUT_DESC dxgiOutputDesc;
          hr = dxgiOutput->GetDesc(&dxgiOutputDesc);
          if (FAILED(hr)) {
            continue;
          }

          MONITORINFOEXW monitorInfoEx = {};
          monitorInfoEx.cbSize = sizeof(MONITORINFOEXW);
          if (GetMonitorInfoW(dxgiOutputDesc.Monitor, &monitorInfoEx)) {
            if (displayName_view == monitorInfoEx.szDevice) {
              wprintf(L"[SUDOVDA] Matched DXGI output GDI name: %ls\n", monitorInfoEx.szDevice);
              Microsoft::WRL::ComPtr<IDXGIOutput6> dxgiOutput6;
              hr = dxgiOutput.As(&dxgiOutput6);

              if (SUCCEEDED(hr) && dxgiOutput6) {
                DXGI_OUTPUT_DESC1 outputDesc1;
                hr = dxgiOutput6->GetDesc1(&outputDesc1);
                if (SUCCEEDED(hr)) {
                  if (outputDesc1.ColorSpace == DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020) {
                    return true;
                  }
                } else {
                  wprintf(L"[SUDOVDA] GetDesc1 (Output) failed for %ls. hr=0x%lx\n", monitorInfoEx.szDevice, hr);
                }
              } else {
                wprintf(L"[SUDOVDA] QueryInterface for IDXGIOutput6 failed for %ls. hr=0x%lx. HDR check method not available or output not capable.\n", monitorInfoEx.szDevice, hr);
              }
              return false;
            }
          } else {
            DWORD lastError = GetLastError();
            wprintf(L"[SUDOVDA] GetMonitorInfoW failed for HMONITOR 0x%p from DXGI output %ls. Error: %lu\n", dxgiOutputDesc.Monitor, dxgiOutputDesc.DeviceName, lastError);
          }
        }

        wprintf(L"[SUDOVDA] Target GDI name %ls not found among DXGI outputs of the matched adapter.\n", displayName);
        return false;
      }
    }

    wprintf(L"[SUDOVDA] Target adapter LUID {%lx-%lx} not found via DXGI.\n", adapterLuid.HighPart, adapterLuid.LowPart);
    return false;
  }

  /**
   * @brief Enable or disable HDR advanced color for an adapter LUID and target ID.
   *
   * @param adapterId Adapter LUID.
   * @param targetId Target ID.
   * @param enableAdvancedColor Whether to enable advanced color.
   * @return True on success.
   */
  bool setDisplayHDR(const LUID &adapterId, const uint32_t &targetId, bool enableAdvancedColor) {
    DISPLAYCONFIG_SET_ADVANCED_COLOR_STATE setHdrInfo = {};
    setHdrInfo.header.type = DISPLAYCONFIG_DEVICE_INFO_SET_ADVANCED_COLOR_STATE;
    setHdrInfo.header.size = sizeof(setHdrInfo);
    setHdrInfo.header.adapterId = adapterId;
    setHdrInfo.header.id = targetId;
    setHdrInfo.enableAdvancedColor = enableAdvancedColor;

    return DisplayConfigSetDeviceInfo(&setHdrInfo.header) == ERROR_SUCCESS;
  }

  /**
   * @brief Move an unconnected display's points until they touch connected display points.
   *
   * @param unknown Points of the display to move.
   * @param connected Points of the connected display.
   * @return Required movement delta.
   */
  std::vector<struct coordinates> moveToBeConnected(std::vector<struct coordinates> unknown, std::vector<struct coordinates> connected) {
    int iIndex, iIndex2;

    std::vector<struct coordinatesdifferences> differences;
    std::vector<struct coordinatesdifferences> vertical;
    std::vector<struct coordinatesdifferences> horizontal;
    std::vector<struct coordinates> moveResult;
    std::vector<struct coordinates> unknown2;

    struct coordinatesdifferences sTemp1;
    struct coordinates sNoMove;

    sNoMove.x = 0;
    sNoMove.y = 0;

    struct coordinates sDoMove;
    sDoMove.x = 0;
    sDoMove.y = 0;

    bool bCornerConnect = false;
    bool bVerticalConnect = false;
    bool bHorizontalConnect = false;

    int iCountLess;
    int iCountGreater;

    for (iIndex = 0; iIndex < connected.size(); iIndex += 1) {
      for (iIndex2 = 0; iIndex2 < unknown.size(); iIndex2 += 1) {
        sTemp1.left.x = connected[iIndex].x;
        sTemp1.left.y = connected[iIndex].y;
        sTemp1.right.x = unknown[iIndex2].x;
        sTemp1.right.y = unknown[iIndex2].y;

        sTemp1.Difference.x = sTemp1.left.x - sTemp1.right.x;
        sTemp1.Difference.y = sTemp1.left.y - sTemp1.right.y;

        sTemp1.AbsDifference.x = std::abs(sTemp1.Difference.x);
        sTemp1.AbsDifference.y = std::abs(sTemp1.Difference.y);

        differences.push_back(sTemp1);
      }
    }

    for (iIndex = 0; iIndex < differences.size(); iIndex += 1) {
      sTemp1 = differences[iIndex];
      if (sTemp1.AbsDifference.x <= 1 && sTemp1.AbsDifference.y <= 1) {
        bCornerConnect = true;
        break;
      }

      if (sTemp1.AbsDifference.x <= 1) {
        vertical.push_back(sTemp1);
      }

      if (sTemp1.AbsDifference.y <= 1) {
        horizontal.push_back(sTemp1);
      }
    }

    iCountLess = 0;
    iCountGreater = 0;
    for (iIndex = 0; iIndex < vertical.size(); iIndex += 1) {
      if (vertical[iIndex].left.y <= vertical[iIndex].right.y) {
        iCountLess += 1;
      }
      if (vertical[iIndex].left.y >= vertical[iIndex].right.y) {
        iCountGreater += 1;
      }
    }

    if (((iCountLess > 0) && (iCountGreater == 0)) || ((iCountGreater > 0) && (iCountLess == 0)) || (iCountLess == 0 && iCountGreater == 0)) {
      bVerticalConnect = false;
    } else {
      bVerticalConnect = true;
    }

    iCountLess = 0;
    iCountGreater = 0;
    for (iIndex = 0; iIndex < horizontal.size(); iIndex += 1) {
      if (horizontal[iIndex].left.x <= horizontal[iIndex].right.x) {
        iCountLess += 1;
      }
      if (horizontal[iIndex].left.x >= horizontal[iIndex].right.x) {
        iCountGreater += 1;
      }
    }
    if (((iCountLess > 0) && (iCountGreater == 0)) || ((iCountGreater > 0) && (iCountLess == 0)) || (iCountLess == 0 && iCountGreater == 0)) {
      bHorizontalConnect = false;
    } else {
      bHorizontalConnect = true;
    }

    if (bHorizontalConnect || bVerticalConnect || bCornerConnect) {
      moveResult.push_back(sNoMove);
      return moveResult;
    }

    int iShortestX = INT_MAX;
    int iShortestXIndex = -1;

    for (iIndex = 0; iIndex < differences.size(); iIndex += 1) {
      if (differences[iIndex].AbsDifference.x < iShortestX) {
        iShortestXIndex = iIndex;
        iShortestX = differences[iIndex].AbsDifference.x;
      }
    }

    if (iShortestX <= 1) {
      // X move is not required.
    } else {
      sDoMove.x = differences[iShortestXIndex].Difference.x;

      unknown2 = unknown;
      for (iIndex = 0; iIndex < unknown2.size(); iIndex += 1) {
        unknown2[iIndex].x += sDoMove.x;
      }

      std::vector<struct coordinates> moveResult2;
      moveResult2 = moveToBeConnected(unknown2, connected);

      sDoMove.y = moveResult2[0].y;

      moveResult.push_back(sDoMove);
      return moveResult;
    }

    int iShortestY = INT_MAX;
    int iShortestYIndex = -1;

    for (iIndex = 0; iIndex < differences.size(); iIndex += 1) {
      if (differences[iIndex].AbsDifference.y < iShortestY) {
        iShortestYIndex = iIndex;
        iShortestY = differences[iIndex].AbsDifference.y;
      }
    }

    if (iShortestY <= 1) {
      // Y move is not required.
    } else {
      sDoMove.y = differences[iShortestYIndex].Difference.y;
      moveResult.push_back(sDoMove);
      return moveResult;
    }
    moveResult.push_back(sNoMove);
    return moveResult;
  }

  /**
   * @brief Rearrange displays so the virtual display at index 0 sits at the lower right.
   *
   * @param displays Display geometry array; entries are owned by the caller.
   * @return Rearranged display geometry array.
   */
  std::vector<struct positionwidthheight *> rearrangeVirtualDisplayForLowerRight(std::vector<struct positionwidthheight *> displays) {
    int count = displays.size();
    std::vector<int> vConnected(count, 0);

    int changeIndex = 0;

    int imaxx = INT_MIN;
    int imaxy = INT_MIN;
    int imaxindex = -1;

    int itempx;
    int itempy;
    int itempvalid = 0;

    for (int index = 0; index < count; index++) {
      itempx = displays[index]->position.x + displays[index]->width;
      itempy = displays[index]->position.y + displays[index]->height;
      itempvalid = 1;
      if (changeIndex == index) {
        itempvalid = 0;
      }
      if (itempvalid > 0) {
        if (imaxx < itempx) {
          imaxx = itempx;
          imaxy = itempy;
          imaxindex = index;
        } else if (imaxx == itempx) {
          if (imaxy < itempy) {
            imaxy = itempy;
            imaxindex = index;
          }
        }
      }
    }

    if (imaxindex > -1) {
      for (int index = 0; index < count; index++) {
        itempvalid = 1;
        if (changeIndex == index) {
          itempvalid = 0;
        }
        if (itempvalid > 0) {
          displays[index]->position.x -= imaxx;
          displays[index]->position.y -= imaxy;
        }
      }
    }

    for (int index = 0; index < count; index++) {
      if (index == changeIndex) {
        displays[index]->position.x = 0;
        displays[index]->position.y = 0;
        vConnected[index] = 1;
      }
    }

    bool bAddedConnected;
    int connectedboxx, connectedboxy, connectedboxwidth, connectedboxheight;
    int secondboxx, secondboxy, secondboxwidth, secondboxheight, secondboxindex;

    bool bFirstTime = true;
    int xmin;
    int ymin;
    int minindexconnected;
    int minindexnonconnected;

    std::vector<struct coordinates> connectedboxpoints;
    std::vector<struct coordinates> secondboxpoints;
    struct coordinates sTempCoordinates;

    do {
      xmin = INT_MAX;
      ymin = INT_MAX;
      minindexconnected = -1;
      minindexnonconnected = -1;

      do {
        bAddedConnected = false;

        for (int index = 0; index < count; index++) {
          if (vConnected[index] == 1) {
            if (bFirstTime == false && index == changeIndex) {
              continue;
            }

            connectedboxx = displays[index]->position.x;
            connectedboxy = displays[index]->position.y;
            connectedboxwidth = displays[index]->width;
            connectedboxheight = displays[index]->height;

            connectedboxpoints.clear();

            sTempCoordinates.x = connectedboxx;
            sTempCoordinates.y = connectedboxy;
            connectedboxpoints.push_back(sTempCoordinates);

            sTempCoordinates.x = connectedboxx + connectedboxwidth;
            sTempCoordinates.y = connectedboxy;
            connectedboxpoints.push_back(sTempCoordinates);

            sTempCoordinates.x = connectedboxx;
            sTempCoordinates.y = connectedboxy + connectedboxheight;
            connectedboxpoints.push_back(sTempCoordinates);

            sTempCoordinates.x = connectedboxx + connectedboxwidth;
            sTempCoordinates.y = connectedboxy + connectedboxheight;
            connectedboxpoints.push_back(sTempCoordinates);

            for (int index2 = 0; index2 < count; index2++) {
              if (index2 == index || vConnected[index2] == 1 || index2 == changeIndex) {
                continue;
              }
              secondboxx = displays[index2]->position.x;
              secondboxy = displays[index2]->position.y;
              secondboxwidth = displays[index2]->width;
              secondboxheight = displays[index2]->height;
              secondboxindex = index2;

              secondboxpoints.clear();

              sTempCoordinates.x = secondboxx;
              sTempCoordinates.y = secondboxy;
              secondboxpoints.push_back(sTempCoordinates);

              sTempCoordinates.x = secondboxx + secondboxwidth;
              sTempCoordinates.y = secondboxy;
              secondboxpoints.push_back(sTempCoordinates);

              sTempCoordinates.x = secondboxx;
              sTempCoordinates.y = secondboxy + secondboxheight;
              secondboxpoints.push_back(sTempCoordinates);

              sTempCoordinates.x = secondboxx + secondboxwidth;
              sTempCoordinates.y = secondboxy + secondboxheight;
              secondboxpoints.push_back(sTempCoordinates);

              std::vector<struct coordinates> sToMove = moveToBeConnected(secondboxpoints, connectedboxpoints);

              if (sToMove[0].x == 0 && sToMove[0].y == 0) {
                vConnected[secondboxindex] = 1;

                bFirstTime = false;

                bAddedConnected = true;
                xmin = INT_MAX;
                ymin = INT_MAX;

                break;
              } else {
                if (index != changeIndex) {
                  if (std::abs(sToMove[0].x) < xmin) {
                    xmin = std::abs(sToMove[0].x);
                    ymin = std::abs(sToMove[0].y);
                    minindexconnected = index;
                    minindexnonconnected = index2;
                  }
                }
              }
            }
          }

          if (bAddedConnected == true) {
            break;
          }
        }
      } while (bAddedConnected == true);

      bFirstTime = false;

      if (xmin != INT_MAX || ymin != INT_MAX) {
        connectedboxx = displays[minindexconnected]->position.x;
        connectedboxy = displays[minindexconnected]->position.y;
        connectedboxwidth = displays[minindexconnected]->width;
        connectedboxheight = displays[minindexconnected]->height;

        connectedboxpoints.clear();

        sTempCoordinates.x = connectedboxx;
        sTempCoordinates.y = connectedboxy;
        connectedboxpoints.push_back(sTempCoordinates);

        sTempCoordinates.x = connectedboxx + connectedboxwidth;
        sTempCoordinates.y = connectedboxy;
        connectedboxpoints.push_back(sTempCoordinates);

        sTempCoordinates.x = connectedboxx;
        sTempCoordinates.y = connectedboxy + connectedboxheight;
        connectedboxpoints.push_back(sTempCoordinates);

        sTempCoordinates.x = connectedboxx + connectedboxwidth;
        sTempCoordinates.y = connectedboxy + connectedboxheight;
        connectedboxpoints.push_back(sTempCoordinates);

        secondboxx = displays[minindexnonconnected]->position.x;
        secondboxy = displays[minindexnonconnected]->position.y;
        secondboxwidth = displays[minindexnonconnected]->width;
        secondboxheight = displays[minindexnonconnected]->height;
        secondboxindex = minindexnonconnected;

        secondboxpoints.clear();

        sTempCoordinates.x = secondboxx;
        sTempCoordinates.y = secondboxy;
        secondboxpoints.push_back(sTempCoordinates);

        sTempCoordinates.x = secondboxx + secondboxwidth;
        sTempCoordinates.y = secondboxy;
        secondboxpoints.push_back(sTempCoordinates);

        sTempCoordinates.x = secondboxx;
        sTempCoordinates.y = secondboxy + secondboxheight;
        secondboxpoints.push_back(sTempCoordinates);

        sTempCoordinates.x = secondboxx + secondboxwidth;
        sTempCoordinates.y = secondboxy + secondboxheight;
        secondboxpoints.push_back(sTempCoordinates);

        std::vector<struct coordinates> sToMove = moveToBeConnected(secondboxpoints, connectedboxpoints);

        displays[minindexnonconnected]->position.x += sToMove[0].x;
        displays[minindexnonconnected]->position.y += sToMove[0].y;
      }
    } while (xmin != INT_MAX);

    return displays;
  }

  std::mutex g_driverMutex;
  HANDLE SUDOVDA_DRIVER_HANDLE = INVALID_HANDLE_VALUE;

  std::mutex g_pingMutex;
  std::jthread g_pingThread;
}  // namespace

namespace VDisplay {
  /**
   * @brief Stop and join the watchdog ping thread.
   */
  void stopPingThread() {
    std::jthread threadToJoin;
    {
      std::lock_guard<std::mutex> lock(g_pingMutex);
      if (!g_pingThread.joinable()) {
        return;
      }
      g_pingThread.request_stop();
      if (g_pingThread.get_id() == std::this_thread::get_id()) {
        return;
      }
      threadToJoin = std::move(g_pingThread);
    }
    // Join outside the mutex so a fail callback running on the ping thread can
    // re-enter stopPingThread()/closeVDisplayDevice() without deadlocking.
  }

  /**
   * @brief Stop the watchdog thread and close the SudoVDA driver handle.
   */
  void closeVDisplayDevice() {
    stopPingThread();

    std::lock_guard<std::mutex> lock(g_driverMutex);
    if (is_valid_handle(SUDOVDA_DRIVER_HANDLE)) {
      CloseHandle(SUDOVDA_DRIVER_HANDLE);
      SUDOVDA_DRIVER_HANDLE = INVALID_HANDLE_VALUE;
    }
  }

  /**
   * @brief Open the SudoVDA driver device and verify protocol compatibility.
   *
   * @return Driver status.
   */
  DRIVER_STATUS openVDisplayDevice() {
    closeVDisplayDevice();

    uint32_t retryInterval = 20;
    HANDLE handle = INVALID_HANDLE_VALUE;
    while (true) {
      handle = OpenDevice(&SUVDA_INTERFACE_GUID);
      if (!is_valid_handle(handle)) {
        if (retryInterval > 320) {
          printf("[SUDOVDA] Open device failed!\n");
          return DRIVER_STATUS::FAILED;
        }
        retryInterval *= 2;
        Sleep(retryInterval);
        continue;
      }

      break;
    }

    if (!CheckProtocolCompatible(handle)) {
      printf("[SUDOVDA] SUDOVDA protocol not compatible with driver!\n");
      CloseHandle(handle);
      return DRIVER_STATUS::VERSION_INCOMPATIBLE;
    }

    {
      std::lock_guard<std::mutex> lock(g_driverMutex);
      SUDOVDA_DRIVER_HANDLE = handle;
    }

    return DRIVER_STATUS::OK;
  }

  /**
   * @brief Start the driver watchdog ping thread.
   *
   * @param failCb Callback invoked when consecutive watchdog pings fail.
   * @return True if the watchdog was configured or disabled by the driver.
   */
  bool startPingThread(std::function<void()> failCb) {
    VIRTUAL_DISPLAY_GET_WATCHDOG_OUT watchdogOut = {};
    {
      std::lock_guard<std::mutex> lock(g_driverMutex);
      if (!is_valid_handle(SUDOVDA_DRIVER_HANDLE)) {
        return false;
      }
      if (GetWatchdogTimeout(SUDOVDA_DRIVER_HANDLE, watchdogOut)) {
        printf("[SUDOVDA] Watchdog: Timeout %u, Countdown %u\n", watchdogOut.Timeout, watchdogOut.Countdown);
      } else {
        printf("[SUDOVDA] Watchdog fetch failed!\n");
        return false;
      }
    }

    if (!watchdogOut.Timeout) {
      return true;
    }

    const auto sleepInterval = watchdogOut.Timeout * 1000 / 3;
    if (!sleepInterval) {
      return true;
    }

    stopPingThread();

    {
      std::lock_guard<std::mutex> lock(g_pingMutex);
      if (g_pingThread.joinable()) {
        // The current thread is the old ping thread; do not replace/join ourselves.
        return false;
      }
      g_pingThread = std::jthread([sleepInterval, failCb = std::move(failCb)](std::stop_token stopToken) {
        uint8_t fail_count = 0;
        std::mutex waitMutex;
        std::condition_variable_any waitCv;

        while (!stopToken.stop_requested()) {
          bool pingSucceeded = false;
          bool handleAvailable = false;
          {
            std::lock_guard<std::mutex> lock(g_driverMutex);
            if (is_valid_handle(SUDOVDA_DRIVER_HANDLE)) {
              handleAvailable = true;
              pingSucceeded = PingDriver(SUDOVDA_DRIVER_HANDLE);
            }
          }

          if (!handleAvailable) {
            return;
          }

          if (pingSucceeded) {
            fail_count = 0;
          } else {
            fail_count += 1;
            if (fail_count > 3) {
              failCb();
              return;
            }
          }

          std::unique_lock<std::mutex> waitLock(waitMutex);
          waitCv.wait_for(waitLock, stopToken, std::chrono::milliseconds(sleepInterval), [] {
            return false;
          });
        }
      });
    }

    return true;
  }

  /**
   * @brief Select the DXGI render adapter used for virtual displays by name.
   *
   * @param adapterName DXGI adapter description.
   * @return True on success.
   */
  bool setRenderAdapterByName(const std::wstring &adapterName) {
    {
      std::lock_guard<std::mutex> lock(g_driverMutex);
      if (!is_valid_handle(SUDOVDA_DRIVER_HANDLE)) {
        return false;
      }
    }

    Microsoft::WRL::ComPtr<IDXGIFactory1> factory;
    if (!SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&factory)))) {
      return false;
    }

    Microsoft::WRL::ComPtr<IDXGIAdapter> adapter;
    DXGI_ADAPTER_DESC desc;
    for (int i = 0; SUCCEEDED(factory->EnumAdapters(i, &adapter)); ++i) {
      if (!SUCCEEDED(adapter->GetDesc(&desc))) {
        continue;
      }

      if (std::wstring_view(desc.Description) != adapterName) {
        continue;
      }

      std::lock_guard<std::mutex> lock(g_driverMutex);
      if (!is_valid_handle(SUDOVDA_DRIVER_HANDLE)) {
        return false;
      }
      if (SetRenderAdapter(SUDOVDA_DRIVER_HANDLE, desc.AdapterLuid)) {
        return true;
      }
    }

    return false;
  }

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
  ) {
    VIRTUAL_DISPLAY_ADD_OUT output = {};
    {
      std::lock_guard<std::mutex> lock(g_driverMutex);
      if (!is_valid_handle(SUDOVDA_DRIVER_HANDLE)) {
        return std::wstring();
      }
      if (!AddVirtualDisplay(SUDOVDA_DRIVER_HANDLE, width, height, fps, guid, s_client_name, s_client_uid, output)) {
        printf("[SUDOVDA] Failed to add virtual display.\n");
        return std::wstring();
      }
    }

    uint32_t retryInterval = 20;
    wchar_t deviceName[CCHDEVICENAME] = {};
    while (!GetAddedDisplayName(output, deviceName)) {
      Sleep(retryInterval);
      if (retryInterval > 320) {
        printf("[SUDOVDA] Cannot get name for newly added virtual display!\n");
        return std::wstring();
      }
      retryInterval *= 2;
    }

    wprintf(L"[SUDOVDA] Virtual display added successfully: %ls\n", deviceName);
    printf("[SUDOVDA] Configuration: W: %u, H: %u, FPS: %u\n", width, height, fps);

    return std::wstring(deviceName);
  }

  /**
   * @brief Remove a virtual display by its stable monitor GUID.
   *
   * @param guid Monitor GUID passed to createVirtualDisplay().
   * @return True on success.
   */
  bool removeVirtualDisplay(const GUID &guid) {
    std::lock_guard<std::mutex> lock(g_driverMutex);
    if (!is_valid_handle(SUDOVDA_DRIVER_HANDLE)) {
      return false;
    }

    if (RemoveVirtualDisplay(SUDOVDA_DRIVER_HANDLE, guid)) {
      printf("[SUDOVDA] Virtual display removed successfully.\n");
      return true;
    }
    return false;
  }

  /**
   * @brief Get the GDI device name of the primary display.
   *
   * @return Primary display GDI device name, or empty if not found.
   */
  std::wstring getPrimaryDisplay() {
    DISPLAY_DEVICEW displayDevice = {};
    std::wstring primaryDeviceName;

    int deviceIndex = 0;
    while (true) {
      displayDevice.cb = sizeof(DISPLAY_DEVICEW);
      if (!EnumDisplayDevicesW(nullptr, deviceIndex, &displayDevice, 0)) {
        break;
      }
      if (displayDevice.StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE) {
        primaryDeviceName = displayDevice.DeviceName;
        break;
      }
      deviceIndex++;
    }

    return primaryDeviceName;
  }

  /**
   * @brief Make the specified display the primary display.
   *
   * @param primaryDeviceName GDI device name to make primary.
   * @return True on success.
   */
  bool setPrimaryDisplay(const wchar_t *primaryDeviceName) {
    DEVMODEW primaryDevMode {};
    if (!getDeviceSettings(primaryDeviceName, primaryDevMode)) {
      return false;
    }

    const int offset_x = primaryDevMode.dmPosition.x;
    const int offset_y = primaryDevMode.dmPosition.y;

    LONG result = DISP_CHANGE_SUCCESSFUL;

    DISPLAY_DEVICEW displayDevice = {};
    int device_index = 0;

    while (true) {
      displayDevice.cb = sizeof(DISPLAY_DEVICEW);
      if (!EnumDisplayDevicesW(nullptr, device_index, &displayDevice, 0)) {
        break;
      }
      device_index++;
      if (!(displayDevice.StateFlags & DISPLAY_DEVICE_ACTIVE)) {
        continue;
      }

      DEVMODEW devMode {};
      if (getDeviceSettings(displayDevice.DeviceName, devMode)) {
        devMode.dmPosition.x -= offset_x;
        devMode.dmPosition.y -= offset_y;
        devMode.dmFields = DM_POSITION;

        result = ChangeDisplaySettingsExW(displayDevice.DeviceName, &devMode, nullptr, CDS_UPDATEREGISTRY | CDS_NORESET, nullptr);
        if (result != DISP_CHANGE_SUCCESSFUL) {
          wprintf(L"[SUDOVDA] Changing config for display %ls failed!\n\n", displayDevice.DeviceName);
          return false;
        }
      }
    }

    primaryDevMode.dmPosition.x = 0;
    primaryDevMode.dmPosition.y = 0;
    primaryDevMode.dmFields = DM_POSITION;
    result = ChangeDisplaySettingsExW(primaryDeviceName, &primaryDevMode, nullptr, CDS_UPDATEREGISTRY | CDS_NORESET | CDS_SET_PRIMARY, nullptr);
    if (result != DISP_CHANGE_SUCCESSFUL) {
      wprintf(L"[SUDOVDA] Changing config for primary display %ls failed!\n\n", primaryDeviceName);
      return false;
    }

    wprintf(L"[SUDOVDA] Applying primary display %ls ...\n\n", primaryDeviceName);

    result = ChangeDisplaySettingsExW(nullptr, nullptr, nullptr, 0, nullptr);
    if (result != DISP_CHANGE_SUCCESSFUL) {
      wprintf(L"[SUDOVDA] Applying display config failed!\n\n");
      return false;
    }

    return true;
  }

  /**
   * @brief Query whether HDR advanced color is active for a display.
   *
   * @param displayName GDI device name.
   * @return True if HDR advanced color is active.
   */
  bool getDisplayHDRByName(const wchar_t *displayName) {
    LUID adapterId;
    uint32_t targetId;

    if (!findDisplayIds(displayName, adapterId, targetId)) {
      wprintf(L"[SUDOVDA] Failed to find display IDs for %ls!\n", displayName);
      return false;
    }

    return getDisplayHDR(adapterId, displayName);
  }

  /**
   * @brief Enable or disable HDR advanced color for a display.
   *
   * @param displayName GDI device name.
   * @param enableAdvancedColor Whether to enable advanced color.
   * @return True on success.
   */
  bool setDisplayHDRByName(const wchar_t *displayName, bool enableAdvancedColor) {
    LUID adapterId;
    uint32_t targetId;

    if (!findDisplayIds(displayName, adapterId, targetId)) {
      return false;
    }

    return setDisplayHDR(adapterId, targetId, enableAdvancedColor);
  }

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
  bool changeDisplaySettings2(const wchar_t *deviceName, int width, int height, int refresh_rate, bool apply_isolated) {
    UINT32 pathCount = 0;
    UINT32 modeCount = 0;
    if (GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &pathCount, &modeCount)) {
      wprintf(L"[SUDOVDA] Failed to query display configuration size.\n");
      return false;
    }

    std::vector<DISPLAYCONFIG_PATH_INFO> pathArray(pathCount);
    std::vector<DISPLAYCONFIG_MODE_INFO> modeArray(modeCount);
    std::vector<struct positionwidthheight *> displayArray;

    if (QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &pathCount, pathArray.data(), &modeCount, modeArray.data(), nullptr) != ERROR_SUCCESS) {
      wprintf(L"[SUDOVDA] Failed to query display configuration.\n");
      return false;
    }

    bool bVirtualDisplayAlreadyAdded = false;

    if (apply_isolated) {
      for (UINT32 i = 0; i < pathCount; i++) {
        DISPLAYCONFIG_SOURCE_DEVICE_NAME sourceName = {};
        sourceName.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;
        sourceName.header.size = sizeof(sourceName);
        sourceName.header.adapterId = pathArray[i].sourceInfo.adapterId;
        sourceName.header.id = pathArray[i].sourceInfo.id;
        bool bAtVirtualDisplay = false;

        if (DisplayConfigGetDeviceInfo(&sourceName.header) != ERROR_SUCCESS) {
          continue;
        }

        auto *sourceInfo = &pathArray[i].sourceInfo;
        auto *targetInfo = &pathArray[i].targetInfo;

        if (std::wstring_view(sourceName.viewGdiDeviceName) == std::wstring_view(deviceName)) {
          bAtVirtualDisplay = true;
        }

        for (UINT32 j = 0; j < modeCount; j++) {
          if (modeArray[j].infoType == DISPLAYCONFIG_MODE_INFO_TYPE_SOURCE && modeArray[j].adapterId.HighPart == sourceInfo->adapterId.HighPart && modeArray[j].adapterId.LowPart == sourceInfo->adapterId.LowPart && modeArray[j].id == sourceInfo->id) {
            auto *sourceMode = &modeArray[j].sourceMode;

            wprintf(L"[SUDOVDA] Current mode found: [%dx%dx%d]\n", sourceMode->width, sourceMode->height, targetInfo->refreshRate);

            auto *pCurrentElement = new struct positionwidthheight;

            pCurrentElement->position.x = modeArray[j].sourceMode.position.x;
            pCurrentElement->position.y = modeArray[j].sourceMode.position.y;
            pCurrentElement->height = modeArray[j].sourceMode.height;
            pCurrentElement->width = modeArray[j].sourceMode.width;
            pCurrentElement->modeindex = j;

            if (bAtVirtualDisplay && !bVirtualDisplayAlreadyAdded) {
              displayArray.insert(displayArray.begin() + 0, pCurrentElement);
              bVirtualDisplayAlreadyAdded = true;
            } else {
              displayArray.push_back(pCurrentElement);
            }
          }
        }
      }

      displayArray = rearrangeVirtualDisplayForLowerRight(displayArray);

      int xdifference = 0;
      int ydifference = 0;
      for (size_t iIndex = 0; iIndex < displayArray.size(); iIndex += 1) {
        if (modeArray[(displayArray[iIndex]->modeindex)].sourceMode.position.x == 0 && modeArray[(displayArray[iIndex]->modeindex)].sourceMode.position.y == 0) {
          xdifference = (displayArray[iIndex]->position.x) * -1;
          ydifference = (displayArray[iIndex]->position.y) * -1;
          break;
        }
      }

      for (size_t iIndex = 0; iIndex < displayArray.size(); iIndex += 1) {
        modeArray[(displayArray[iIndex]->modeindex)].sourceMode.position.x = displayArray[iIndex]->position.x + xdifference;
        modeArray[(displayArray[iIndex]->modeindex)].sourceMode.position.y = displayArray[iIndex]->position.y + ydifference;
        modeArray[(displayArray[iIndex]->modeindex)].sourceMode.height = displayArray[iIndex]->height;
        modeArray[(displayArray[iIndex]->modeindex)].sourceMode.width = displayArray[iIndex]->width;
      }

      if (bVirtualDisplayAlreadyAdded) {
        LONG status = SetDisplayConfig(
          pathCount,
          pathArray.data(),
          modeCount,
          modeArray.data(),
          SDC_APPLY | SDC_USE_SUPPLIED_DISPLAY_CONFIG | SDC_SAVE_TO_DATABASE
        );
        if (status != ERROR_SUCCESS) {
          wprintf(L"[SUDOVDA] Failed to apply display settings.\n");
        } else {
          wprintf(L"[SUDOVDA] Display settings updated successfully.\n");
        }
      }

      for (auto *element : displayArray) {
        delete element;
      }
      displayArray.clear();
    }

    for (UINT32 i = 0; i < pathCount; i++) {
      DISPLAYCONFIG_SOURCE_DEVICE_NAME sourceName = {};
      sourceName.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;
      sourceName.header.size = sizeof(sourceName);
      sourceName.header.adapterId = pathArray[i].sourceInfo.adapterId;
      sourceName.header.id = pathArray[i].sourceInfo.id;

      if (DisplayConfigGetDeviceInfo(&sourceName.header) != ERROR_SUCCESS) {
        continue;
      }

      auto *sourceInfo = &pathArray[i].sourceInfo;
      auto *targetInfo = &pathArray[i].targetInfo;

      if (std::wstring_view(sourceName.viewGdiDeviceName) == std::wstring_view(deviceName)) {
        wprintf(L"[SUDOVDA] Display found: %ls\n", deviceName);
        for (UINT32 j = 0; j < modeCount; j++) {
          if (modeArray[j].infoType == DISPLAYCONFIG_MODE_INFO_TYPE_SOURCE && modeArray[j].adapterId.HighPart == sourceInfo->adapterId.HighPart && modeArray[j].adapterId.LowPart == sourceInfo->adapterId.LowPart && modeArray[j].id == sourceInfo->id) {
            auto *sourceMode = &modeArray[j].sourceMode;

            wprintf(L"[SUDOVDA] Current mode found: [%dx%dx%d]\n", sourceMode->width, sourceMode->height, targetInfo->refreshRate);

            sourceMode->width = width;
            sourceMode->height = height;

            targetInfo->refreshRate = {static_cast<UINT32>(refresh_rate), 1000};

            LONG status = SetDisplayConfig(
              pathCount,
              pathArray.data(),
              modeCount,
              modeArray.data(),
              SDC_APPLY | SDC_USE_SUPPLIED_DISPLAY_CONFIG | SDC_SAVE_TO_DATABASE
            );
            if (status != ERROR_SUCCESS) {
              wprintf(L"[SUDOVDA] Failed to apply display settings.\n");
              return false;
            }
            wprintf(L"[SUDOVDA] Display settings updated successfully.\n");
            return true;
          }
        }

        wprintf(L"[SUDOVDA] Mode [%dx%dx%d] not found for display: %ls\n", width, height, refresh_rate, deviceName);
        return false;
      }
    }

    wprintf(L"[SUDOVDA] Display not found: %ls\n", deviceName);
    return false;
  }

  /**
   * @brief Change resolution and refresh rate of a display.
   *
   * @param deviceName GDI device name.
   * @param width Display width in pixels.
   * @param height Display height in pixels.
   * @param refresh_rate Refresh rate in millihertz.
   * @return True on success.
   */
  bool changeDisplaySettings(const wchar_t *deviceName, int width, int height, int refresh_rate) {
    DEVMODEW devMode = {};
    devMode.dmSize = sizeof(devMode);

    if (EnumDisplaySettingsW(deviceName, ENUM_CURRENT_SETTINGS, &devMode)) {
      DWORD targetRefreshRate = refresh_rate / 1000;
      DWORD altRefreshRate = targetRefreshRate;

      if (refresh_rate % 1000) {
        if (refresh_rate % 1000 >= 900) {
          targetRefreshRate += 1;
        } else {
          altRefreshRate += 1;
        }
      } else if (altRefreshRate > 0) {
        altRefreshRate -= 1;
      }

      wprintf(L"[SUDOVDA] Applying baseline display mode [%dx%dx%d] for %ls.\n", width, height, targetRefreshRate, deviceName);

      devMode.dmPelsWidth = width;
      devMode.dmPelsHeight = height;
      devMode.dmDisplayFrequency = targetRefreshRate;
      devMode.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT | DM_DISPLAYFREQUENCY;

      auto res = ChangeDisplaySettingsExW(deviceName, &devMode, nullptr, CDS_UPDATEREGISTRY, nullptr);

      if (res != ERROR_SUCCESS) {
        wprintf(L"[SUDOVDA] Failed to apply baseline display mode, trying alt mode: [%dx%dx%d].\n", width, height, altRefreshRate);
        devMode.dmDisplayFrequency = altRefreshRate;
        res = ChangeDisplaySettingsExW(deviceName, &devMode, nullptr, CDS_UPDATEREGISTRY, nullptr);
        if (res != ERROR_SUCCESS) {
          wprintf(L"[SUDOVDA] Failed to apply alt baseline display mode.\n");
        }
      }

      if (res == ERROR_SUCCESS) {
        wprintf(L"[SUDOVDA] Baseline display mode applied successfully.");
      }
    }

    return changeDisplaySettings2(deviceName, width, height, refresh_rate);
  }
}  // namespace VDisplay
