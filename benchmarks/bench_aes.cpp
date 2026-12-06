// AES throughput benchmark (not a test; not registered with ctest).
// CBC/CTR/ECB/GCM over 1 MiB and 16 MiB, median of 3 runs.
// CTR/ECB have no *_bytes API (aes.hpp declares only CBC/GCM bytes),
// so the List versions are timed here; List == Bytes == vector<uint8_t>.
// GCM has decrypt-and-verify only (no encrypt in the port); test
// ciphertext+tag are produced once with EVP AES-GCM in setup.
#include "../src/aes.hpp"
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <openssl/evp.h>
#include <random>

using namespace ytdlp;

static double median3(double a, double b, double c) {
    double v[3] = {a, b, c};
    std::sort(v, v + 3);
    return v[1];
}

template <typename F>
static double time_it(F&& f, int runs = 3) {
    double t[3];
    for (int i = 0; i < runs; ++i) {
        auto s = std::chrono::steady_clock::now();
        f();
        auto e = std::chrono::steady_clock::now();
        t[i] = std::chrono::duration<double>(e - s).count();
    }
    return median3(t[0], t[1], t[2]);
}

int main() {
    std::mt19937_64 rng(0xC0FFEE); // fixed seed: same input every run
    Bytes key(32), iv(16), nonce(12);
    for (auto& b : key) b = (uint8_t)rng();
    for (auto& b : iv) b = (uint8_t)rng();
    for (auto& b : nonce) b = (uint8_t)rng();

    for (size_t size : {(size_t)1 << 20, (size_t)16 << 20}) {
        Bytes plain(size), cipher_cbc, cipher_gcm;
        Bytes tag_gcm(16);
        for (auto& b : plain) b = (uint8_t)rng();

        // Warmup + fixture ciphertexts (not timed).
        cipher_cbc = aes_cbc_encrypt_bytes(plain, key, iv);
        { // EVP AES-256-GCM encrypt for the GCM fixture
            EVP_CIPHER_CTX* ctx = EVP_CIPHER_CTX_new();
            EVP_EncryptInit_ex(ctx, EVP_aes_256_gcm(), nullptr, nullptr, nullptr);
            EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_SET_IVLEN, (int)nonce.size(), nullptr);
            EVP_EncryptInit_ex(ctx, nullptr, nullptr, key.data(), nonce.data());
            cipher_gcm.resize(size);
            int outlen = 0;
            EVP_EncryptUpdate(ctx, cipher_gcm.data(), &outlen, plain.data(), (int)size);
            EVP_EncryptFinal_ex(ctx, cipher_gcm.data() + outlen, &outlen);
            EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_GET_TAG, 16, tag_gcm.data());
            EVP_CIPHER_CTX_free(ctx);
        }
        // Sanity: GCM fixture must verify before timing.
        (void)aes_gcm_decrypt_and_verify_bytes(cipher_gcm, key, tag_gcm, nonce);

        double mb = (double)size / (1024.0 * 1024.0);
        auto report = [&](const char* name, double sec) {
            std::printf("%-28s %5.1f MiB  %8.2f MB/s\n", name, mb, mb / sec);
        };
        std::printf("== %zu MiB ==\n", size >> 20);
        { Bytes out; report("cbc_encrypt_bytes", time_it([&] { out = aes_cbc_encrypt_bytes(plain, key, iv); })); }
        { Bytes out; report("cbc_decrypt_bytes", time_it([&] { out = aes_cbc_decrypt_bytes(cipher_cbc, key, iv); })); }
        { List out; report("ctr_encrypt (list)", time_it([&] { out = aes_ctr_encrypt(plain, key, iv); })); }
        { List out; report("ctr_decrypt (list)", time_it([&] { out = aes_ctr_decrypt(cipher_cbc, key, iv); })); }
        { List out; report("ecb_encrypt (list)", time_it([&] { out = aes_ecb_encrypt(plain, key); })); }
        { List out; report("ecb_decrypt (list)", time_it([&] { out = aes_ecb_decrypt(cipher_cbc, key); })); }
        { Bytes out; report("gcm_decrypt_verify_bytes", time_it([&] { out = aes_gcm_decrypt_and_verify_bytes(cipher_gcm, key, tag_gcm, nonce); })); }
    }
    return 0;
}
