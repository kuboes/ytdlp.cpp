// Node verification for the wasm build: same vectors as the native
// ctest (tests/test_aes.cpp + vectors/aes_random.hpp + a WebVTT vector).
// Usage: node wasm/test_wasm.mjs   (run from cpp/, after wasm/build.sh)
import createYtdlpModule from '../web/ytdlp.js';

let passed = 0, failed = 0;
function check(name, got, want) {
  if (got === want) { passed++; }
  else { failed++; console.log(`FAIL ${name}\n  got:  ${got}\n  want: ${want}`); }
}
function throws(name, fn) {
  try { fn(); failed++; console.log(`FAIL ${name}: did not throw`); }
  catch (e) { passed++; }
}

const m = await createYtdlpModule();

const key = '20150000000000000000000000000000';
const iv = key;
const secret = 'Secret message goes here';

// test_aes.py vectors (tests/test_aes.cpp)
check('cbc decrypt', m.aes_cbc_decrypt_hex('97922be50bc318916b79396d26b3b540e627c2962ec87588ab392d5b9e7cf1cd', key, iv).replace(/\x08+$/, ''), secret);
check('cbc encrypt', m.aes_cbc_encrypt_hex(secret, key, iv, 'pkcs7'), '97922be50bc318916b79396d26b3b540e627c2962ec87588ab392d5b9e7cf1cd');
check('ctr decrypt', m.aes_ctr_decrypt_hex('03c7ddd48eb3bc1a2a4fdc31122b3841696fd17ab523af08', key, iv).replace(/\x08+$/, ''), secret);
check('ctr encrypt', m.aes_ctr_encrypt_hex(secret, key, iv), '03c7ddd48eb3bc1a2a4fdc31122b3841696fd17ab523af08');
check('ecb encrypt', m.aes_ecb_encrypt_hex(secret, key), 'aa865d81973e02929d1b525b5b4c2f75d326d12868de7b8194ba02aebda6d03a');
check('ecb decrypt', m.aes_ecb_decrypt_hex('aa865d81973e02929d1b525b5b4c2f75d326d12868de7b8194ba02aebda6d03a', key).replace(/\x08+$/, ''), secret);
check('gcm decrypt', m.aes_gcm_decrypt_hex('153959cf35657564909c85265d141d0f2e08b454e42f17bd', key, 'e82649807249079d7d59577555403a65', iv.slice(0, 24)).replace(/\x08+$/, ''), secret);
throws('gcm bad tag', () => m.aes_gcm_decrypt_hex('153959cf35657564909c85265d141d0f2e08b454e42f17bd', key, 'e72649807249079d7d59577555403a65', iv.slice(0, 24)));
check('decrypt_text 16', m.aes_decrypt_text('IBUAAAAAAAAXFZOrjYBWzVbgCc1vwqXYa3NNDeI3Tq4=', String.fromCharCode(...Buffer.from(key, 'hex')), 16), secret);
check('decrypt_text 32', m.aes_decrypt_text('IBUAAAAAAAAL5qTZeg64udDUaV+FHZmYX+WA5y6/pYM=', String.fromCharCode(...Buffer.from(key, 'hex')), 32), secret);

// vectors/aes_random.hpp — a few rows, CBC/CTR/ECB must round-trip to msg
const vectors = [
  { key: 'eac4dad97a473e1f6cc30115cc02ece5', iv: 'c2bd00a2bea899a8b7f4e0f33c4ed91d', msg: 'f6d66b392c21b9263b977d4555885165a61c4131a0ff62f8eb3f957bec0e0654ff', cbc: '266a656a3b654065c58b5e08c29148911d26ce22643dc42c0ce245ab3edd70c4b80c0f4d61daba4555d35e8d64140fb0', ctr: 'd9a31b5797db1628b114af5741aff3504c5cd9f295d8ad7979317db5f5b444a4cf', ecb: '16a07d08d90a36e68f7f06009c5444b891da1acec0b201585bdda5761fea7c66d5195df48bf167892105883241e5b6e0' },
  { key: '1c56b685904f218ba4b73c3eac3e39329f746e27af94a0c41221a84e311e2a8c', iv: '6a7391b57e760061a3b26a1b531c1536', msg: '235c91a7d3f669364024c97c83519b97', cbc: 'f360d5d136d888eee7ff2b811213c987', ctr: 'f7705b63a74aca2d4c98c95ea6767c0d', ecb: '3623fab228d5a049b9e75abf9b5e1fae' },
  { key: '428139b654ca651d7ff74be3c09bc8ac', iv: 'f78b121fb3f1ec277313342d28c5a000', msg: '9f', cbc: '1b87db30aac2a28010aebc39aea0e5ca', ctr: '89', ecb: 'd80bb8cc4f2a32cb436bce7b31298583' },
];
for (const [i, v] of vectors.entries()) {
  const pad = (hex) => {
    const n = hex.length / 2, rem = n % 16;
    if (rem === 0) return hex;
    const p = 16 - rem;
    return hex + p.toString(16).padStart(2, '0').repeat(p);
  };
  check(`vec${i} cbc enc`, m.aes_cbc_encrypt_bytes_hex(v.msg, v.key, v.iv, 'pkcs7'), v.cbc);
  check(`vec${i} cbc dec`, m.aes_cbc_decrypt_bytes_hex(v.cbc, v.key, v.iv), pad(v.msg));
  check(`vec${i} ctr enc`, m.aes_ctr_encrypt_bytes_hex(v.msg, v.key, v.iv), v.ctr);
  check(`vec${i} ctr dec`, m.aes_ctr_decrypt_bytes_hex(v.ctr, v.key, v.iv), v.msg);
  check(`vec${i} ecb enc`, m.aes_ecb_encrypt_bytes_hex(v.msg, v.key), v.ecb);
  check(`vec${i} ecb dec`, m.aes_ecb_decrypt_bytes_hex(v.ecb, v.key), pad(v.msg));
}

// WebVTT: the "simple" vector from vectors/webvtt_vectors.hpp
const frag = 'WEBVTT\n\n00:00.000 --> 00:01.500\nHello world\n\n00:02.000 --> 00:03.000\nSecond cue\n';
const blocks = JSON.parse(m.webvtt_parse_json(frag));
check('webvtt cues', blocks.filter(b => b.kind === 'cue').length, 2);
check('webvtt cue0 text', blocks[1].text, 'Hello world\n');
check('webvtt cue0 start', blocks[1].start, 0);
check('webvtt cue0 end', blocks[1].end, 135000);
check('webvtt cue0 end_ts', blocks[1].end_ts, '00:00:01.500');
check('webvtt cue1 start_ts', blocks[2].start_ts, '00:00:02.000');
check('webvtt format_ts', m.webvtt_format_ts(90000), '00:00:01.000');
throws('webvtt bad input', () => m.webvtt_parse_json('not a webvtt file at all\n\n00:00.000 --> 00:01.000\nX\n'));

// ProgressCalculator: update() takes the thread's cumulative size
// (Python semantics: delta vs last update for that thread). int64 comes
// back from Embind as BigInt, hence Number().
const pc = new m.ProgressCalculator(0);
pc.set_total(1000000);
pc.update(100000);
check('progress downloaded', Number(pc.downloaded()), 100000);
check('progress total', Number(pc.total()), 1000000);
pc.update(300000); // delta 200000 -> total 300000
check('progress downloaded 2', Number(pc.downloaded()), 300000);

console.log(`wasm: ${passed} passed, ${failed} failed`);
process.exit(failed ? 1 : 0);
