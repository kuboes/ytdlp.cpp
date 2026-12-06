#!/usr/bin/env python3
"""Generate synthetic Firefox/Chrome cookie databases for test_cookies.cpp.

Usage: gen_cookies_test_dbs.py <outdir>

Creates (fresh each run, under <outdir>):
  ff_plain/cookies.sqlite      - moz_cookies, user_version 15 (seconds expiry)
  ff_ms/cookies.sqlite         - moz_cookies, user_version 16 (ms expiry)
  ff_v99/cookies.sqlite        - moz_cookies, user_version 99 (unsupported, warn only)
  ff_containers/cookies.sqlite - moz_cookies with originAttributes + containers.json
  chrome_default/Cookies       - cookies + meta version 1, is_secure column
  chrome_v24/Cookies           - cookies + meta version 24 (hash prefix), is_secure
  chrome_secure/Cookies        - cookies + meta version 1, legacy 'secure' column

Chrome ciphertext vectors are the known vectors from test_cookies.py /
test_cookies.cpp (Linux v10 "USD" with the peanuts key, v11
"tz=Europe.London" with the empty-password key, v10 "DE" with meta 24).
Nothing here is a real browser profile; the files are test fixtures only
and are generated into a temp dir by the test, never committed.
"""
import json
import os
import shutil
import sqlite3
import sys

V10_USD = bytes.fromhex('763130' + 'cc5725cde6e69f4d2220a7b0cae407d6')
V11_TZ = bytes.fromhex('763131' + '2381103e60778f29c0b2c10df41a6cdd93fdf8f84ef2a983f1e96f0e6c565164')
V10_DE = bytes.fromhex('763130' + '1fe40e5b830ccc2a6b506920ce8d1dbb800d1109bb9e5e487994f496339f82bafea1edb9f1290037313092c82f3c9642')
V10_BAD = b'v10' + bytes.fromhex('d57c8ee89a5a2614803ea34ea580c85e')
# NB: the bad vector was verified (openssl, both v10 keys) to fail the
# lenient unpad_pkcs7 in aes.cpp: the stripped body is invalid UTF-8 for
# both the peanuts key and the empty key. All-zero / all-0xff ciphertexts
# do NOT fail: unpad returns b'' (valid UTF-8) when the last byte is 0 or
# >= block size, so they "decrypt" to an empty string.
V99 = b'v99' + b'x' * 16


def make_firefox(path, user_version, rows):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    if os.path.exists(path):
        os.remove(path)
    conn = sqlite3.connect(path)
    conn.execute('PRAGMA user_version = %d' % user_version)
    conn.execute('''CREATE TABLE moz_cookies (
        host TEXT, name TEXT, value TEXT, path TEXT,
        expiry INTEGER, isSecure INTEGER, originAttributes TEXT)''')
    conn.executemany(
        'INSERT INTO moz_cookies VALUES (?,?,?,?,?,?,?)', rows)
    conn.commit()
    conn.close()


def make_chrome(path, meta_version, secure_column, rows):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    if os.path.exists(path):
        os.remove(path)
    conn = sqlite3.connect(path)
    conn.execute('CREATE TABLE meta (key TEXT, value TEXT)')
    conn.execute('INSERT INTO meta VALUES (?, ?)', ('version', str(meta_version)))
    conn.execute('''CREATE TABLE cookies (
        host_key TEXT, name TEXT, value TEXT, encrypted_value BLOB,
        path TEXT, expires_utc INTEGER, %s INTEGER)''' % secure_column)
    conn.executemany(
        'INSERT INTO cookies VALUES (?,?,?,?,?,?,?)', rows)
    conn.commit()
    conn.close()


def main(outdir):
    if os.path.isdir(outdir):
        shutil.rmtree(outdir)
    os.makedirs(outdir)

    make_firefox(os.path.join(outdir, 'ff_plain', 'cookies.sqlite'), 15, [
        ('example.com', 'plain', 'v1', '/', 1893456000, 0, ''),
        ('.example.com', 'sec', 's1', '/acme', 1893456000, 1, ''),
        ('example.com', 'noexp', 'nx', '/', None, 0, ''),
    ])
    make_firefox(os.path.join(outdir, 'ff_ms', 'cookies.sqlite'), 16, [
        ('example.com', 'mscookie', 'm1', '/', 1893456000000, 0, ''),
    ])
    make_firefox(os.path.join(outdir, 'ff_v99', 'cookies.sqlite'), 99, [
        ('example.com', 'future', 'f1', '/', 1893456000, 0, ''),
    ])
    ff_containers = os.path.join(outdir, 'ff_containers')
    make_firefox(os.path.join(ff_containers, 'cookies.sqlite'), 15, [
        ('example.com', 'personal', 'p1', '/', 1893456000, 0, 'userContextId=1'),
        ('example.com', 'work', 'w1', '/', 1893456000, 0, 'userContextId=2'),
        ('example.com', 'plain', 'pl', '/', 1893456000, 0, ''),
        ('example.com', 'work2', 'w2', '/', 1893456000, 0,
         'userContextId=2&firstPartyDomain=example.com'),
    ])
    with open(os.path.join(ff_containers, 'containers.json'), 'w', encoding='utf8') as f:
        json.dump({'identities': [
            {'userContextId': 1, 'name': 'Personal',
             'l10nID': 'userContextPersonal.label'},
            {'userContextId': 2, 'name': 'Work',
             'l10nID': 'userContextWork.label'},
        ]}, f)

    make_chrome(os.path.join(outdir, 'chrome_default', 'Cookies'), 1, 'is_secure', [
        ('.example.com', 'plain', 'hello', b'', '/', 1893456000, 0),
        ('.example.com', 'usd', '', V10_USD, '/', 1893456000, 0),
        ('.example.com', 'tz', '', V11_TZ, '/', 1893456000, 1),
        ('.example.com', 'bad', '', V10_BAD, '/', 1893456000, 0),
        ('.example.com', 'sess', 's1', b'', '/', 0, 0),
    ])
    make_chrome(os.path.join(outdir, 'chrome_v24', 'Cookies'), 24, 'is_secure', [
        ('.example.com', 'de', '', V10_DE, '/', 1893456000, 0),
    ])
    make_chrome(os.path.join(outdir, 'chrome_secure', 'Cookies'), 1, 'secure', [
        ('.example.com', 'old', 'o1', b'', '/', 1893456000, 1),
    ])
    print('wrote test dbs to %s' % outdir)


if __name__ == '__main__':
    main(sys.argv[1])
