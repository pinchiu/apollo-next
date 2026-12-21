/**
 * @file tests/unit/test_apollo_permissions_spec.cpp
 * @brief Specification-driven tests for Apollo granular client permissions,
 *        Moonlight-first defaults, and exact leaf X.509 certificate identity.
 */

// test includes
#include "../tests_common.h"

// standard includes
#include <cstdint>
#include <string>

// lib includes
#include <nlohmann/json.hpp>

// local includes
#include <src/crypto.h>

namespace {
  /**
   * @brief Cast a permission bitmask to its underlying 32-bit wire/storage representation.
   *
   * @param perm Permission value to convert.
   * @return Underlying 32-bit unsigned integer value.
   */
  constexpr std::uint32_t raw(const crypto::PERM perm) {
    return static_cast<std::uint32_t>(perm);
  }
}  // namespace

TEST(ApolloPermissionsSpecTest, BitPositionsMatchPersistedWireSpecification) {
  EXPECT_EQ(raw(crypto::PERM::_reserved), 0x00000001u);

  EXPECT_EQ(raw(crypto::PERM::_input), 0x00000100u);
  EXPECT_EQ(raw(crypto::PERM::input_controller), 0x00000100u);
  EXPECT_EQ(raw(crypto::PERM::input_touch), 0x00000200u);
  EXPECT_EQ(raw(crypto::PERM::input_pen), 0x00000400u);
  EXPECT_EQ(raw(crypto::PERM::input_mouse), 0x00000800u);
  EXPECT_EQ(raw(crypto::PERM::input_kbd), 0x00001000u);
  EXPECT_EQ(raw(crypto::PERM::_all_inputs), 0x00001F00u);

  EXPECT_EQ(raw(crypto::PERM::_operation), 0x00010000u);
  EXPECT_EQ(raw(crypto::PERM::clipboard_set), 0x00010000u);
  EXPECT_EQ(raw(crypto::PERM::clipboard_read), 0x00020000u);
  EXPECT_EQ(raw(crypto::PERM::file_upload), 0x00040000u);
  EXPECT_EQ(raw(crypto::PERM::file_dwnload), 0x00080000u);
  EXPECT_EQ(raw(crypto::PERM::server_cmd), 0x00100000u);
  EXPECT_EQ(raw(crypto::PERM::_all_operations), 0x001F0000u);
  EXPECT_EQ(raw(crypto::PERM::_all_opeiations), 0x001F0000u);

  EXPECT_EQ(raw(crypto::PERM::_action), 0x01000000u);
  EXPECT_EQ(raw(crypto::PERM::list), 0x01000000u);
  EXPECT_EQ(raw(crypto::PERM::view), 0x02000000u);
  EXPECT_EQ(raw(crypto::PERM::launch), 0x04000000u);
  EXPECT_EQ(raw(crypto::PERM::_allow_view), 0x06000000u);
  EXPECT_EQ(raw(crypto::PERM::_all_actions), 0x07000000u);

  EXPECT_EQ(raw(crypto::PERM::_no), 0x00000000u);
  EXPECT_EQ(raw(crypto::PERM::_default), 0x03000000u);
  EXPECT_EQ(raw(crypto::PERM::_all), 0x071F1F00u);
}

TEST(ApolloPermissionsSpecTest, PermissionGroupsAreMutuallyDisjoint) {
  EXPECT_TRUE(!(crypto::PERM::_all_inputs & crypto::PERM::_all_operations));
  EXPECT_TRUE(!(crypto::PERM::_all_inputs & crypto::PERM::_all_actions));
  EXPECT_TRUE(!(crypto::PERM::_all_operations & crypto::PERM::_all_actions));
  EXPECT_TRUE(!(crypto::PERM::_all & crypto::PERM::_reserved));
}

