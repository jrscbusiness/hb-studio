  // ---- UX: IR AO VIVO (pre-flight), Modo Simples/Avançado and the first-run assistant ----
  const uxGet = (k, d) => { try { const v = localStorage.getItem(k); return v === null ? d : v; } catch (e) { return d; } };
  const uxSet = (k, v) => { try { localStorage.setItem(k, v); } catch (e) { /* private window: stays in memory only */ } };
  let uxMode = uxGet('hb-mode', 'simple');
  function uxApplyMode() {
    document.body.classList.toggle('simple', uxMode === 'simple');
    document.querySelectorAll('#mode-seg button').forEach(b => b.classList.toggle('on', b.dataset.mode === uxMode));
    const cur = document.querySelector('#tabs button.on');
    if (cur && getComputedStyle(cur).display === 'none') document.querySelector('#tabs button[data-v=prod]').click();   // never strand the user on a hidden tab
  }
  function uxSetMode(m) { uxMode = m; uxSet('hb-mode', m); uxApplyMode(); }
  const goTab = v => { const b = document.querySelector('#tabs button[data-v=' + v + ']'); if (b) b.click(); };

  // What is ready? Every item: {ok, level: 'ok'|'warn'|'fail', label, detail, tab}
  function uxReadiness() {
    const cams = (typeof slots !== 'undefined' ? slots : []).filter(x => x && x.k === 'dev');
    const camsOn = cams.filter(x => x.st === 'online');
    const strips = (typeof aud !== 'undefined' && aud && aud.strips) || [];
    const micOn = strips.filter(s => s.input && s.input.kind === 'device' && s.input.state === 'online');
    const micSet = strips.filter(s => s.input && s.input.kind === 'device');
    const dests = (typeof xmitList !== 'undefined' ? xmitList : []).filter(d => d.enabled && d.keySet);
    const items = [];
    items.push(dests.length ? {level: 'ok', label: 'Destino de transmissão', detail: dests.map(d => d.name || d.platform).join(', ')}
      : {level: 'fail', label: 'Destino de transmissão', detail: 'Nenhum destino pronto. Cadastre o YouTube, Facebook ou outro com a chave de transmissão.', tab: 'xmit'});
    items.push(camsOn.length ? {level: 'ok', label: 'Câmera', detail: camsOn.map(x => x.name).join(', ')}
      : {level: 'warn', label: 'Câmera', detail: cams.length ? 'A câmera está conectada mas sem sinal.' : 'Nenhuma câmera real conectada: vai ao ar a imagem de teste.', tab: 'cam'});
    items.push(micOn.length ? {level: 'ok', label: 'Áudio', detail: micOn.length + (micOn.length === 1 ? ' entrada ao vivo' : ' entradas ao vivo')}
      : {level: 'warn', label: 'Áudio', detail: micSet.length ? 'A entrada de áudio escolhida está sem sinal.' : 'Nenhuma entrada de áudio escolhida: a transmissão vai sem som.', tab: 'aud'});
    return items;
  }
  const glLive = () => Object.values(typeof xmitStatus !== 'undefined' ? xmitStatus : {}).some(s => s && s.publishing);
  const glIcon = {ok: '✔', warn: '!', fail: '✕'};
  function glRender() {
    const live = glLive(), items = uxReadiness(), box = document.getElementById('gl-items');
    box.innerHTML = '';
    const blocked = items.some(i => i.level === 'fail');
    document.getElementById('gl-title').textContent = live ? 'Você está ao vivo' : 'Pronto para entrar ao vivo?';
    if (!live) items.forEach(i => {
      const r = document.createElement('div'); r.className = 'gl-item ' + i.level;
      r.innerHTML = '<span class="gl-ic"></span><div class="gl-tx"><b></b><em></em></div>' + (i.tab ? '<button class="btn sm">RESOLVER</button>' : '');
      r.querySelector('.gl-ic').textContent = glIcon[i.level];
      r.querySelector('b').textContent = i.label; r.querySelector('em').textContent = i.detail;
      const fix = r.querySelector('button'); if (fix) fix.onclick = () => { glClose(); goTab(i.tab); };
      box.appendChild(r);
    });
    document.getElementById('gl-note').textContent = live ? 'A transmissão está no ar. Para parar, use o botão abaixo.'
      : blocked ? 'Falta um item obrigatório (✕). Clique em RESOLVER.' : items.some(i => i.level === 'warn') ? 'Há avisos (!). Você pode iniciar mesmo assim.' : 'Tudo certo.';
    const go = document.getElementById('gl-go');
    go.disabled = !live && blocked;
    go.textContent = live ? 'ENCERRAR TRANSMISSÃO' : items.some(i => i.level === 'warn') ? 'INICIAR MESMO ASSIM' : 'INICIAR TRANSMISSÃO';
    document.getElementById('golive-btn').classList.toggle('on', live);
    document.querySelector('#golive-btn span').textContent = live ? 'AO VIVO' : 'IR AO VIVO';
  }
  const glClose = () => document.getElementById('golivemodal').classList.remove('on');
  document.getElementById('golive-btn').onclick = () => { glRender(); document.getElementById('golivemodal').classList.add('on'); };
  document.getElementById('gl-cancel').onclick = glClose;
  document.getElementById('gl-x').onclick = glClose;
  document.getElementById('gl-go').onclick = () => { send(glLive() ? 'xmitstopall' : 'xmitstartall'); glClose(); };
  setInterval(() => { if (document.getElementById('golivemodal').classList.contains('on')) glRender(); else document.querySelector('#golive-btn').classList.toggle('on', glLive()); }, 1000);

  // First-run assistant
  const wzSteps = [
    {t: 'Bem-vindo ao HB Studio', render: b => {
      b.innerHTML = '<p>Vamos deixar tudo pronto em poucos passos. Primeiro, como você prefere usar o programa?</p>' +
        '<div class="wz-choice"><button data-mode="simple" class="wz-card"><b>Modo Simples</b><em>Só o essencial: câmeras, áudio, transmissão e gravação. Recomendado para começar.</em></button>' +
        '<button data-mode="advanced" class="wz-card"><b>Modo Avançado</b><em>Todas as ferramentas: teleprompter, plugins, backup, IA e mais.</em></button></div>';
      b.querySelectorAll('.wz-card').forEach(c => { c.classList.toggle('on', c.dataset.mode === uxMode); c.onclick = () => { uxSetMode(c.dataset.mode); wzRender(); }; });
    }},
    {t: 'Conecte a câmera', tab: 'cam', item: 1, text: 'Conecte a webcam ou a placa de captura e escolha em qual entrada (CAM 1 a 8) ela aparece. Sem câmera, o programa usa uma imagem de teste.', go: 'ABRIR CÂMERAS'},
    {t: 'Escolha o microfone', tab: 'aud', item: 2, text: 'Em ÁUDIO, escolha a placa ou o microfone em cada canal. Fale ao microfone: a barra de volume deve se mexer.', go: 'ABRIR ÁUDIO'},
    {t: 'Para onde transmitir?', tab: 'xmit', item: 0, text: 'Em TRANSMISSÃO, clique em “+ Adicionar destino” e cole a chave de transmissão do YouTube, Facebook ou Twitch.', go: 'ABRIR TRANSMISSÃO'},
    {t: 'Tudo pronto!', render: b => {
      b.innerHTML = '<p>Quando quiser entrar ao ar, clique no botão <b>IR AO VIVO</b>, no topo da tela. Ele confere se está tudo certo antes de começar.</p><p class="note">Você pode abrir este assistente de novo em CONFIG.</p>';
    }},
  ];
  let wzI = 0;
  function wzRender() {
    const s = wzSteps[wzI], b = document.getElementById('wz-body');
    document.getElementById('wz-step').textContent = 'PASSO ' + (wzI + 1) + ' DE ' + wzSteps.length;
    document.getElementById('wz-title').textContent = s.t;
    if (s.render) s.render(b); else {
      const it = uxReadiness()[s.item];
      b.innerHTML = '<p></p><div class="gl-item ' + it.level + '"><span class="gl-ic"></span><div class="gl-tx"><b></b><em></em></div></div><button class="btn sm" id="wz-go"></button>';
      b.querySelector('p').textContent = s.text;
      b.querySelector('.gl-ic').textContent = glIcon[it.level];
      b.querySelector('b').textContent = it.level === 'ok' ? 'Pronto' : 'Ainda não configurado';
      b.querySelector('em').textContent = it.detail;
      const go = b.querySelector('#wz-go'); go.textContent = s.go; go.onclick = () => { wzClose(true); goTab(s.tab); };
    }
    document.getElementById('wz-back').style.visibility = wzI ? '' : 'hidden';
    document.getElementById('wz-next').textContent = wzI === wzSteps.length - 1 ? 'CONCLUIR' : 'CONTINUAR';
  }
  function wzClose(done) { document.getElementById('wizmodal').classList.remove('on'); if (done) uxSet('hb-wizard', 'done'); }
  function wzOpen() { wzI = 0; wzRender(); document.getElementById('wizmodal').classList.add('on'); }
  document.getElementById('wz-next').onclick = () => { if (wzI === wzSteps.length - 1) wzClose(true); else { wzI++; wzRender(); } };
  document.getElementById('wz-back').onclick = () => { if (wzI) { wzI--; wzRender(); } };
  document.getElementById('wz-skip').onclick = () => wzClose(true);
  document.getElementById('wz-x').onclick = () => wzClose(true);
  const wzBtn = document.getElementById('wz-open'); if (wzBtn) wzBtn.onclick = wzOpen;
  document.querySelectorAll('#mode-seg button').forEach(b => { b.onclick = () => uxSetMode(b.dataset.mode); });
  uxApplyMode();
  if (host && uxGet('hb-wizard', '') !== 'done') setTimeout(wzOpen, 800);
