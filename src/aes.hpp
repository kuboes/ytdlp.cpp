// Port of yt_dlp/aes.py (HEAD 2dac3f3, 2026.12.06).
// Python lists of ints are std::vector<uint8_t> here ("List"); bytes APIs
// are the same type ("Bytes"). The List functions are a literal port of the
// *native* Python path (Cryptodome.AES is None in this environment, verified
// 2026-12-06), quirks included (see aes.cpp). The *_bytes wrappers
// (aes_cbc_*_bytes, aes_gcm_decrypt_and_verify_bytes) use OpenSSL EVP since
// 2026-12-07 and match the port's observable behaviour, falling back to the
// literal port for inputs EVP cannot express (odd key/IV sizes, empty GCM
// nonce). OpenSSL is also used as a cross-check in the tests (EVP CBC).
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace ytdlp {
using Bytes = std::vector<uint8_t>;
using List = std::vector<uint8_t>;

constexpr int BLOCK_SIZE_BYTES = 16;

Bytes unpad_pkcs7(const Bytes& data);
List pkcs7_padding(const List& data);
List pad_block(const List& block, const std::string& padding_mode);

// Single-block (and, for the test_encrypt case, short) AES, literal port.
List aes_encrypt(const List& data, const List& expanded_key);
List aes_decrypt(const List& data, const List& expanded_key);

List aes_ecb_encrypt(const List& data, const List& key, const List& iv = {});
List aes_ecb_decrypt(const List& data, const List& key, const List& iv = {});
List aes_ctr_encrypt(const List& data, const List& key, const List& iv);
List aes_ctr_decrypt(const List& data, const List& key, const List& iv);
List aes_cbc_encrypt(const List& data, const List& key, const List& iv,
                     const std::string& padding_mode = "pkcs7");
List aes_cbc_decrypt(const List& data, const List& key, const List& iv);
List aes_gcm_decrypt_and_verify(const List& data, const List& key,
                                const List& tag, const List& nonce);

Bytes aes_cbc_encrypt_bytes(const Bytes& data, const Bytes& key, const Bytes& iv,
                            const std::string& padding_mode = "pkcs7");
Bytes aes_cbc_decrypt_bytes(const Bytes& data, const Bytes& key, const Bytes& iv);
Bytes aes_gcm_decrypt_and_verify_bytes(const Bytes& data, const Bytes& key,
                                       const Bytes& tag, const Bytes& nonce);

// aes_decrypt_text returns bytes in Python (despite the name).
Bytes aes_decrypt_text(const std::string& data_b64, const std::string& password,
                       int key_size_bytes);

List key_expansion(const List& data);

// Helpers exposed for tests / completeness (internal in Python, no __all__).
List xor_lists(const List& a, const List& b);
List sub_bytes(const List& data);
List sub_bytes_inv(const List& data);
List shift_rows(const List& data);
List shift_rows_inv(const List& data);
List inc_list(const List& data);
List ghash(const List& subkey, const List& data);
List block_product(const List& block_x, const List& block_y);

} // namespace ytdlp
