// Página de configuração servida em "/". Sem arquivos externos: a placa pode
// estar numa rede sem internet. Lê e grava em /configuracoes.
#pragma once
#include <Arduino.h>

static const char PAGINA[] PROGMEM = R"HTML(<!DOCTYPE html>
<html lang="pt-BR">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>Ajustes do display</title>
<link rel="icon" href="data:,">
<style>
:root { color-scheme: dark; --fundo: #05080d; --linha: #26384f; --texto: #e3eef9; --fraco: #93abc2; --olho: #00beff; }
* { box-sizing: border-box; }
body { margin: 0; background: var(--fundo); color: var(--texto); font: 16px/1.5 system-ui, sans-serif; }
main { max-width: 34rem; margin: 0 auto; padding: 1.5rem 1.25rem 3rem; }
h1 { font-size: 1.5rem; line-height: 1.2; margin: 0; }
#aviso { min-height: 1.5rem; margin: .25rem 0 1rem; color: var(--fraco); }
#aviso.erro { color: #ff9a8a; }
fieldset { border: 0; border-top: 1px solid var(--linha); margin: 0; padding: 1.25rem 0; min-width: 0; }
legend { float: left; width: 100%; padding: 0; margin-bottom: .75rem; font-weight: 600; font-size: 1.125rem; }
legend + * { clear: both; }
fieldset:disabled { opacity: .5; }
label { cursor: pointer; }
input, select { accent-color: var(--olho); font: inherit; }
:focus-visible { outline: 2px solid var(--olho); outline-offset: 2px; }
.opcao { display: flex; gap: .75rem; padding: .5rem 0; }
.opcao input { width: 1.25rem; height: 1.25rem; margin: .125rem 0 0; flex: none; }
small { display: block; font-size: .875rem; color: var(--fraco); }
.linha { display: flex; align-items: center; justify-content: space-between; gap: 1rem; min-height: 3rem; }
.linha input[type=checkbox] { width: 1.5rem; height: 1.5rem; margin: 0; }
.linha input[type=range] { flex: 1; min-width: 0; height: 2rem; }
output { min-width: 3.5rem; text-align: right; font-variant-numeric: tabular-nums; }
select, input[type=number] { background: #101a28; color: var(--texto); border: 1px solid #4b6682; border-radius: 6px; padding: .5rem; min-height: 2.75rem; }
input[type=number] { width: 6rem; }
.angulos { display: flex; flex-wrap: wrap; gap: .5rem; }
.angulos label { position: relative; flex: 1 0 3.75rem; }
.angulos input { position: absolute; inset: 0; width: 100%; height: 100%; margin: 0; opacity: 0; cursor: pointer; }
.angulos span { display: block; padding: .625rem .25rem; text-align: center; border: 1px solid #4b6682; border-radius: 6px; }
.angulos :checked + span { background: var(--olho); border-color: var(--olho); color: #00131c; font-weight: 600; }
.angulos :disabled + span { opacity: .45; }
.angulos :focus-visible + span { outline: 2px solid var(--olho); outline-offset: 2px; }
</style>
</head>
<body>
<main>
<h1>Ajustes do display</h1>
<p id="aviso" role="status">Lendo os ajustes…</p>
<form id="ajustes" autocomplete="off">
<fieldset disabled>
<legend>Animação</legend>
<label class="opcao"><input type="radio" name="animacao" value="por_agente"><span>Personalizada por agente
<small>Claude e Hermes têm rosto próprio; os outros usam os olhos de robô.</small></span></label>
<label class="opcao"><input type="radio" name="animacao" value="padrao"><span>Sempre a padrão
<small>Olhos de robô para todos, seja qual for o agente.</small></span></label>
</fieldset>
<fieldset disabled>
<legend>Brilho</legend>
<div class="linha"><input type="range" name="brilho" min="1" max="100" aria-label="Brilho em porcentagem"><output id="valor"></output></div>
</fieldset>
<fieldset disabled>
<legend>Relógio</legend>
<label class="linha">Mostrar quando parado <input type="checkbox" name="relogio"></label>
<label class="linha">Estilo <select name="estilo_relogio">
<option value="digital">Digital</option><option value="analogico">Analógico</option><option value="hibrido">Híbrido</option>
</select></label>
<label class="linha">Segundos até aparecer <input type="number" name="inatividade_segundos" min="1" max="3600" step="1" required inputmode="numeric"></label>
<small id="hora" hidden>O relógio só aparece depois que o display acertar a hora pela internet.</small>
</fieldset>
<fieldset disabled>
<legend>Rotação</legend>
<div class="angulos">
<label><input type="radio" name="rotacao" value="0"><span>0°</span></label>
<label><input type="radio" name="rotacao" value="90"><span>90°</span></label>
<label><input type="radio" name="rotacao" value="180"><span>180°</span></label>
<label><input type="radio" name="rotacao" value="270"><span>270°</span></label>
<label><input type="radio" name="rotacao" value="auto"><span>Auto</span></label>
</div>
<small id="sensor" hidden>Auto indisponível: o sensor de orientação não respondeu.</small>
</fieldset>
</form>
</main>
<script>
const form = document.getElementById('ajustes'), campos = form.elements;
const aviso = document.getElementById('aviso'), valor = document.getElementById('valor');
let salvo = null, pendentes = 0, fila = Promise.resolve();

function avisar(texto, erro) { aviso.textContent = texto; aviso.className = erro ? 'erro' : ''; }

function mostrar() {
  for (const nome of ['animacao', 'brilho', 'estilo_relogio', 'inatividade_segundos', 'rotacao'])
    campos[nome].value = String(salvo[nome]);
  campos.relogio.checked = salvo.relogio;
  valor.textContent = salvo.brilho + '%';
  const semSensor = !salvo.rotacao_auto_disponivel;
  form.querySelector('[value=auto]').disabled = semSensor;
  document.getElementById('sensor').hidden = !semSensor;
  document.getElementById('hora').hidden = !salvo.relogio || salvo.hora_sincronizada;
  form.querySelectorAll('fieldset').forEach(f => f.disabled = false);
}

async function chamar(mudanca) {
  const controle = new AbortController(), prazo = setTimeout(() => controle.abort(), 6000);
  try {
    const r = await fetch('/configuracoes', mudanca && {
      method: 'POST', headers: {'Content-Type': 'application/json'}, body: JSON.stringify(mudanca),
      signal: controle.signal
    } || {signal: controle.signal, cache: 'no-store'});
    const dados = await r.json();
    if (!r.ok) throw new Error(dados.erro);
    return dados;
  } catch (e) {
    if (e.name === 'AbortError' || e instanceof TypeError)
      throw new Error('o display não respondeu. Confira se ele está ligado e na mesma rede.');
    throw e;
  } finally { clearTimeout(prazo); }
}

// Um pedido por vez, na ordem. A tela só é refeita quando a fila esvazia, para
// a resposta de uma mudança não desfazer a seguinte.
function pedir(mudanca) {
  pendentes++;
  if (mudanca) avisar('Salvando…');
  fila = fila.then(async () => {
    let falha = '';
    try { salvo = await chamar(mudanca); }
    catch (e) { falha = (mudanca ? 'Não foi possível salvar: ' : 'Não foi possível ler os ajustes: ') + e.message; }
    pendentes--;
    if (falha) avisar(falha, true);
    else if (!pendentes) avisar(mudanca ? 'Salvo.' : 'Cada mudança é salva na hora.');
    if (!pendentes && salvo) mostrar();
  });
}

form.addEventListener('submit', e => e.preventDefault());
campos.brilho.addEventListener('input', () => valor.textContent = campos.brilho.value + '%');
form.addEventListener('change', e => {
  const c = e.target;
  if (!c.checkValidity()) {
    avisar('O tempo precisa ser um número inteiro de 1 a 3600 segundos.', true);
    c.value = salvo.inatividade_segundos;
    return;
  }
  let v = c.type === 'checkbox' ? c.checked : c.value;
  if (typeof v === 'string' && /^\d+$/.test(v)) v = Number(v);
  pedir({[c.name]: v});
});
// os ajustes também mudam no painel de toque e pela API
document.addEventListener('visibilitychange', () => { if (!document.hidden && !pendentes) pedir(); });
pedir();
</script>
</body>
</html>
)HTML";
