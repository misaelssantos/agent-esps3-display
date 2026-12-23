# Rostos por agente e rodízio: plano de implementação

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Identificar cada agente no display, dar rosto próprio ao Claude (Clawd) e ao Hermes (Garota dos fones) e revezar os agentes na tela.

**Architecture:** `agents.h` guarda os agentes e decide quem está na tela, em lógica pura e testável sem a placa. `main.cpp` copia o agente da vez para as variáveis de apresentação que já existem (`state`, `state_t`) e escolhe o rosto pelo harness. `rede.cpp` só traduz HTTP para comandos e a lista para JSON.

**Tech Stack:** C++17, Arduino-ESP32 (pioarduino 61.04.00), Python 3 só com biblioteca padrão, sh + curl.

**Spec:** [2026-12-23-rostos-por-agente-design.md](../specs/2026-12-23-rostos-por-agente-design.md)

**Referência visual:** `previews/agentes.html`, funções `mood`, `clawd`, `nous`, `sparkles`, `drawFrame`. Geometria, cores e tempos vêm dela.

## Global Constraints

- `harness` e `agente` são opcionais. Um cliente que não os envia vê o mesmo comportamento e os mesmos olhos de hoje.
- Harness desconhecido nunca gera erro: usa os olhos atuais.
- Tempos: vez de 6000 ms; validade de 1 800 000 ms; `erro` 3300 ms; `recuperado` 4200 ms. Limite de 8 agentes.
- `harness` e `agente` têm até 24 caracteres; `alvo`, até 40.
- Cores: coral `{217,119,87}`, ouro `{255,215,0}`, azul `{0,190,255}`, creme `{255,248,220}`.
- Sem dependências novas. Comentários e textos em português, como no projeto.
- Meta na placa: pelo menos 25 quadros por segundo.
- Não apagar `.pio/`: a compilação completa leva cerca de 9 min; as seguintes reaproveitam o cache.

**Comandos de verificação.** Os testes C++ são `static_assert`: compilar é passar. `CXX=C:/pio/packages/toolchain-xtensa-esp-elf/bin/xtensa-esp32s3-elf-g++.exe`

- **TESTES:** `for t in tests/*.cpp; do $CXX -std=c++17 -fsyntax-only "$t" & done; wait` (sem saída = passou)
- **BUILD:** `python -m platformio run -e olhos` (espera-se `SUCCESS`)
- Os dois são independentes: rode-os ao mesmo tempo. Nunca rode dois BUILDs juntos.

## Review Focus

1. Nome com acento enviado pelo `display.py` (`"marketing \u00e1gil"`): aparece `marketing agil`. Tarefa 2.
2. Nome igual a uma chave (`{"agente":"alvo","estado":"feliz"}`): não vira alvo. Tarefa 2.
3. O mesmo agente envia `erro` duas vezes: volta ao estado original, não a `erro`. Tarefa 1.
4. `harness` e `agente` vazios ou só com espaços: contam como agente anônimo. Tarefa 1.
5. O nono agente expulsa justamente quem está na tela: a tela passa ao novo, sem índice inválido. Tarefa 1.

## Arquivos

| Arquivo | Tarefa |
|---|---|
| `src/olhos/agents.h`, `tests/test_agents.cpp` (novos) | 1 |
| `src/olhos/json_text.h`, `tests/test_json_text.cpp` (novos) | 2 |
| `src/olhos/rede.h`, `rede.cpp`, `main.cpp` | 3 |
| `src/olhos/desenho.h`, `rosto.h`, `rosto_clawd.h` (novos), `main.cpp` | 4 |
| `src/olhos/rosto_hermes.h` (novo), `desenho.h`, `main.cpp` | 5 |
| `skills/agent-display/*`, `tests/test_display_cli.py` (novo), `README.md` | 6 |

---

### Task 1: Lista de agentes e rodízio

**Files:** Create `src/olhos/agents.h`; Test `tests/test_agents.cpp`

