// Literal port of yt_dlp/aes.py (native / no-Cryptodome path).
#include "aes.hpp"
#include "aes_tables.hpp"
#include <algorithm>
#include <cmath>
// YTDLP_NO_OPENSSL (Emscripten / wasm build): OpenSSL is not available as
// an Emscripten port, so the *_bytes wrappers fall back to the literal List
// port below. Results are identical by construction (EVP was only a speed
// optimisation); see wasm/README.md. Native builds keep EVP.
#ifndef YTDLP_NO_OPENSSL
#include <openssl/evp.h>
#endif
#include <stdexcept>

namespace ytdlp {
using namespace aes_tables;

static List slice_vec(const List& v, size_t start, size_t end) {
    if (start > v.size()) start = v.size();
    if (end > v.size()) end = v.size();
    if (end < start) end = start;
    return List(v.begin() + (long)start, v.begin() + (long)end);
}
static size_t ceil_div(size_t a, size_t b) { return (a + b - 1) / b; }
static List to_bytes_be(uint64_t x, int n) {
    List r(n, 0);
    for (int i = n - 1; i >= 0; --i) { r[(size_t)i] = (uint8_t)(x & 0xff); x >>= 8; }
    return r;
}
static int b64val(char c) {
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+') return 62; if (c == '/') return 63; return -1;
}
static Bytes b64decode(const std::string& s) {
    Bytes out; int acc = 0, nbits = 0;
    for (char c : s) {
        if (c == '=') break;
        int v = b64val(c); if (v < 0) continue;
        acc = (acc << 6) | v; nbits += 6;
        if (nbits >= 8) { nbits -= 8; out.push_back((uint8_t)((acc >> nbits) & 0xff)); }
    }
    return out;
}

List xor_lists(const List& a, const List& b) {
    List r; size_t n = std::min(a.size(), b.size()); r.reserve(n);
    for (size_t i = 0; i < n; ++i) r.push_back((uint8_t)(a[i] ^ b[i]));
    return r;
}
List sub_bytes(const List& d) { List r; for (auto x : d) r.push_back(SBOX[x]); return r; }
List sub_bytes_inv(const List& d) { List r; for (auto x : d) r.push_back(SBOX_INV[x]); return r; }
static List rotate_vec(List d) { // [*data[1:], data[0]]
    if (d.empty()) return d;
    List r(d.begin() + 1, d.end()); r.push_back(d[0]); return r;
}
static List key_schedule_core(List d, int rcon_iter) {
    d = rotate_vec(d); d = sub_bytes(d); d[0] = (uint8_t)(d[0] ^ RCON[rcon_iter]); return d;
}
List shift_rows(const List& data) {
    List r; r.reserve(16);
    for (int col = 0; col < 4; ++col) for (int row = 0; row < 4; ++row)
        r.push_back(data[(size_t)(((col + row) & 0b11) * 4 + row)]);
    return r;
}
List shift_rows_inv(const List& data) {
    List r; r.reserve(16);
    for (int col = 0; col < 4; ++col) for (int row = 0; row < 4; ++row)
        r.push_back(data[(size_t)(((col - row) & 0b11) * 4 + row)]);
    return r;
}
static List iter_mix_columns(const List& data, const uint8_t matrix[4][4]) {
    List out;
    for (int i : {0, 4, 8, 12}) {
        for (int row = 0; row < 4; ++row) {
            int mixed = 0;
            for (int j = 0; j < 4; ++j) {
                uint8_t dv = data[(size_t)(i + j)], rv = matrix[row][j];
                if (dv == 0 || rv == 0) continue;
                mixed ^= RIJNDAEL_EXP_TABLE[(RIJNDAEL_LOG_TABLE[dv] + RIJNDAEL_LOG_TABLE[rv]) % 0xFF];
            }
            out.push_back((uint8_t)mixed);
        }
    }
    return out;
}
List inc_list(const List& data) {
    List d = data;
    for (int i = (int)d.size() - 1; i >= 0; --i) {
        if (d[(size_t)i] == 255) d[(size_t)i] = 0;
        else { d[(size_t)i] = (uint8_t)(d[(size_t)i] + 1); break; }
    }
    return d;
}
static List shift_block(const List& data) {
    List out; int bit = 0;
    for (uint8_t n0 : data) {
        int n = n0; if (bit) n |= 0x100; bit = n & 1; n >>= 1; out.push_back((uint8_t)n);
    }
    return out;
}
List block_product(const List& bx, const List& by) {
    if (bx.size() != 16 || by.size() != 16)
        throw std::invalid_argument("Length of blocks need to be 16 bytes");
    List block_r(16, 0); block_r[0] = 0xE1;
    List block_v = by, block_z(16, 0);
    for (uint8_t i : bx) {
        for (int bit = 7; bit >= 0; --bit) {
            if (i & (1 << bit)) block_z = xor_lists(block_z, block_v);
            int do_xor = block_v.back() & 1;
            block_v = shift_block(block_v);
            if (do_xor) block_v = xor_lists(block_v, block_r);
        }
    }
    return block_z;
}
List ghash(const List& subkey, const List& data) {
    if (data.size() % 16) throw std::invalid_argument("Length of data should be 16 bytes");
    List last_y(16, 0);
    for (size_t i = 0; i < data.size(); i += 16)
        last_y = block_product(xor_lists(last_y, slice_vec(data, i, i + 16)), subkey);
    return last_y;
}

List key_expansion(const List& input) {
    List data = input;
    int rcon_iteration = 1;
    size_t key_size = data.size();
    size_t expanded_size = (key_size / 4 + 7) * BLOCK_SIZE_BYTES;
    auto word_at = [&](const List& d) {
        size_t start = d.size() - key_size; // data[-key_size : 4-key_size]
        return slice_vec(d, start, start + 4);
    };
    while (data.size() < expanded_size) {
        List temp = slice_vec(data, data.size() - 4, data.size());
        temp = key_schedule_core(temp, rcon_iteration++);
        List x = xor_lists(temp, word_at(data));
        data.insert(data.end(), x.begin(), x.end());
        for (int k = 0; k < 3; ++k) {
            temp = slice_vec(data, data.size() - 4, data.size());
            x = xor_lists(temp, word_at(data));
            data.insert(data.end(), x.begin(), x.end());
        }
        if (key_size == 32) {
            temp = slice_vec(data, data.size() - 4, data.size());
            temp = sub_bytes(temp);
            x = xor_lists(temp, word_at(data));
            data.insert(data.end(), x.begin(), x.end());
        }
        int reps = (key_size == 32) ? 3 : (key_size == 24) ? 2 : 0;
        for (int k = 0; k < reps; ++k) {
            temp = slice_vec(data, data.size() - 4, data.size());
            x = xor_lists(temp, word_at(data));
            data.insert(data.end(), x.begin(), x.end());
        }
    }
    return slice_vec(data, 0, expanded_size);
}

Bytes unpad_pkcs7(const Bytes& data) {
    if (data.empty()) throw std::out_of_range("unpad_pkcs7: empty data");
    uint8_t last = data.back();
    if (last == 0) return Bytes{}; // Python: data[:-0] == data[:0]
    if (last >= data.size()) return Bytes{};
    return Bytes(data.begin(), data.begin() + (long)(data.size() - last));
}
List pkcs7_padding(const List& data) {
    size_t rem = BLOCK_SIZE_BYTES - data.size() % BLOCK_SIZE_BYTES;
    List r = data; r.insert(r.end(), rem, (uint8_t)rem); return r;
}
List pad_block(const List& block_in, const std::string& mode) {
    long padding_size = (long)BLOCK_SIZE_BYTES - (long)block_in.size();
    uint8_t pb = 0; bool known = true;
    if (mode == "pkcs7") pb = (uint8_t)padding_size;
    else if (mode == "iso7816") pb = 0x00;
    else if (mode == "whitespace") pb = 0x20;
    else if (mode == "zero") pb = 0x00;
    else known = false;
    if (padding_size < 0) throw std::invalid_argument("Block size exceeded");
    if (!known) throw std::runtime_error("Padding mode " + mode + " is not implemented");
    List block = block_in;
    if (mode == "iso7816" && padding_size) { block.push_back(0x80); padding_size -= 1; }
    block.insert(block.end(), (size_t)padding_size, pb);
    return block;
}

List aes_encrypt(const List& data_in, const List& expanded_key) {
    int rounds = (int)expanded_key.size() / BLOCK_SIZE_BYTES - 1;
    List data = xor_lists(data_in, slice_vec(expanded_key, 0, 16));
    for (int i = 1; i <= rounds; ++i) {
        data = sub_bytes(data);
        data = shift_rows(data);
        if (i != rounds) data = iter_mix_columns(data, MIX_COLUMN_MATRIX);
        data = xor_lists(data, slice_vec(expanded_key, (size_t)i * 16, (size_t)(i + 1) * 16));
    }
    return data;
}
List aes_decrypt(const List& data_in, const List& expanded_key) {
    int rounds = (int)expanded_key.size() / BLOCK_SIZE_BYTES - 1;
    List data = data_in;
    for (int i = rounds; i >= 1; --i) {
        data = xor_lists(data, slice_vec(expanded_key, (size_t)i * 16, (size_t)(i + 1) * 16));
        if (i != rounds) data = iter_mix_columns(data, MIX_COLUMN_MATRIX_INV);
        data = shift_rows_inv(data);
        data = sub_bytes_inv(data);
    }
    return xor_lists(data, slice_vec(expanded_key, 0, 16));
}

List aes_ecb_encrypt(const List& data, const List& key, const List&) {
    List expanded = key_expansion(key);
    size_t bc = ceil_div(data.size(), BLOCK_SIZE_BYTES);
    List out;
    for (size_t i = 0; i < bc; ++i) {
        List block = slice_vec(data, i * 16, (i + 1) * 16);
        List e = aes_encrypt(pkcs7_padding(block), expanded);
        out.insert(out.end(), e.begin(), e.end());
    }
    return out;
}
List aes_ecb_decrypt(const List& data, const List& key, const List&) {
    List expanded = key_expansion(key);
    size_t bc = ceil_div(data.size(), BLOCK_SIZE_BYTES);
    List out;
    for (size_t i = 0; i < bc; ++i) {
        List block = slice_vec(data, i * 16, (i + 1) * 16);
        List e = aes_decrypt(block, expanded);
        out.insert(out.end(), e.begin(), e.end());
    }
    return slice_vec(out, 0, data.size());
}
List aes_ctr_encrypt(const List& data, const List& key, const List& iv) {
    List expanded = key_expansion(key);
    size_t bc = ceil_div(data.size(), BLOCK_SIZE_BYTES);
    List counter = iv, out;
    for (size_t i = 0; i < bc; ++i) {
        List counter_block = counter; counter = inc_list(counter);
        List block = slice_vec(data, i * 16, (i + 1) * 16);
        block.insert(block.end(), BLOCK_SIZE_BYTES - block.size(), 0);
        List cipher = aes_encrypt(counter_block, expanded);
        List x = xor_lists(block, cipher);
        out.insert(out.end(), x.begin(), x.end());
    }
    return slice_vec(out, 0, data.size());
}
List aes_ctr_decrypt(const List& data, const List& key, const List& iv) {
    return aes_ctr_encrypt(data, key, iv);
}
List aes_cbc_decrypt(const List& data, const List& key, const List& iv) {
    List expanded = key_expansion(key);
    size_t bc = ceil_div(data.size(), BLOCK_SIZE_BYTES);
    List out, prev = iv;
    for (size_t i = 0; i < bc; ++i) {
        List block = slice_vec(data, i * 16, (i + 1) * 16);
        block.insert(block.end(), BLOCK_SIZE_BYTES - block.size(), 0);
        List dec = aes_decrypt(block, expanded);
        List x = xor_lists(dec, prev);
        out.insert(out.end(), x.begin(), x.end());
        prev = block;
    }
    return slice_vec(out, 0, data.size());
}
List aes_cbc_encrypt(const List& data, const List& key, const List& iv,
                     const std::string& padding_mode) {
    List expanded = key_expansion(key);
    size_t bc = ceil_div(data.size(), BLOCK_SIZE_BYTES);
    List out, prev = iv;
    for (size_t i = 0; i < bc; ++i) {
        List block = slice_vec(data, i * 16, (i + 1) * 16);
        block = pad_block(block, padding_mode);
        List mixed = xor_lists(block, prev);
        List enc = aes_encrypt(mixed, expanded);
        out.insert(out.end(), enc.begin(), enc.end());
        prev = enc;
    }
    return out;
}
List aes_gcm_decrypt_and_verify(const List& data, const List& key,
                                const List& tag, const List& nonce) {
    List hash_subkey = aes_encrypt(List(16, 0), key_expansion(key));
    List j0;
    if (nonce.size() == 12) {
        j0 = nonce; j0.insert(j0.end(), {0, 0, 0, 1});
    } else {
        size_t fill = (BLOCK_SIZE_BYTES - (nonce.size() % BLOCK_SIZE_BYTES)) % BLOCK_SIZE_BYTES + 8;
        List ghash_in = nonce;
        ghash_in.insert(ghash_in.end(), fill, 0);
        List lenb = to_bytes_be(8ULL * nonce.size(), 8);
        ghash_in.insert(ghash_in.end(), lenb.begin(), lenb.end());
        j0 = ghash(hash_subkey, ghash_in);
    }
    List iv_ctr = inc_list(j0);
    List iv = iv_ctr; iv.insert(iv.end(), BLOCK_SIZE_BYTES - iv.size(), 0);
    List decrypted = aes_ctr_decrypt(data, key, iv);
    size_t pad_len = (BLOCK_SIZE_BYTES - (data.size() % BLOCK_SIZE_BYTES)) % BLOCK_SIZE_BYTES;
    List s_in = data;
    s_in.insert(s_in.end(), pad_len + 8, 0);
    List lenb = to_bytes_be(8ULL * data.size(), 8);
    s_in.insert(s_in.end(), lenb.begin(), lenb.end());
    List s_tag = ghash(hash_subkey, s_in);
    if (tag != aes_ctr_encrypt(s_tag, key, j0))
        throw std::invalid_argument("Mismatching authentication tag");
    return decrypted;
}

// *_bytes fast paths (OpenSSL EVP). The List versions stay a literal port
// of the Python fallback, quirks included; the bytes wrappers below match
// their observable behaviour (see the notes inside each one) and fall back
// to the port for inputs EVP cannot express.
#ifdef YTDLP_NO_OPENSSL
// No OpenSSL (wasm): the List port IS the reference behaviour, so the
// wrappers delegate to it directly. Same results, slower (see wasm/README).
Bytes aes_cbc_encrypt_bytes(const Bytes& d, const Bytes& k, const Bytes& iv,
                            const std::string& mode) {
    return aes_cbc_encrypt(d, k, iv, mode);
}
Bytes aes_cbc_decrypt_bytes(const Bytes& d, const Bytes& k, const Bytes& iv) {
    return aes_cbc_decrypt(d, k, iv);
}
Bytes aes_gcm_decrypt_and_verify_bytes(const Bytes& d, const Bytes& k,
                                       const Bytes& tag, const Bytes& nonce) {
    return aes_gcm_decrypt_and_verify(d, k, tag, nonce);
}
#else
static const EVP_CIPHER* cbc_cipher(size_t key_len) {
    switch (key_len) {
        case 16: return EVP_aes_128_cbc();
        case 24: return EVP_aes_192_cbc();
        case 32: return EVP_aes_256_cbc();
        default: return nullptr;
    }
}
static const EVP_CIPHER* gcm_cipher(size_t key_len) {
    switch (key_len) {
        case 16: return EVP_aes_128_gcm();
        case 24: return EVP_aes_192_gcm();
        case 32: return EVP_aes_256_gcm();
        default: return nullptr;
    }
}

Bytes aes_cbc_encrypt_bytes(const Bytes& d, const Bytes& k, const Bytes& iv,
                            const std::string& mode) {
    const EVP_CIPHER* cipher = cbc_cipher(k.size());
    // Odd key/IV sizes have Python-quirk behaviour (truncated XOR, rounds==0);
    // EVP cannot express them, so those inputs stay on the literal port.
    if (!cipher || iv.size() != BLOCK_SIZE_BYTES)
        return aes_cbc_encrypt(d, k, iv, mode);
    // pad_block() throws for an unknown mode on every block in Python, even
    // when the input is block-aligned (padding_size == 0 there); check first.
    if (mode != "pkcs7" && mode != "iso7816" && mode != "whitespace" && mode != "zero")
        throw std::runtime_error("Padding mode " + mode + " is not implemented");
    if (d.empty()) return Bytes{};
    // Python pads only the final partial block; full blocks get no padding
    // (no extra PKCS#7 block at a multiple of 16). EVP padding is off and
    // the partial tail is padded by pad_block() exactly like the port.
    Bytes buf = d;
    size_t rem = buf.size() % BLOCK_SIZE_BYTES;
    if (rem) {
        List last(buf.end() - (long)rem, buf.end());
        List padded = pad_block(last, mode);
        buf.resize(buf.size() - rem);
        buf.insert(buf.end(), padded.begin(), padded.end());
    }
    Bytes out(buf.size());
    EVP_CIPHER_CTX* ctx = EVP_CIPHER_CTX_new();
    EVP_EncryptInit_ex(ctx, cipher, nullptr, k.data(), iv.data());
    EVP_CIPHER_CTX_set_padding(ctx, 0);
    int outlen = 0, tmplen = 0;
    EVP_EncryptUpdate(ctx, out.data(), &outlen, buf.data(), (int)buf.size());
    EVP_EncryptFinal_ex(ctx, out.data() + outlen, &tmplen);
    outlen += tmplen;
    EVP_CIPHER_CTX_free(ctx);
    out.resize((size_t)outlen);
    return out;
}
Bytes aes_cbc_decrypt_bytes(const Bytes& d, const Bytes& k, const Bytes& iv) {
    const EVP_CIPHER* cipher = cbc_cipher(k.size());
    if (!cipher || iv.size() != BLOCK_SIZE_BYTES)
        return aes_cbc_decrypt(d, k, iv);
    if (d.empty()) return Bytes{};
    // Python zero-pads a short final block to 16 bytes before decrypting,
    // then truncates the output to the input length.
    Bytes buf = d;
    size_t rem = buf.size() % BLOCK_SIZE_BYTES;
    if (rem) buf.insert(buf.end(), BLOCK_SIZE_BYTES - rem, 0);
    Bytes out(buf.size());
    EVP_CIPHER_CTX* ctx = EVP_CIPHER_CTX_new();
    EVP_DecryptInit_ex(ctx, cipher, nullptr, k.data(), iv.data());
    EVP_CIPHER_CTX_set_padding(ctx, 0);
    int outlen = 0, tmplen = 0;
    EVP_DecryptUpdate(ctx, out.data(), &outlen, buf.data(), (int)buf.size());
    EVP_DecryptFinal_ex(ctx, out.data() + outlen, &tmplen);
    outlen += tmplen;
    EVP_CIPHER_CTX_free(ctx);
    out.resize(d.size());
    return out;
}
Bytes aes_gcm_decrypt_and_verify_bytes(const Bytes& d, const Bytes& k,
                                       const Bytes& tag, const Bytes& nonce) {
    const EVP_CIPHER* cipher = gcm_cipher(k.size());
    // Empty nonce: EVP rejects IVLEN 0, Python derives J0 via GHASH.
    if (!cipher || nonce.empty())
        return aes_gcm_decrypt_and_verify(d, k, tag, nonce);
    // Python compares the tag against a 16-byte computed tag, so any
    // non-16-byte tag is a mismatch by construction.
    if (tag.size() != BLOCK_SIZE_BYTES)
        throw std::invalid_argument("Mismatching authentication tag");
    Bytes out(d.size());
    EVP_CIPHER_CTX* ctx = EVP_CIPHER_CTX_new();
    EVP_DecryptInit_ex(ctx, cipher, nullptr, nullptr, nullptr);
    EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_SET_IVLEN, (int)nonce.size(), nullptr);
    EVP_DecryptInit_ex(ctx, nullptr, nullptr, k.data(), nonce.data());
    int outlen = 0, tmplen = 0;
    if (!d.empty())
        EVP_DecryptUpdate(ctx, out.data(), &outlen, d.data(), (int)d.size());
    EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_SET_TAG, (int)tag.size(),
                        const_cast<uint8_t*>(tag.data()));
    int ok = EVP_DecryptFinal_ex(ctx, out.data() + outlen, &tmplen);
    EVP_CIPHER_CTX_free(ctx);
    if (ok <= 0)
        throw std::invalid_argument("Mismatching authentication tag");
    outlen += tmplen;
    out.resize((size_t)outlen);
    return out;
}
#endif // YTDLP_NO_OPENSSL

Bytes aes_decrypt_text(const std::string& data_b64, const std::string& password,
                       int key_size_bytes) {
    Bytes data = b64decode(data_b64);
    Bytes pw(password.begin(), password.end());
    List key(pw.begin(), pw.begin() + std::min<size_t>(pw.size(), (size_t)key_size_bytes));
    if ((int)key.size() < key_size_bytes)
        key.insert(key.end(), (size_t)(key_size_bytes - (int)key.size()), 0);
    List enc = aes_encrypt(slice_vec(key, 0, 16), key_expansion(key));
    List full_key;
    for (int i = 0; i < key_size_bytes / BLOCK_SIZE_BYTES; ++i)
        full_key.insert(full_key.end(), enc.begin(), enc.end());
    List nonce(data.begin(), data.begin() + std::min<size_t>(data.size(), 8));
    List cipher(data.begin() + std::min<size_t>(data.size(), 8), data.end());
    List iv = nonce; iv.insert(iv.end(), BLOCK_SIZE_BYTES - 8, 0);
    return aes_ctr_decrypt(cipher, full_key, iv);
}

} // namespace ytdlp
