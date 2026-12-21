/**
 * @file tests/unit/test_apollo_process_spec.cpp
 * @brief Specification-driven tests for Apollo application lifecycle configuration,
 *        apps.json parsing, and backward compatibility with stock Sunshine apps.
 */

// test includes
#include "../tests_common.h"

// standard includes
#include <filesystem>
#include <fstream>
#include <string>

// local includes
#include <src/process.h>

namespace {
  /**
   * @brief Scoped temporary JSON file removed automatically when leaving scope.
   */
  struct temp_apps_file_t {
    std::filesystem::path path;  ///< Temporary file path on disk.

    /**
     * @brief Create a temporary apps JSON fixture file.
     *
     * @param filename Unique fixture file name under the temp directory.
     * @param content JSON text written to the file.
     */
    temp_apps_file_t(const std::string &filename, const std::string &content):
        path(std::filesystem::temp_directory_path() / filename) {
      std::ofstream out(path, std::ios::binary | std::ios::trunc);
      out << content;
    }

    ~temp_apps_file_t() {
      std::error_code ec;
      std::filesystem::remove(path, ec);
    }
  };
}  // namespace

TEST(ApolloProcessSpecTest, ContextDefaultsRemainSafeAndMoonlightCompatible) {
  const proc::ctx_t ctx {};
  EXPECT_FALSE(ctx.virtual_display);
  EXPECT_FALSE(ctx.virtual_display_primary);
  EXPECT_FALSE(ctx.use_app_identity);
  EXPECT_FALSE(ctx.per_client_app_identity);
  EXPECT_TRUE(ctx.allow_client_commands);
  EXPECT_FALSE(ctx.terminate_on_pause);
  EXPECT_EQ(ctx.scale_factor, 100);
  EXPECT_TRUE(ctx.state_cmds.empty());
  EXPECT_TRUE(ctx.idx.empty());
  EXPECT_TRUE(ctx.uuid.empty());
  EXPECT_TRUE(ctx.gamepad.empty());
}

TEST(ApolloProcessSpecTest, ParseExtractsApolloVirtualDisplayAndStateCommandFields) {
  const std::string fixture_json = R"json({
    "env": {},
    "apps": [
      {
        "name": "Virtual Game",
        "cmd": "game.exe",
        "uuid": "11111111-2222-3333-4444-555555555555",
        "gamepad": "ds4",
        "virtual-display": true,
        "virtual-display-primary": true,
        "use-app-identity": true,
        "per-client-app-identity": true,
        "allow-client-commands": false,
        "terminate-on-pause": true,
        "scale-factor": 150,
        "state-cmd": [
          {
            "do": "resume-hook",
            "undo": "pause-hook",
            "elevated": true
          },
          {
            "do": "resume-user",
            "undo": "pause-user"
          }
        ]
      },
      {
        "name": "Stock Sunshine App",
        "cmd": "desktop"
      }
    ]
  })json";

  const temp_apps_file_t fixture("apollo_next_spec_apps.json", fixture_json);
  auto parsed = proc::parse(fixture.path.string());
  ASSERT_TRUE(parsed.has_value());

  const auto &apps = parsed->get_apps();
  ASSERT_EQ(apps.size(), 2u);

  const auto &apollo_app = apps[0];
  EXPECT_EQ(apollo_app.name, "Virtual Game");
  EXPECT_EQ(apollo_app.idx, "0");
  EXPECT_EQ(apollo_app.uuid, "11111111-2222-3333-4444-555555555555");
  EXPECT_EQ(apollo_app.gamepad, "ds4");
  EXPECT_TRUE(apollo_app.virtual_display);
  EXPECT_TRUE(apollo_app.virtual_display_primary);
  EXPECT_TRUE(apollo_app.use_app_identity);
  EXPECT_TRUE(apollo_app.per_client_app_identity);
  EXPECT_FALSE(apollo_app.allow_client_commands);
  EXPECT_TRUE(apollo_app.terminate_on_pause);
  EXPECT_EQ(apollo_app.scale_factor, 150);

  ASSERT_EQ(apollo_app.state_cmds.size(), 2u);
  EXPECT_EQ(apollo_app.state_cmds[0].do_cmd, "resume-hook");
  EXPECT_EQ(apollo_app.state_cmds[0].undo_cmd, "pause-hook");
  EXPECT_TRUE(apollo_app.state_cmds[0].elevated);
  EXPECT_EQ(apollo_app.state_cmds[1].do_cmd, "resume-user");
  EXPECT_EQ(apollo_app.state_cmds[1].undo_cmd, "pause-user");
  EXPECT_FALSE(apollo_app.state_cmds[1].elevated);

  // Stock Sunshine entries omitting Apollo fields must preserve backward-compatible defaults.
  const auto &stock_app = apps[1];
  EXPECT_EQ(stock_app.name, "Stock Sunshine App");
  EXPECT_EQ(stock_app.idx, "1");
  EXPECT_FALSE(stock_app.virtual_display);
  EXPECT_FALSE(stock_app.virtual_display_primary);
  EXPECT_FALSE(stock_app.use_app_identity);
  EXPECT_FALSE(stock_app.per_client_app_identity);
  EXPECT_TRUE(stock_app.allow_client_commands);
  EXPECT_FALSE(stock_app.terminate_on_pause);
  EXPECT_EQ(stock_app.scale_factor, 100);
  EXPECT_TRUE(stock_app.state_cmds.empty());
}