**Interfaces — Produces** (`namespace display`, tudo `constexpr`, sem Arduino):

```cpp
enum State : uint8_t { IDLE, WAITING, THINKING, HAPPY, CONFUSED, ST_DOWN, ST_ERROR, ST_RECOVERED, NSTATES };
enum class FaceKind : uint8_t { Default, Clawd, Hermes };
constexpr void copy_ascii(char *dst, size_t cap, const char *src);        // lógica do set_alvo atual, apara espaços
constexpr void normalize_harness(char (&dst)[25], const char *src);       // ASCII, minúsculas, apelidos
constexpr FaceKind face_for(const char *harness);
struct Agent {
  char harness[25], name[25], target[41], return_target[41];
  State state, return_state;
  uint32_t heard_at, shown_ms, return_shown_ms, pending;                  // pending: 0 = já exibido; senão, ordem de chegada
};
class Agents {
 public:
  static constexpr int capacity = 8;
  static constexpr uint32_t turn_ms = 6000, expiry_ms = 1800000, error_ms = 3300, recovered_ms = 4200;
  constexpr const Agent &command(State, const char *target, const char *harness, const char *name, uint32_t now);
  constexpr bool tick(uint32_t now, bool hidden, bool hold);              // true se mudou o agente ou o estado na tela
  constexpr void next();                                                  // toque: próximo agente
  constexpr void set_current(State);                                      // toque com um agente e troca automática
  constexpr int count() const;
  constexpr const Agent &at(int i) const;                                 // ordem de chegada
  constexpr int visible() const;
  constexpr const Agent &current() const;                                 // com count()==0, o estado inicial da placa
  constexpr bool alert() const;                                           // algum fora_do_ar, erro ou recuperado
};
```

Regras que os nomes não dizem:
- `hidden` (imagem, ajustes, relógio, sacudida) congela `shown_ms` e a vez. `hold` (dedo na tela) congela só a vez.
- `command` mostra o agente na hora, exceto se outro agente estiver em `erro` ou `recuperado` na tela; nesse caso recebe `pending`. Um agente já pendente mantém seu lugar na fila.
- Ao trocar, primeiro o menor `pending`; sem pendentes, o seguinte na ordem de chegada quando a vez completar 6 s.
- `erro` guarda estado, alvo e `shown_ms` anteriores e os restaura ao fim. Vindo de `recuperado`, volta para `ocioso` sem alvo.
- Um agente cujo `return_state` é `ST_DOWN` durante um `erro` também não expira.
- `set_current` limpa o alvo e não altera `heard_at`. Com `count()==0`, atua no estado inicial da placa.

- [ ] **Step 1: Criar a branch**

`git switch -c feat/rostos-por-agente`, depois commitar spec, plano e preview: `git add docs previews/agentes.html && git commit -m "Propõe rostos por agente e rodízio"`

- [ ] **Step 2: Escrever os testes que falham**

Funções `constexpr bool` com `assert`, como em `tests/test_shake_reaction.cpp`. Auxiliar: `constexpr bool same(const char*, const char*)`. Como no `loop()`, chamar `tick(t,false,false)` antes de cada `command(..., t)`.

