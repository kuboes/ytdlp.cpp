// Translation of yt_dlp test/test_aes.py (12 tests) + OpenSSL cross-check
// + random oracle vectors (vectors/aes_random.hpp, generated from Python).
// Oracle: Python unittest test_aes.py passes in this env (Cryptodome=None).
#include "test_common.hpp"
#include "../src/aes.hpp"
#include "../vectors/aes_random.hpp"
#include <openssl/evp.h>
#include <cstring>
using namespace ytdlp;
static std::string B2S(const Bytes& v){ return std::string(v.begin(), v.end()); }
static Bytes strip08(Bytes v){ while (!v.empty() && v.back()==0x08) v.pop_back(); return v; }

int main() {
    Bytes key = from_hex("20150000000000000000000000000000");
    Bytes iv = key;
    Bytes secret = {'S','e','c','r','e','t',' ','m','e','s','s','a','g','e',' ','g','o','e','s',' ','h','e','r','e'};

    { // test_encrypt: key is NOT expanded here; rounds==0 in Python
      Bytes msg = {'m','e','s','s','a','g','e'};
      Bytes k; for (int i=0;i<16;i++) k.push_back((uint8_t)i);
      CHECK_EQ(B2S(aes_decrypt(aes_encrypt(msg, k), k)), "message"); }

    { // test_cbc_decrypt / encrypt (list + bytes)
      Bytes data = from_hex("97922be50bc318916b79396d26b3b540e627c2962ec87588ab392d5b9e7cf1cd");
      CHECK_EQ(B2S(strip08(aes_cbc_decrypt(data, key, iv))), B2S(secret));
      CHECK_EQ(B2S(strip08(aes_cbc_decrypt_bytes(data, key, iv))), B2S(secret));
      CHECK_EQ(hex_str(aes_cbc_encrypt(secret, key, iv)), "97922be50bc318916b79396d26b3b540e627c2962ec87588ab392d5b9e7cf1cd");
      CHECK_EQ(hex_str(aes_cbc_encrypt_bytes(secret, key, iv)), "97922be50bc318916b79396d26b3b540e627c2962ec87588ab392d5b9e7cf1cd");
      // unpad_pkcs7 quirk: last byte 0x08 strips 8 bytes
      CHECK_EQ(B2S(unpad_pkcs7(aes_cbc_decrypt(data, key, iv))), B2S(secret));
    }
    { // test_ctr
      Bytes data = from_hex("03c7ddd48eb3bc1a2a4fdc31122b3841696fd17ab523af08");
      CHECK_EQ(B2S(strip08(aes_ctr_decrypt(data, key, iv))), B2S(secret));
      CHECK_EQ(hex_str(aes_ctr_encrypt(secret, key, iv)), "03c7ddd48eb3bc1a2a4fdc31122b3841696fd17ab523af08");
    }
    { // test_gcm + aligned + wrong tag
      Bytes data = from_hex("153959cf35657564909c85265d141d0f2e08b454e42f17bd");
      Bytes tag = from_hex("e82649807249079d7d59577555403a65");
      Bytes n12(iv.begin(), iv.begin()+12);
      CHECK_EQ(B2S(strip08(aes_gcm_decrypt_and_verify(data, key, tag, n12))), B2S(secret));
      CHECK_EQ(B2S(strip08(aes_gcm_decrypt_and_verify_bytes(data, key, tag, n12))), B2S(secret));
      Bytes bad = tag; bad[0] ^= 1;
      CHECK_THROWS(aes_gcm_decrypt_and_verify(data, key, bad, n12));
      Bytes data2 = from_hex("153959cf35657564909c85265d141d0f");
      Bytes tag2 = from_hex("08b19d212698d0ea527190e63bb55dd8");
      CHECK_EQ(B2S(strip08(aes_gcm_decrypt_and_verify(data2, key, tag2, n12))), B2S(secret).substr(0,16));
    }
    { // test_decrypt_text (16 and 32 byte keys)
      std::string pw = B2S(key);
      CHECK_EQ(B2S(aes_decrypt_text("IBUAAAAAAAAXFZOrjYBWzVbgCc1vwqXYa3NNDeI3Tq4=", pw, 16)), B2S(secret));
      CHECK_EQ(B2S(aes_decrypt_text("IBUAAAAAAAAL5qTZeg64udDUaV+FHZmYX+WA5y6/pYM=", pw, 32)), B2S(secret));
    }
    { // test_ecb
      CHECK_EQ(hex_str(aes_ecb_encrypt(secret, key)), "aa865d81973e02929d1b525b5b4c2f75d326d12868de7b8194ba02aebda6d03a");
      Bytes data = from_hex("aa865d81973e02929d1b525b5b4c2f75d326d12868de7b8194ba02aebda6d03a");
      CHECK_EQ(B2S(strip08(aes_ecb_decrypt(data, key, iv))), B2S(secret));
    }
    { // test_key_expansion
      auto exp = key_expansion(from_hex("4f6bdaa39e2f8cb07f5e722d9edef314"));
      CHECK_EQ(hex_str(exp), "4f6bdaa39e2f8cb07f5e722d9edef314536620a8cd49ac18b217de352cc92d218cbeddd941f771c1f3e0aff4df2982d52dadde476c5aaf869fba0072409382a7f9be824e95e42dc80a5e2dba4acdaf1d54c72698c1230b50cb7d26ea81b089f793604e94524345c4993e632e188eead9cae77b3998a43efd019a5dd31914b70ab04e1ced28ea221029707fc33064c8c9e8a6c1e9c04ce3f9e93c9c3ad95854f3b486ccdc74ca2f259df6b31f44aee7ec");
      CHECK_EQ(exp.size(), 176u);
    }
    { // test_pad_block
      Bytes block = from_hex("21a043ff");
      CHECK_EQ(hex_str(pad_block(block, "pkcs7")), "21a043ff0c0c0c0c0c0c0c0c0c0c0c0c");
      CHECK_EQ(hex_str(pad_block(block, "iso7816")), "21a043ff800000000000000000000000");
      CHECK_EQ(hex_str(pad_block(block, "whitespace")), "21a043ff202020202020202020202020");
      CHECK_EQ(hex_str(pad_block(block, "zero")), "21a043ff000000000000000000000000");
      Bytes full; for (int i=0;i<16;i++) full.push_back((uint8_t)i);
      for (auto m : {"pkcs7","iso7816","whitespace","zero"}) CHECK_EQ(hex_str(pad_block(full, m)), hex_str(full));
      CHECK_THROWS(pad_block(full, "bogus"));
      Bytes over(17, 0); CHECK_THROWS(pad_block(over, "pkcs7"));
    }
    { // OpenSSL EVP cross-check: CBC encrypt must match our (Python) CBC
      Bytes data = secret; // 24 bytes -> Python CBC pads to 32 with pkcs7
      unsigned char out[64]; int outlen = 0, tmplen = 0;
      EVP_CIPHER_CTX* ctx = EVP_CIPHER_CTX_new();
      EVP_EncryptInit_ex(ctx, EVP_aes_128_cbc(), nullptr, key.data(), iv.data());
      EVP_EncryptUpdate(ctx, out, &outlen, data.data(), (int)data.size());
      EVP_EncryptFinal_ex(ctx, out + outlen, &tmplen); outlen += tmplen;
      EVP_CIPHER_CTX_free(ctx);
      Bytes ossl(out, out + outlen);
      CHECK_EQ(hex_str(ossl), hex_str(aes_cbc_encrypt_bytes(data, key, iv)));
    }
    { // random oracle vectors
      for (auto& v : kAesVectors) {
        Bytes k = from_hex(v.key), ivv = from_hex(v.iv), msg = from_hex(v.msg);
        CHECK_EQ(hex_str(aes_cbc_encrypt(msg, k, ivv)), v.cbc);
        CHECK_EQ(hex_str(aes_ctr_encrypt(msg, k, ivv)), v.ctr);
        CHECK_EQ(hex_str(aes_ecb_encrypt(msg, k)), v.ecb);
        if (!msg.empty()) {
          CHECK_EQ(hex_str(aes_cbc_decrypt(from_hex(v.cbc), k, ivv)).substr(0, msg.size()*2), v.msg);
          CHECK_EQ(hex_str(aes_ctr_decrypt(from_hex(v.ctr), k, ivv)), v.msg);
        }
      }
    }
    return test_finish("aes");
}
