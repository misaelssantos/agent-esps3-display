// Agentes que usam o display e o rodízio entre eles. Lógica pura: sem Arduino,
// com o tempo (millis) recebido por parâmetro.
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace display {

enum State : uint8_t { IDLE, WAITING, THINKING, HAPPY, CONFUSED, ST_DOWN, ST_ERROR, ST_RECOVERED, NSTATES };
enum class FaceKind : uint8_t { Default, Clawd, Hermes };

constexpr bool same_text(const char *a, const char *b) {
  while (*a && *a == *b) { ++a; ++b; }
  return *a == *b;
}

// UTF-8 -> ASCII (a fonte da tela não tem acentos): letras acentuadas
// (U+00C0..U+00FF) perdem o acento, o resto vira '?'. Apara espaços e corta em cap-1.
constexpr void copy_ascii(char *dst, size_t cap, const char *src) {
  const char latin1[] = "AAAAAAACEEEEIIIIDNOOOOOxOUUUUYTsaaaaaaaceeeeiiiidnooooo/ouuuuyty";
  size_t n = 0;
  for (const char *p = src; *p && n + 1 < cap; ++p) {
    const uint8_t ch = static_cast<uint8_t>(*p);
    char out = ch < 32 ? ' ' : static_cast<char>(ch);
    if (ch >= 0x80) {
      const uint8_t second = static_cast<uint8_t>(p[1]);
      out = ch == 0xC3 && second >= 0x80 && second <= 0xBF ? latin1[second - 0x80] : '?';
      while ((static_cast<uint8_t>(p[1]) & 0xC0) == 0x80) ++p;  // bytes de continuação
    }
    if (n || out != ' ') dst[n++] = out;
  }
  while (n && dst[n - 1] == ' ') --n;
  dst[n] = 0;
}

constexpr void normalize_harness(char (&dst)[25], const char *src) {
  copy_ascii(dst, sizeof(dst), src);
  for (char &c : dst)
    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32);
  if (same_text(dst, "claude-code")) copy_ascii(dst, sizeof(dst), "claude");
  if (same_text(dst, "hermes")) copy_ascii(dst, sizeof(dst), "hermes-agent");
}

constexpr FaceKind face_for(const char *harness) {
  if (same_text(harness, "claude")) return FaceKind::Clawd;
  if (same_text(harness, "hermes-agent")) return FaceKind::Hermes;
  return FaceKind::Default;
}

struct Agent {
  char harness[25] = {}, name[25] = {};
  char target[41] = {}, return_target[41] = {};
  State state = IDLE, return_state = IDLE;  // "erro" é passageiro: guarda para onde voltar
  uint32_t heard_at = 0;                    // último comando
  uint32_t shown_ms = 0, return_shown_ms = 0;  // tempo do estado na tela
  uint32_t pending = 0;                     // ordem na fila de quem ainda não apareceu; 0 = já apareceu
};

class Agents {
 public:
  static constexpr int capacity = 8;
  static constexpr uint32_t turn_ms = 6000, expiry_ms = 1800000, error_ms = 3300, recovered_ms = 4200;

  // O agente aparece na hora, a menos que outro esteja no meio de um alerta passageiro.
  constexpr const Agent &command(State state, const char *target, const char *harness, const char *name,
                                 uint32_t now) {
    char h[25] = {}, n[25] = {};
    normalize_harness(h, harness);
    copy_ascii(n, sizeof(n), name);
    int i = 0;
    while (i < size && !(same_text(list[i].harness, h) && same_text(list[i].name, n))) ++i;
    if (i == size) {
      if (size == capacity) remove(oldest(now, false));
      i = size++;
      list[i] = Agent{};
      copy_ascii(list[i].harness, sizeof(list[i].harness), h);
      copy_ascii(list[i].name, sizeof(list[i].name), n);
    }
    enter(list[i], state, target);
    list[i].heard_at = last_tick = now;
    if (i != shown && passing(list[shown].state)) {
      if (!list[i].pending) list[i].pending = ++queued;
    } else {
      show(i);
    }
    return list[i];
  }

