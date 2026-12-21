/**
 * @file tests/unit/test_crypto.cpp
 * @brief Test src/crypto.*.
 */
// test includes
#include "../certificate_test_utils.h"
#include "../tests_common.h"

// standard includes
#include <cstdint>
#include <memory>
#include <string_view>
#include <vector>

// lib includes
#include <nlohmann/json.hpp>
#include <openssl/x509.h>

// local includes
#include <src/crypto.h>

TEST(CryptoTest, GeneratedCredentialsExposeSubjectAndVerifySignatures) {
  constexpr std::string_view common_name = "Sunshine Test Host";
  constexpr std::string_view payload = "payload";

  auto creds = crypto::gen_creds(common_name, 2048);
  ASSERT_FALSE(creds.x509.empty());
  ASSERT_FALSE(creds.pkey.empty());

  auto cert = crypto::x509(creds.x509);
  auto pkey = crypto::pkey(creds.pkey);
  ASSERT_NE(cert.get(), nullptr);
  ASSERT_NE(pkey.get(), nullptr);

  const auto subject = X509_get_subject_name(cert.get());
  ASSERT_NE(subject, nullptr);

  const auto common_name_index = X509_NAME_get_index_by_NID(subject, NID_commonName, -1);
  ASSERT_GE(common_name_index, 0);
  const auto common_name_entry = X509_NAME_get_entry(subject, common_name_index);
  ASSERT_NE(common_name_entry, nullptr);
  const auto common_name_data = X509_NAME_ENTRY_get_data(common_name_entry);
  ASSERT_NE(common_name_data, nullptr);

  unsigned char *common_name_utf8 = nullptr;
  const auto free_common_name = util::fail_guard([&common_name_utf8] {
    OPENSSL_free(common_name_utf8);
  });
  const auto common_name_length = ASN1_STRING_to_UTF8(&common_name_utf8, common_name_data);
  ASSERT_GE(common_name_length, 0);
  ASSERT_NE(common_name_utf8, nullptr);
  const std::string_view parsed_common_name {
    reinterpret_cast<const char *>(common_name_utf8),
    static_cast<std::size_t>(common_name_length)
  };
  ASSERT_EQ(parsed_common_name, common_name);

  ASSERT_FALSE(crypto::signature(cert).empty());

  const auto signature = crypto::sign256(pkey, payload);
  ASSERT_FALSE(signature.empty());
  ASSERT_TRUE(crypto::verify256(cert, payload, {reinterpret_cast<const char *>(signature.data()), signature.size()}));
}

TEST(CryptoTest, CertificateSignaturePreservesBinaryBytes) {
  constexpr std::uint32_t key_bits = 2048;
  const auto creds = crypto::gen_creds("Sunshine Signature Test", key_bits);
  const auto cert = crypto::x509(creds.x509);
  ASSERT_NE(cert.get(), nullptr);

  const auto der_size = i2d_X509(cert.get(), nullptr);
  ASSERT_GT(der_size, 0);
  std::vector<unsigned char> der(static_cast<std::size_t>(der_size));
  auto *write_cursor = der.data();
  ASSERT_EQ(i2d_X509(cert.get(), &write_cursor), der_size);

  // The final DER field contains the RSA signature. Include every byte value,
  // including embedded NULs, to verify that extraction preserves binary data.
  constexpr std::size_t signature_size = key_bits / 8;
  ASSERT_GT(der.size(), signature_size);
  for (std::size_t i = 0; i < signature_size; ++i) {
    der[der.size() - signature_size + i] = static_cast<unsigned char>(i);
  }

  const auto *read_cursor = der.data();
  const crypto::x509_t binary_cert {d2i_X509(nullptr, &read_cursor, der_size)};
  ASSERT_NE(binary_cert.get(), nullptr);
  const std::string_view expected_signature {
    reinterpret_cast<const char *>(der.data() + der.size() - signature_size),
    signature_size
  };
  EXPECT_EQ(crypto::signature(binary_cert), expected_signature);
}