| Teste | Asserções |
|---|---|
| `starts_with_placeholder` | `count()==0`, `current().state==IDLE`; após `command(HAPPY,"","","",0)`, `count()==1` e `current().state==HAPPY` |
| `blank_identity_is_anonymous` | comandos com `("","")` e `("  "," ")` deixam `count()==1` |
| `aliases_and_case` | `" Claude-Code "` → `"claude"`; `"HERMES"` → `"hermes-agent"`; `face_for("claude")==Clawd`; `face_for("hermes-agent")==Hermes`; `face_for("kiro")==Default`; nomes `"A"` e `"a"` são agentes distintos |
| `rotates_every_six_seconds` | A, B e C em t=0, 1, 2 (visível: C); `tick(6001)` ainda C; `tick(6002)` → A; `tick(12002)` → B |
| `single_agent_never_rotates` | `tick(20000,false,false)` retorna `false` |
| `command_shows_immediately` | A na tela; comando de B → `current()` é B |
| `error_finishes_before_switch` | A em `erro` t=0; B e C comandam em t=100 e 200; A visível em `tick(3299)`; B em `tick(3300)`; C só depois da vez de B |
| `error_restores_own_state` | A `fora_do_ar` "x", `erro` "y" em t=5000, `erro` "z" em t=6000; em `tick(9300)`, `ST_DOWN`, alvo "x", `shown_ms>=5000` |
| `recovered_goes_idle` | `recuperado` t=0 → `tick(4200)`: `IDLE`, alvo vazio |
| `hidden_freezes_and_hold_keeps_animating` | `erro` t=0; `tick(10000,true,false)` continua `ST_ERROR`; com `hold`, a vez não muda e `shown_ms` avança |
| `expires_after_thirty_minutes` | A t=0, B t=1000: em `tick(1800000)` resta B; B sozinho nunca sai; A em `ST_DOWN` não sai |
| `ninth_replaces_oldest_even_if_visible` | 8 agentes, `next()` até o primeiro ficar visível, nono comando: `count()==8`, visível é o nono, o primeiro não está na lista |
| `works_across_millis_wrap` | A em `0xfffff000`, B em `0xfffff100`; a troca ocorre 6000 ms depois e ninguém expira |
| `tap_and_local_state` | `next()` com 2 agentes alterna e reinicia a vez; `set_current(CONFUSED)` muda só o visível |

- [ ] **Step 3: Rodar TESTES.** Esperado: falha por `agents.h` inexistente.
- [ ] **Step 4: Implementar `agents.h`.** Array compacto de `capacity` itens; a remoção desloca os seguintes e corrige o índice visível. O tempo decorrido em `tick` é `now - last_tick`; `command` faz `last_tick = now`.
- [ ] **Step 5: Rodar TESTES.** Esperado: sem saída.
- [ ] **Step 6: Commit** `git add src/olhos/agents.h tests/test_agents.cpp && git commit -m "Adiciona lista de agentes e rodízio"`

---

### Task 2: Leitor de texto em JSON

**Files:** Create `src/olhos/json_text.h`; Test `tests/test_json_text.cpp`

**Interfaces — Produces:** `constexpr bool display::json_text(const char *body, const char *key, char *out, size_t cap)`. Retorna `true` se a chave existe com valor em texto; corta em `cap-1`; nos demais casos retorna `false` e deixa `out` vazio.

- [ ] **Step 1: Escrever os testes que falham**

| Corpo | Chave | Resultado |
|---|---|---|
| `{"estado":"feliz","agente":"x"}` | `agente` | `x` |
| `{"agente":"alvo","estado":"feliz"}` | `alvo` | `false` |
| `{"agente" : "a\"b\\c"}` | `agente` | `a"b\c` |
| `{"agente":"\u00e1gil"}` | `agente` | bytes `C3 A1` + `gil` |
| `{"agente":"\ud83d\ude00"}` | `agente` | `?` |
| `{"agente":null}` e `{"agente":"sem fim` | `agente` | `false` |
| `processando` | `estado` | `false` |

- [ ] **Step 2: Rodar TESTES.** Esperado: falha por `json_text.h` inexistente.
- [ ] **Step 3: Implementar `json_text.h`.** Percorrer o corpo texto a texto; um texto só é chave se o próximo caractere que não seja espaço for `:`.
- [ ] **Step 4: Rodar TESTES.** Esperado: sem saída.
- [ ] **Step 5: Commit** `git add src/olhos/json_text.h tests/test_json_text.cpp && git commit -m "Lê textos JSON com chaves e acentos corretos"`

---

### Task 3: API e rodízio com os olhos atuais

**Files:** Modify `src/olhos/rede.h`, `src/olhos/rede.cpp`, `src/olhos/main.cpp`