TEST(ApolloPermissionsSpecTest, BitwiseOperatorsEnforceLeastPrivilegeAndRevocation) {
  EXPECT_TRUE(!crypto::PERM::_no);
  EXPECT_FALSE(!crypto::PERM::_all);

  // Revoking keyboard input must not affect other input channels.
  const auto no_kbd = crypto::PERM::_all_inputs & ~crypto::PERM::input_kbd;
  EXPECT_TRUE(!(no_kbd & crypto::PERM::input_kbd));
  EXPECT_FALSE(!(no_kbd & crypto::PERM::input_controller));
  EXPECT_FALSE(!(no_kbd & crypto::PERM::input_mouse));
  EXPECT_FALSE(!(no_kbd & crypto::PERM::input_touch));
  EXPECT_FALSE(!(no_kbd & crypto::PERM::input_pen));

  // Revoking both view and launch must fail the _allow_view connection gate while keeping list.
  const auto list_only = crypto::PERM::_all & ~(crypto::PERM::view | crypto::PERM::launch);
  EXPECT_TRUE(!(list_only & crypto::PERM::_allow_view));
  EXPECT_FALSE(!(list_only & crypto::PERM::list));

  // Keeping either view or launch satisfies _allow_view.
  EXPECT_FALSE(!((crypto::PERM::view) &crypto::PERM::_allow_view));
  EXPECT_FALSE(!((crypto::PERM::launch) &crypto::PERM::_allow_view));
}

TEST(ApolloPermissionsSpecTest, NamedCertDefaultsAreMoonlightFirst) {
  const crypto::named_cert_t cert {};
  EXPECT_TRUE(cert.enabled);
  EXPECT_EQ(cert.perm, crypto::PERM::_all);
  EXPECT_TRUE(cert.allow_client_commands);
  EXPECT_FALSE(cert.always_use_virtual_display);
  EXPECT_FALSE(cert.enable_legacy_ordering);
  EXPECT_TRUE(cert.display_mode.empty());
  EXPECT_TRUE(cert.do_cmds.empty());
  EXPECT_TRUE(cert.undo_cmds.empty());
}

TEST(ApolloPermissionsSpecTest, CommandEntrySerializationPreservesSchema) {
  const crypto::command_entry_t elevated_entry {"/usr/bin/true --flag", true};
  const auto elevated_json = crypto::command_entry_t::serialize(elevated_entry);
  ASSERT_TRUE(elevated_json.is_object());
  ASSERT_TRUE(elevated_json.contains("cmd"));
  ASSERT_TRUE(elevated_json.contains("elevated"));
  EXPECT_TRUE(elevated_json.at("cmd").is_string());
  EXPECT_TRUE(elevated_json.at("elevated").is_boolean());
  EXPECT_EQ(elevated_json.at("cmd").get<std::string>(), "/usr/bin/true --flag");
  EXPECT_TRUE(elevated_json.at("elevated").get<bool>());

  const crypto::command_entry_t standard_entry {"echo ok", false};
  const auto standard_json = crypto::command_entry_t::serialize(standard_entry);
  EXPECT_EQ(standard_json.at("cmd").get<std::string>(), "echo ok");
  EXPECT_FALSE(standard_json.at("elevated").get<bool>());
}

TEST(ApolloPermissionsSpecTest, CertChainRequiresExactLeafIdentity) {
  const auto enrolled_creds = crypto::gen_creds("EnrolledClient", 2048);
  const auto imposter_creds = crypto::gen_creds("ImposterClient", 2048);

  crypto::cert_chain_t chain;
  chain.add(crypto::x509(enrolled_creds.x509));

  auto enrolled_x509 = crypto::x509(enrolled_creds.x509);
  auto imposter_x509 = crypto::x509(imposter_creds.x509);
  ASSERT_NE(enrolled_x509, nullptr);
  ASSERT_NE(imposter_x509, nullptr);

  EXPECT_EQ(chain.verify(enrolled_x509.get()), nullptr);
  EXPECT_NE(chain.verify(imposter_x509.get()), nullptr);
}