  // hidden: outra tela está por cima, tudo congela. hold: dedo na tela, só a vez congela.
  // Devolve true se mudou o agente ou o estado mostrado.
  constexpr bool tick(uint32_t now, bool hidden, bool hold) {
    const uint32_t elapsed = now - last_tick;
    last_tick = now;
    bool changed = expire(now);
    if (hidden) return changed;

    Agent &agent = visible_agent();
    agent.shown_ms += elapsed;
    if (!hold) turn += elapsed;
    bool finished = false;
    if (agent.state == ST_ERROR && agent.shown_ms >= error_ms) {
      agent.state = agent.return_state;
      agent.shown_ms = agent.return_shown_ms;
      copy_ascii(agent.target, sizeof(agent.target), agent.return_target);
      finished = true;
    } else if (agent.state == ST_RECOVERED && agent.shown_ms >= recovered_ms) {
      enter(agent, IDLE, "");
      finished = true;
    }
    if (size > 1 && !passing(agent.state) && (turn >= turn_ms || (finished && first_pending() >= 0))) {
      const int i = next_in_turn();
      changed |= i != shown;
      show(i);
    }
    return changed || finished;
  }

  // Toque: passa por todos, inclusive quem está fora da vez.
  constexpr void next() {
    if (size < 2) return;
    const int waiting = first_pending();
    show(waiting >= 0 ? waiting : (shown + 1) % size);
  }

  // Troca feita no próprio aparelho: não conta como notícia do agente.
  constexpr void set_current(State state) { enter(visible_agent(), state, ""); }

  constexpr int count() const { return size; }
  constexpr const Agent &at(int i) const { return list[i]; }
  constexpr int visible() const { return shown; }
  constexpr const Agent &current() const { return size ? list[shown] : initial; }
  static constexpr bool alerting(State s) { return s == ST_DOWN || passing(s); }
  constexpr bool visible_alert() const { return alerting(current().state); }
  constexpr bool alert() const {  // de qualquer agente
    if (!size) return alerting(initial.state);
    for (int i = 0; i < size; ++i)
      if (alerting(list[i].state)) return true;
    return false;
  }

 private:
  Agent list[capacity] = {};
  Agent initial = {};  // mostrado até chegar o primeiro comando
  int size = 0, shown = 0;
  uint32_t last_tick = 0, turn = 0, queued = 0;

  static constexpr bool passing(State s) { return s == ST_ERROR || s == ST_RECOVERED; }
  static constexpr bool resting(State s) { return s == IDLE || s == HAPPY; }
  constexpr Agent &visible_agent() { return size ? list[shown] : initial; }

  constexpr void show(int i) {
    shown = i;
    turn = 0;
    list[i].pending = 0;
  }

  static constexpr void enter(Agent &agent, State state, const char *target) {
    if (state == ST_ERROR && agent.state != ST_ERROR) {
      const bool recovered = agent.state == ST_RECOVERED;
      agent.return_state = recovered ? IDLE : agent.state;
      agent.return_shown_ms = recovered ? 0 : agent.shown_ms;
      copy_ascii(agent.return_target, sizeof(agent.return_target), recovered ? "" : agent.target);
    }
    agent.state = state;
    agent.shown_ms = 0;
    copy_ascii(agent.target, sizeof(agent.target), target);
  }

  constexpr int first_pending() const {
    int best = -1;
    for (int i = 0; i < size; ++i)
      if (list[i].pending && (best < 0 || list[i].pending < list[best].pending)) best = i;
    return best;
  }

  // Quem ainda não apareceu vem antes. Depois, enquanto alguém trabalha, quem terminou perde a vez.
  constexpr int next_in_turn() const {
    const int waiting = first_pending();
    if (waiting >= 0) return waiting;
    for (int k = 1; k <= size; ++k) {
      const int i = (shown + k) % size;
      if (!resting(list[i].state)) return i;
    }
    return (shown + 1) % size;
  }

  // Agente há mais tempo sem comandos; com keep_down, ignora quem está fora do ar.
  constexpr int oldest(uint32_t now, bool keep_down) const {
    int best = -1;
    for (int i = 0; i < size; ++i) {
      const Agent &a = list[i];
      if (keep_down && (a.state == ST_DOWN || (a.state == ST_ERROR && a.return_state == ST_DOWN))) continue;
      if (best < 0 || now - a.heard_at > now - list[best].heard_at) best = i;
    }
    return best;
  }

  constexpr bool expire(uint32_t now) {
    bool visible_left = false;
    while (size > 1) {
      const int i = oldest(now, true);
      if (i < 0 || now - list[i].heard_at < expiry_ms) break;
      visible_left |= i == shown;
      remove(i);
    }
    return visible_left;
  }

  constexpr void remove(int i) {
    const bool was_shown = i == shown;
    for (int k = i; k + 1 < size; ++k) list[k] = list[k + 1];
    --size;
    if (i < shown) --shown;
    if (was_shown) show(shown < size ? shown : 0);
  }
};

}  // namespace display