**Interfaces**
- Consumes: `display::Agents`, `display::Agent`, `display::json_text`, `display::copy_ascii`.
- Produces, em `rede.h`:

```cpp
struct Command { String state, target, harness, name; };
// agent: quem enviou, para a resposta; nullptr quando o comando não é de um agente ("auto")
typedef bool (*SetStateFn)(const Command &cmd, const display::Agent *&agent, String &msg);
typedef const display::Agents &(*GetAgentsFn)();
bool rede_begin(SetStateFn, GetAgentsFn, const char *const *names, int n_names);
```

`rede_set_alvo_getter` e `GetStateFn` saem.

- [ ] **Step 1: Adaptar `rede.cpp`**
  - `state_json(const display::Agent &top)` com as chaves nesta ordem: `agentes`, `estado`, `alvo`, `harness`, `agente`, `estados`. `agentes` precisa vir antes de `estado`, por causa do `display.sh` já instalado.
  - `GET` usa `agents.current()`; a resposta do `POST` usa o agente que enviou.
  - `harness` e `agente` aceitos no JSON, na query com `set` e no formulário. Trocar `json_field` por `json_text`. Corpo sem a chave `estado` continua aceito como nome puro.
  - Atualizar a ajuda de `GET /`.

- [ ] **Step 2: Adaptar `main.cpp`**
  - Usar o `State` de `agents.h`. Remover `set_state`, `set_alvo`, `alvo`, `error_return` e `error_return_alvo`.
  - Criar `static void present()`, chamada em `loop()` após `agents.tick(...)`: copia `current()` para `state` e `state_t = shown_ms / 1000.f`. Incrementa `state_serial` quando muda o agente ou o estado.
  - `hidden = img_active || panel_open || screen_clock || dizzy`; `hold = touching`.
  - Comemoração do Wi-Fi: durante 2,5 s, `present()` mostra `HAPPY` com os olhos atuais, sem tocar em `agents`. Um comando nesse intervalo a encerra.
  - `alert_active()` passa a ser `agents.alert()`. Todo comando cancela a imagem, como hoje.
  - Toque: `count() > 1` → `next()`; senão, `set_current` com o próximo estado. A troca automática só atua com `count() <= 1`.
  - Serial: prefixo opcional `@harness/agente ` antes do comando.
  - Textos: `alvo` em y=340 sem mudança; nome em tamanho 2, y=366 sem alvo e y=376 com alvo. O nome é `name`; se vazio e `face_for(harness)==Default`, é `harness`. Generalizar `draw_alvo` para `draw_label(buf, y0, rows, text, top, max_scale, color, alpha)`.
  - Pontinhos com `count() > 1`: raio 4, espaçamento 14, centrados em y=402. Aceso com a cor cheia, os outros com 25%.
  - Intervalo do log de fps: de 30 s para 10 s.

- [ ] **Step 3: Rodar TESTES e BUILD em paralelo.** Esperado: sem saída e `SUCCESS`.
- [ ] **Step 4: Gravar na placa** com `python -m platformio run -e olhos -t upload`. Se a placa não estiver conectada, avisar o usuário e parar aqui.
- [ ] **Step 5: Verificar pela rede** com `curl`, usando o IP da placa:

| Envio | Esperado |
|---|---|
| `{"estado":"processando"}` | olhos atuais, sem nome nem pontinhos; resposta com `"harness":""` |
| `{"estado":"aguardando","harness":"kiro"}` | olhos atuais, "kiro" embaixo, 2 pontinhos |
| `{"estado":"feliz","harness":"claude","agente":"\u00e1gil"}` | "agil" embaixo, 3 pontinhos, troca a cada 6 s |
| `erro` de um agente e, em seguida, `feliz` de outro | a resposta do segundo traz `feliz`; a tela troca só ao fim do erro |
| `python skills/agent-display/scripts/display.py feliz` e `sh skills/agent-display/scripts/display.sh status`, ainda sem alteração | funcionam |

- [ ] **Step 6: Commit** `git add src/olhos && git commit -m "Identifica agentes na API e reveza na tela"`