TEST(CryptoTest, CertificateChainRequiresExactPairedIdentity) {
  const auto issuer_credentials = test_utils::certificates::generate_ca_credentials();
  const auto derived_credentials = test_utils::certificates::generate_derived_leaf(issuer_credentials);
  auto paired_certificate = crypto::x509(issuer_credentials.x509);
  auto derived_certificate = crypto::x509(derived_credentials.x509);

  crypto::cert_chain_t certificate_chain;
  certificate_chain.add(crypto::x509(issuer_credentials.x509));

  EXPECT_EQ(certificate_chain.verify(paired_certificate.get()), nullptr);
  EXPECT_NE(certificate_chain.verify(derived_certificate.get()), nullptr);
}

TEST(CryptoTest, PermBitmaskValuesMatchApolloLayout) {
  using crypto::PERM;

  EXPECT_EQ(static_cast<std::uint32_t>(PERM::_reserved), 1u);
  EXPECT_EQ(static_cast<std::uint32_t>(PERM::_input), 0x00000100u);
  EXPECT_EQ(static_cast<std::uint32_t>(PERM::input_controller), 0x00000100u);
  EXPECT_EQ(static_cast<std::uint32_t>(PERM::input_touch), 0x00000200u);
  EXPECT_EQ(static_cast<std::uint32_t>(PERM::input_pen), 0x00000400u);
  EXPECT_EQ(static_cast<std::uint32_t>(PERM::input_mouse), 0x00000800u);
  EXPECT_EQ(static_cast<std::uint32_t>(PERM::input_kbd), 0x00001000u);
  EXPECT_EQ(static_cast<std::uint32_t>(PERM::_all_inputs), 0x00001F00u);

  EXPECT_EQ(static_cast<std::uint32_t>(PERM::_operation), 0x00010000u);
  EXPECT_EQ(static_cast<std::uint32_t>(PERM::clipboard_set), 0x00010000u);
  EXPECT_EQ(static_cast<std::uint32_t>(PERM::clipboard_read), 0x00020000u);
  EXPECT_EQ(static_cast<std::uint32_t>(PERM::file_upload), 0x00040000u);
  EXPECT_EQ(static_cast<std::uint32_t>(PERM::file_dwnload), 0x00080000u);
  EXPECT_EQ(static_cast<std::uint32_t>(PERM::server_cmd), 0x00100000u);
  EXPECT_EQ(static_cast<std::uint32_t>(PERM::_all_operations), 0x001F0000u);
  EXPECT_EQ(PERM::_all_opeiations, PERM::_all_operations);

  EXPECT_EQ(static_cast<std::uint32_t>(PERM::_action), 0x01000000u);
  EXPECT_EQ(static_cast<std::uint32_t>(PERM::list), 0x01000000u);
  EXPECT_EQ(static_cast<std::uint32_t>(PERM::view), 0x02000000u);
  EXPECT_EQ(static_cast<std::uint32_t>(PERM::launch), 0x04000000u);
  EXPECT_EQ(PERM::_allow_view, PERM::view | PERM::launch);
  EXPECT_EQ(static_cast<std::uint32_t>(PERM::_all_actions), 0x07000000u);

  EXPECT_EQ(PERM::_default, PERM::view | PERM::list);
  EXPECT_EQ(static_cast<std::uint32_t>(PERM::_default), 0x03000000u);
  EXPECT_EQ(static_cast<std::uint32_t>(PERM::_no), 0u);
  EXPECT_EQ(PERM::_all, PERM::_all_inputs | PERM::_all_operations | PERM::_all_actions);
  EXPECT_EQ(static_cast<std::uint32_t>(PERM::_all), 0x071F1F00u);
}

