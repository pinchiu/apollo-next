/**
 * @file tests/unit/test_apollo_config_and_session_spec.cpp
 * @brief Specification-driven tests for Apollo Next config options, OTP validation,
 *        Moonlight-first launch session defaults, and zero-paid-driver purity invariants.
 */

// test includes
#include "../tests_common.h"

// standard includes
#include <algorithm>
#include <cctype>
#include <filesystem>
#include <string>

// local includes
#include <src/config.h>
#include <src/crypto.h>
#include <src/file_handler.h>
#include <src/nvhttp.h>
#include <src/rtsp.h>

namespace {
  /**
   * @brief Restore modified global Apollo config options when a test exits.
   */
  struct apollo_config_guard_t {
    bool enable_pairing = config::sunshine.enable_pairing;  ///< Saved enable_pairing value.
    bool headless_mode = config::video.headless_mode;  ///< Saved headless_mode value.
    bool double_refreshrate = config::video.double_refreshrate;  ///< Saved double_refreshrate value.
    bool isolated_vdd = config::video.isolated_virtual_display_option;  ///< Saved isolated VDD flag.
    std::string fallback_mode = config::video.fallback_mode;  ///< Saved fallback_mode value.
    std::string file_apps = config::stream.file_apps;  ///< Saved apps.json path.
    std::filesystem::path temp_apps_file;  ///< Temporary apps.json created for test isolation.

    ~apollo_config_guard_t() {
      config::sunshine.enable_pairing = enable_pairing;
      config::video.headless_mode = headless_mode;
      config::video.double_refreshrate = double_refreshrate;
      config::video.isolated_virtual_display_option = isolated_vdd;
      config::video.fallback_mode = fallback_mode;
      config::stream.file_apps = file_apps;
      if (!temp_apps_file.empty()) {
        std::error_code ec;
        std::filesystem::remove(temp_apps_file, ec);
      }
    }
  };
}  // namespace

TEST(ApolloConfigAndSessionSpecTest, ApolloConfigOptionsParseAndRespectSpecDefaults) {
  apollo_config_guard_t guard {};
  guard.temp_apps_file = std::filesystem::temp_directory_path() / "apollo_spec_config_apps.json";
  ASSERT_EQ(file_handler::write_file(guard.temp_apps_file.string().c_str(), "{}"), 0);
  config::stream.file_apps = guard.temp_apps_file.string();

  config::apply_config_for_test("");

  EXPECT_TRUE(config::sunshine.enable_pairing);
  EXPECT_FALSE(config::video.headless_mode);
  EXPECT_FALSE(config::video.double_refreshrate);
  EXPECT_FALSE(config::video.isolated_virtual_display_option);
  EXPECT_EQ(config::video.fallback_mode, "1920x1080x60");

  config::apply_config_for_test(
    "enable_pairing = disabled\n"
    "headless_mode = enabled\n"
    "double_refreshrate = enabled\n"
    "isolated_virtual_display_option = enabled\n"
    "fallback_mode = 2560x1440x120\n"
  );

  EXPECT_FALSE(config::sunshine.enable_pairing);
  EXPECT_TRUE(config::video.headless_mode);
  EXPECT_TRUE(config::video.double_refreshrate);
  EXPECT_TRUE(config::video.isolated_virtual_display_option);
  EXPECT_EQ(config::video.fallback_mode, "2560x1440x120");
}

TEST(ApolloConfigAndSessionSpecTest, LaunchSessionDefaultsAreMoonlightFirst) {
  const rtsp_stream::launch_session_t session {};

  EXPECT_EQ(session.perm, crypto::PERM::_all);
  EXPECT_FALSE(session.virtual_display);
  EXPECT_FALSE(session.always_use_virtual_display);
  EXPECT_TRUE(session.display_mode.empty());
  EXPECT_EQ(session.scale_factor, 100);
  EXPECT_TRUE(session.do_cmds.empty());
  EXPECT_TRUE(session.undo_cmds.empty());
  EXPECT_TRUE(session.allow_client_commands);
}

TEST(ApolloConfigAndSessionSpecTest, OtpGenerationEnforcesMinimumPassphraseLength) {
  EXPECT_TRUE(nvhttp::request_otp("", "Moonlight").empty());
  EXPECT_TRUE(nvhttp::request_otp("a", "Moonlight").empty());
  EXPECT_TRUE(nvhttp::request_otp("ab", "Moonlight").empty());
  EXPECT_TRUE(nvhttp::request_otp("abc", "Moonlight").empty());

  const auto otp = nvhttp::request_otp("abcd", "Moonlight-PC");
  ASSERT_EQ(otp.size(), 4u);
  EXPECT_TRUE(std::all_of(otp.begin(), otp.end(), [](const unsigned char ch) {
    return std::isdigit(ch) != 0;
  }));

  const auto rotated_otp = nvhttp::request_otp("long-passphrase-1234", "Moonlight-Deck");
  ASSERT_EQ(rotated_otp.size(), 4u);
  EXPECT_TRUE(std::all_of(rotated_otp.begin(), rotated_otp.end(), [](const unsigned char ch) {
    return std::isdigit(ch) != 0;
  }));
}

TEST(ApolloConfigAndSessionSpecTest, RepositoryContainsNoPaidVirtualHidOrFeaturedRoutes) {
  const std::filesystem::path source_root {SUNSHINE_SOURCE_DIR};

  const auto lockfile = file_handler::read_file((source_root / "package-lock.cmake").string().c_str());
  ASSERT_FALSE(lockfile.empty());
  EXPECT_EQ(lockfile.find("libvirtualhid"), std::string::npos);
  EXPECT_NE(lockfile.find("inputtino"), std::string::npos);
  EXPECT_NE(lockfile.find("vigemclient"), std::string::npos);

  const auto router_js = file_handler::read_file((source_root / "src_assets/common/assets/web/router.js").string().c_str());
  ASSERT_FALSE(router_js.empty());
  EXPECT_EQ(router_js.find("Featured"), std::string::npos);

  EXPECT_FALSE(std::filesystem::exists(source_root / "src_assets/common/assets/web/Featured.vue"));
  EXPECT_FALSE(std::filesystem::exists(source_root / "src/platform/virtualhid_input.h"));
  EXPECT_FALSE(std::filesystem::exists(source_root / "src/platform/virtualhid_input.cpp"));
}