---

### Task 4: Clawd

**Files:** Create `src/olhos/desenho.h`, `src/olhos/rosto.h`, `src/olhos/rosto_clawd.h`; Modify `src/olhos/main.cpp`

**Interfaces — Produces:**

```cpp
// desenho.h: Color, blend_max, draw_sdf, brow_sdf, eye_sdf, draw_text e anéis, movidos de main.cpp sem mudança, e:
template <typename F> static void paint_sdf(uint16_t *buf, int y0, int rows, float lx0, float ly0, float lx1, float ly1,
                                            Color c, float alpha, F sdf);   // sobrescreve: mistura com o fundo pela cobertura
// rosto.h: mesmos campos e fórmulas de mood() no preview
struct Mood { display::State st; float t; Color col; float p, happy, dx, dy, lx, ly, blink, pulse; bool bang; };
static Mood make_mood(display::State st, float t, Color brand);
// rosto_clawd.h
static void clawd_prepare(const Mood &m);                         // uma vez por quadro
static void clawd_draw(uint16_t *buf, int y0, int rows);          // uma vez por faixa
```

- [ ] **Step 1: Mover as formas para `desenho.h`** e rodar BUILD. Esperado: `SUCCESS`, sem mudança visual.
- [ ] **Step 2: Commit** `git add src/olhos && git commit -m "Separa as formas de desenho"`
- [ ] **Step 3: Implementar `paint_sdf`, `rosto.h` e `rosto_clawd.h`**
  - Célula de 16 px na largura e 36 px na altura; corpo de 192x144, dois braços e quatro pernas, como em `clawd`. Corpo em uma única SDF (união de retângulos) com o ponto girado ao contrário; olhos pretos com `paint_sdf`.
  - Extras por estado conforme o preview: balão com três pontos, faísca e traços no chão, corações, "?", "!".
- [ ] **Step 4: Ligar em `render()`.** Com `face_for(current().harness)==Clawd`, e sem sacudida nem comemoração, desenhar o Clawd no lugar de olhos, sobrancelhas, X, seta e "!". Anel, brilhos, textos, painel de rede e glitch continuam no caminho comum; o anel de processamento usa a cor do harness.
- [ ] **Step 5: Rodar TESTES e BUILD em paralelo**, depois gravar na placa.
- [ ] **Step 6: Verificar na placa.** Percorrer os 8 estados com `{"harness":"claude","agente":"default"}` e comparar com a coluna B do preview; repetir um deles com `rotacao` 90. Deixar `processando` por 20 s e ler o fps na serial. Esperado: pelo menos 25.
- [ ] **Step 7: Commit** `git add src/olhos && git commit -m "Adiciona o rosto Clawd para o Claude"`

---

### Task 5: Garota dos fones

**Files:** Create `src/olhos/rosto_hermes.h`; Modify `src/olhos/desenho.h`, `src/olhos/main.cpp`

**Interfaces**
- Consumes: `Mood`, `make_mood`, `paint_sdf`.
- Produces:

```cpp
// desenho.h
struct Poly { float x[96], y[96]; int n; };                        // coordenadas lógicas, já giradas
static void fill_poly(uint16_t *buf, int y0, int rows, const Poly &p, Color c);
static void stroke_poly(uint16_t *buf, int y0, int rows, const Poly &p, float half_width, Color c);
// rosto_hermes.h
static void hermes_prepare(const Mood &m);
static void hermes_draw(uint16_t *buf, int y0, int rows);
```