TEST(CryptoTest, PermBitmaskOperatorsCombineAndInvertPermissions) {
  using crypto::PERM;

  EXPECT_EQ(PERM::_all & PERM::_all_inputs, PERM::_all_inputs);
  EXPECT_EQ(PERM::_all & PERM::_all_operations, PERM::_all_operations);
  EXPECT_EQ(PERM::_all & PERM::_all_actions, PERM::_all_actions);
  EXPECT_EQ(PERM::_all_inputs & PERM::_all_actions, PERM::_no);
  EXPECT_EQ((PERM::input_mouse | PERM::view) & PERM::input_mouse, PERM::input_mouse);
  EXPECT_EQ((PERM::input_mouse | PERM::view) & PERM::launch, PERM::_no);

  const auto combined = PERM::clipboard_read | PERM::view | PERM::input_kbd;
  EXPECT_EQ(combined & PERM::clipboard_read, PERM::clipboard_read);
  EXPECT_EQ(combined & PERM::view, PERM::view);
  EXPECT_EQ(combined & PERM::input_kbd, PERM::input_kbd);
  EXPECT_EQ(combined & PERM::server_cmd, PERM::_no);
  EXPECT_EQ(PERM::_no | PERM::_default, PERM::_default);
  EXPECT_EQ(PERM::_default | PERM::_default, PERM::_default);
  EXPECT_EQ(PERM::_all_inputs | PERM::_all_operations | PERM::_all_actions, PERM::_all);

  EXPECT_TRUE(!PERM::_no);
  EXPECT_FALSE(!PERM::_default);
  EXPECT_FALSE(!PERM::view);

  const auto inverted_no = ~PERM::_no;
  EXPECT_EQ(static_cast<std::uint32_t>(inverted_no), ~std::uint32_t {0});
  EXPECT_FALSE(!inverted_no);
  EXPECT_EQ((~PERM::_all) & PERM::_all, PERM::_no);
  EXPECT_EQ(~(~PERM::_all), PERM::_all);
  EXPECT_EQ((~PERM::input_kbd) & PERM::input_kbd, PERM::_no);
}

TEST(CryptoTest, CommandEntrySerializeProducesJsonFields) {
  crypto::command_entry_t defaults;
  EXPECT_TRUE(defaults.cmd.empty());
  EXPECT_FALSE(defaults.elevated);

  const crypto::command_entry_t command {"echo \"hello\"\n", false};
  const auto serialized = crypto::command_entry_t::serialize(command);
  ASSERT_TRUE(serialized.is_object());
  EXPECT_EQ(serialized.size(), 2u);
  EXPECT_EQ(serialized.at("cmd"), command.cmd);
  EXPECT_EQ(serialized.at("elevated"), false);

  crypto::command_entry_t elevated;
  elevated.cmd = "systemctl restart sunshine";
  elevated.elevated = true;
  EXPECT_EQ(
    crypto::command_entry_t::serialize(elevated),
    nlohmann::json({{"cmd", "systemctl restart sunshine"}, {"elevated", true}})
  );
}

TEST(CryptoTest, NamedCertDefaultsPreserveEnabledFlagAndApolloFields) {
  crypto::named_cert_t cert;
  EXPECT_TRUE(cert.name.empty());
  EXPECT_TRUE(cert.uuid.empty());
  EXPECT_TRUE(cert.cert.empty());
  EXPECT_TRUE(cert.enabled);
  EXPECT_TRUE(cert.display_mode.empty());
  EXPECT_TRUE(cert.do_cmds.empty());
  EXPECT_TRUE(cert.undo_cmds.empty());
  EXPECT_EQ(cert.perm, crypto::PERM::_all);
  EXPECT_FALSE(cert.enable_legacy_ordering);
  EXPECT_TRUE(cert.allow_client_commands);
  EXPECT_FALSE(cert.always_use_virtual_display);

  cert.enabled = false;
  cert.name = "Steam Deck";
  cert.do_cmds.push_back({"do-cmd", false});
  cert.undo_cmds.push_back({"undo-cmd", true});

  const crypto::p_named_cert_t shared = std::make_shared<crypto::named_cert_t>(cert);
  ASSERT_NE(shared, nullptr);
  EXPECT_FALSE(shared->enabled);
  EXPECT_EQ(shared->name, "Steam Deck");
  EXPECT_EQ(shared->do_cmds.front().cmd, "do-cmd");
  EXPECT_FALSE(shared->do_cmds.front().elevated);
  EXPECT_EQ(shared->undo_cmds.front().cmd, "undo-cmd");
  EXPECT_TRUE(shared->undo_cmds.front().elevated);
}
