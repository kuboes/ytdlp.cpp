// Demo glue for ytdlp.cpp/wasm. Loads the Emscripten module, wires the
// three panels, and runs a small self-test with the same vectors as
// tests/test_aes.cpp so the page can say whether wasm matches native.
(function () {
  var statusEl = document.getElementById('status');
  var wasmSizeEl = document.getElementById('wasm-size');
  var mod = null;

  function fmtBytes(n) {
    if (n < 1024) return n + ' B';
    if (n < 1024 * 1024) return (n / 1024).toFixed(1) + ' KiB';
    return (n / 1024 / 1024).toFixed(2) + ' MiB';
  }
  function fmtEta(s) {
    if (s < 0 || !isFinite(s)) return '—';
    if (s < 60) return s.toFixed(1) + ' 秒';
    return (s / 60).toFixed(1) + ' 分';
  }
  function fmtSpeed(bps) {
    if (bps < 0 || !isFinite(bps)) return '—';
    if (bps < 1024) return bps.toFixed(0) + ' B/s';
    if (bps < 1024 * 1024) return (bps / 1024).toFixed(1) + ' KiB/s';
    return (bps / 1024 / 1024).toFixed(2) + ' MiB/s';
  }
  function setOut(el, text) { el.textContent = text; }

  // ---- self-test (same vectors as the native ctest) ----
  function selfTest() {
    var key = '20150000000000000000000000000000';
    var secret = 'Secret message goes here';
    var checks = [
      mod.aes_cbc_encrypt_hex(secret, key, key, 'pkcs7') ===
        '97922be50bc318916b79396d26b3b540e627c2962ec87588ab392d5b9e7cf1cd',
      mod.aes_cbc_decrypt_hex('97922be50bc318916b79396d26b3b540e627c2962ec87588ab392d5b9e7cf1cd', key, key).replace(/\x08+$/, '') === secret,
      mod.aes_ctr_encrypt_hex(secret, key, key) === '03c7ddd48eb3bc1a2a4fdc31122b3841696fd17ab523af08',
      mod.aes_ecb_encrypt_hex(secret, key) === 'aa865d81973e02929d1b525b5b4c2f75d326d12868de7b8194ba02aebda6d03a',
      mod.aes_gcm_decrypt_hex('153959cf35657564909c85265d141d0f2e08b454e42f17bd', key, 'e82649807249079d7d59577555403a65', key.slice(0, 24)).replace(/\x08+$/, '') === secret,
      JSON.parse(mod.webvtt_parse_json('WEBVTT\n\n00:00.000 --> 00:01.500\nHello world\n')).length === 2
    ];
    return checks.every(Boolean) ? checks.length + '/' + checks.length + ' 通過' : '失敗あり';
  }

  // ---- AES panel ----
  var modeEl = document.getElementById('aes-mode');
  var keyEl = document.getElementById('aes-key');
  var ivEl = document.getElementById('aes-iv');
  var tagEl = document.getElementById('aes-tag');
  var tagWrap = document.getElementById('aes-tag-wrap');
  var inEl = document.getElementById('aes-in');
  var outEl = document.getElementById('aes-out');
  modeEl.addEventListener('change', function () {
    tagWrap.style.display = modeEl.value === 'gcm' ? '' : 'none';
    document.getElementById('aes-enc').disabled = modeEl.value === 'gcm';
    inEl.value = modeEl.value === 'gcm'
      ? '153959cf35657564909c85265d141d0f2e08b454e42f17bd'
      : 'Secret message goes here';
  });
  function runAes(encrypt) {
    var mode = modeEl.value, key = keyEl.value.trim(), iv = ivEl.value.trim();
    try {
      var r;
      if (mode === 'cbc') r = encrypt ? mod.aes_cbc_encrypt_hex(inEl.value, key, iv, 'pkcs7') : mod.aes_cbc_decrypt_hex(inEl.value.trim(), key, iv);
      else if (mode === 'ctr') r = encrypt ? mod.aes_ctr_encrypt_hex(inEl.value, key, iv) : mod.aes_ctr_decrypt_hex(inEl.value.trim(), key, iv);
      else if (mode === 'ecb') r = encrypt ? mod.aes_ecb_encrypt_hex(inEl.value, key) : mod.aes_ecb_decrypt_hex(inEl.value.trim(), key);
      else r = mod.aes_gcm_decrypt_hex(inEl.value.trim(), key, tagEl.value.trim(), iv.slice(0, 24));
      setOut(outEl, r);
    } catch (e) { setOut(outEl, 'エラー: ' + (e && e.message ? e.message : e)); }
  }
  document.getElementById('aes-enc').addEventListener('click', function () { runAes(true); });
  document.getElementById('aes-dec').addEventListener('click', function () { runAes(false); });

  // ---- WebVTT panel ----
  var vttIn = document.getElementById('vtt-in');
  var vttOut = document.getElementById('vtt-out');
  document.getElementById('vtt-parse').addEventListener('click', function () {
    var blocks;
    try { blocks = JSON.parse(mod.webvtt_parse_json(vttIn.value)); }
    catch (e) { vttOut.innerHTML = '<output class="out">エラー: ' + (e && e.message ? e.message : e) + '</output>'; return; }
    var cues = blocks.filter(function (b) { return b.kind === 'cue'; });
    if (!cues.length) { vttOut.innerHTML = '<output class="out">キューが見つかりませんでした。ブロック数: ' + blocks.length + '</output>'; return; }
    var html = '<table><tr><th>開始</th><th>終了</th><th>テキスト</th></tr>';
    cues.forEach(function (c) {
      var text = c.text.replace(/&/g, '&amp;').replace(/</g, '&lt;').replace(/\n/g, '<br>');
      html += '<tr><td class="mono">' + c.start_ts + '</td><td class="mono">' + c.end_ts + '</td><td>' + text + '</td></tr>';
    });
    html += '</table><p class="note">ブロック ' + blocks.length + ' 件のうちキュー ' + cues.length + ' 件。時刻は 90 kHz ティックでも保持しています。</p>';
    vttOut.innerHTML = html;
  });

  // ---- Progress panel ----
  var pgTimer = null;
  document.getElementById('pg-start').addEventListener('click', function () {
    if (pgTimer) { clearInterval(pgTimer); pgTimer = null; }
    var total = parseInt(document.getElementById('pg-total').value, 10) || 0;
    var rate = parseInt(document.getElementById('pg-rate').value, 10) || 0;
    var pc = new mod.ProgressCalculator(0);
    pc.set_total(total);
    var done = 0, started = Date.now();
    var bar = document.getElementById('pg-bar');
    var downEl = document.getElementById('pg-down');
    var speedEl = document.getElementById('pg-speed');
    var etaEl = document.getElementById('pg-eta');
    var elapsedEl = document.getElementById('pg-elapsed');
    pgTimer = setInterval(function () {
      done = Math.min(total, done + rate * 0.1);
      pc.update(Math.floor(done));
      bar.style.width = (total ? (done / total * 100) : 0) + '%';
      downEl.textContent = fmtBytes(Math.floor(done)) + ' / ' + fmtBytes(total);
      speedEl.textContent = fmtSpeed(pc.speed_smooth());
      etaEl.textContent = fmtEta(pc.eta_smooth());
      elapsedEl.textContent = ((Date.now() - started) / 1000).toFixed(1) + ' 秒';
      if (done >= total) { clearInterval(pgTimer); pgTimer = null; }
    }, 100);
  });

  // ---- boot ----
  createYtdlpModule().then(function (m) {
    mod = m;
    var result = selfTest();
    var ok = result.indexOf('失敗') === -1;
    statusEl.innerHTML = ok
      ? 'wasm 読み込み済み。自己テスト <b>' + result + '</b>（ネイティブの ctest と同じベクタ）'
      : 'wasm 読み込み済み。自己テスト <b class="bad">' + result + '</b>';
    fetch('ytdlp.wasm').then(function (r) {
      wasmSizeEl.textContent = 'ytdlp.wasm ' + fmtBytes(+r.headers.get('content-length') || 0);
    }).catch(function () { wasmSizeEl.textContent = 'ytdlp.wasm —'; });
  }).catch(function (e) {
    statusEl.innerHTML = 'wasm の読み込みに失敗しました: <b class="bad">' + (e && e.message ? e.message : e) + '</b>';
  });
})();