- [ ] **Step 1: Implementar `fill_poly` e `stroke_poly`.** `fill_poly` converte os vértices para a tela e preenche por varredura com regra par-ímpar, 4 sublinhas por linha e cobertura fracionária nas pontas; sobrescreve o fundo. `stroke_poly` usa um segmento arredondado por aresta.
- [ ] **Step 2: Implementar `rosto_hermes.h`** na ordem de `nous`: cabelo e contorno, rosto, franja, brilho do cabelo, arco e fones, olhos, bochechas, boca. As curvas viram segmentos em tabela fixa, calculada uma vez no início; `hermes_prepare` só gira e desloca. Extras: ondas, barras de som, "?", "!".
- [ ] **Step 3: Ligar em `render()`** para `FaceKind::Hermes`, no mesmo ponto do Clawd.
- [ ] **Step 4: Rodar TESTES e BUILD em paralelo**, depois gravar na placa.
- [ ] **Step 5: Verificar na placa.** Os 8 estados com `{"harness":"hermes-agent","agente":"marketing"}` contra a coluna C do preview; um deles com `rotacao` 90. Medir o fps em `processando` e `feliz`, 20 s cada. Abaixo de 25: fixar a inclinação da cabeça em zero, medir de novo e mostrar o resultado ao usuário antes de cortar qualquer outro detalhe.
- [ ] **Step 6: Verificar o conjunto.** Claude, Hermes e `kiro` em rodízio por duas voltas; relógio híbrido, imagem, ajustes e sacudida com o rodízio ativo.
- [ ] **Step 7: Commit** `git add src/olhos && git commit -m "Adiciona a personagem de fones para o Hermes"`

---

### Task 6: Skill e documentação

**Files:** Modify `skills/agent-display/SKILL.md`, `scripts/display.py`, `scripts/display.sh`, `README.md`; Test `tests/test_display_cli.py`

**Interfaces — Produces:** opções `--harness <h>` e `--agente <a>` em qualquer posição, nos dois scripts. Padrões: `AGENT_DISPLAY_HARNESS` e `AGENT_DISPLAY_AGENT`. A opção vence a variável; vazio não é enviado.

- [ ] **Step 1: Escrever o teste que falha.** `unittest` com um servidor HTTP local em porta livre que grava o corpo recebido. Apontar `TMP`, `TEMP` e `TMPDIR` para uma pasta temporária, para não tocar no cache de IP do usuário. Cada caso roda para `display.py` e `display.sh`; o segundo é pulado se não houver `sh`.

| Teste | Corpo esperado |
|---|---|
| `feliz` sem opções nem variáveis | `{"estado":"feliz"}` |
| `--harness claude --agente default feliz` | `harness` e `agente` presentes |
| `erro "api x" --agente 'a"b'` | `alvo` `api x`, `agente` `a"b` |
| variáveis definidas e `--agente outro` | `harness` da variável, `agente` `outro` |
| `status` com `agentes` antes de `"estado":"fora_do_ar"` | imprime `fora_do_ar` |
| `--harness` sem valor | código de saída 2, nada enviado |

- [ ] **Step 2: Rodar** `python -m unittest tests/test_display_cli.py`. Esperado: falhas nos casos com opções e em `status` do `display.sh`.
- [ ] **Step 3: Implementar nos dois scripts.** No `display.sh`, corrigir também a leitura do `status`, que hoje não aceita `_`.
- [ ] **Step 4: Rodar o teste.** Esperado: `OK`.
- [ ] **Step 5: Atualizar `SKILL.md`.** Pedir que o agente se identifique em toda chamada: `claude` para Claude Code, `hermes-agent` para Hermes, o próprio nome em minúsculas para os demais; `agente` é o perfil ou `default`. Explicar o rodízio, a saída após 30 min e que o alerta de outro agente não some com o estado deste. Corrigir as frases que dizem que só o último comando aparece.
- [ ] **Step 6: Atualizar `README.md`.** Campos novos na tabela da API, exemplos, seção "Vários agentes", toque, prefixo `@` na serial, estrutura do projeto, link do preview e o comando de testes com os arquivos novos.
- [ ] **Step 7: Verificar na placa.** `python skills/agent-display/scripts/display.py --harness hermes-agent --agente "agente pessoal" aguardando -v` mostra a personagem com o nome.
- [ ] **Step 8: Commit** `git add skills README.md tests && git commit -m "Ensina a skill a identificar o agente"`
