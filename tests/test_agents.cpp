#include <cassert>
#include "../src/olhos/agents.h"

using namespace display;

constexpr bool same(const char *a, const char *b) {
  while (*a && *a == *b) { ++a; ++b; }
  return *a == *b;
}

// Como no loop(): o tempo avança antes de cada comando.
constexpr void send(Agents &list, State state, const char *name, uint32_t now, const char *target = "") {
  list.tick(now, false, false);
  list.command(state, target, "kiro", name, now);
}
constexpr bool on_screen(const Agents &list, const char *name) { return same(list.current().name, name); }
constexpr bool has(const Agents &list, const char *name) {
  for (int i = 0; i < list.count(); ++i)
    if (same(list.at(i).name, name)) return true;
  return false;
}

constexpr bool starts_with_placeholder() {
  Agents list;
  assert(list.count() == 0 && list.current().state == IDLE);
  const Agent &sender = list.command(HAPPY, "", "", "", 0);
  assert(sender.state == HAPPY);
  return list.count() == 1 && list.current().state == HAPPY;
}

constexpr bool blank_identity_is_anonymous() {
  Agents list;
  list.command(HAPPY, "", "", "", 0);
  list.command(WAITING, "", "  ", " ", 1);
  return list.count() == 1 && list.current().state == WAITING;
}

constexpr bool aliases_and_case() {
  Agents list;
  assert(same(list.command(IDLE, "", " Claude-Code ", "A", 0).harness, "claude"));
  assert(same(list.command(IDLE, "", "HERMES", "A", 0).harness, "hermes-agent"));
  assert(list.count() == 2);
  list.command(IDLE, "", "claude", "a", 0);
  assert(list.count() == 3);
  return face_for("claude") == FaceKind::Clawd && face_for("hermes-agent") == FaceKind::Hermes &&
         face_for("kiro") == FaceKind::Default && face_for("") == FaceKind::Default;
}

constexpr bool names_lose_accents_and_are_cut() {
  Agents list;
  assert(same(list.command(IDLE, "caf\xC3\xA9", "", "\xC3\xA1gil \xE2\x82\xAC", 0).name, "agil ?"));
  assert(same(list.current().target, "cafe"));
  list.command(IDLE, "", "", "123456789012345678901234567890", 0);
  return same(list.current().name, "123456789012345678901234");
}

constexpr bool rotates_every_six_seconds() {
  Agents list;
  send(list, IDLE, "A", 0); send(list, IDLE, "B", 1); send(list, IDLE, "C", 2);
  assert(on_screen(list, "C"));
  assert(!list.tick(6001, false, false) && on_screen(list, "C"));
  assert(list.tick(6002, false, false) && on_screen(list, "A"));
  assert(list.tick(12002, false, false));
  return on_screen(list, "B");
}

constexpr bool single_agent_never_rotates() {
  Agents list;
  send(list, IDLE, "A", 0);
  return !list.tick(20000, false, false) && on_screen(list, "A");
}

constexpr bool command_shows_immediately() {
  Agents list;
  send(list, IDLE, "B", 0); send(list, IDLE, "A", 10);
  assert(on_screen(list, "A"));
  send(list, WAITING, "B", 20);
  return on_screen(list, "B") && list.current().state == WAITING;
}

constexpr bool error_finishes_before_switch() {
  Agents list;
  send(list, ST_ERROR, "A", 0);
  send(list, HAPPY, "B", 100); send(list, WAITING, "C", 200); send(list, IDLE, "B", 300);
  assert(on_screen(list, "A"));
  assert(!list.tick(3299, false, false) && on_screen(list, "A"));
  assert(list.tick(3300, false, false) && on_screen(list, "B"));
  assert(!list.tick(9299, false, false) && on_screen(list, "B"));
  assert(list.tick(9300, false, false));
  return on_screen(list, "C");
}

constexpr bool own_command_replaces_error() {
  Agents list;
  send(list, ST_ERROR, "A", 0); send(list, THINKING, "A", 500);
  return list.current().state == THINKING;
}

constexpr bool error_restores_own_state() {
  Agents list;
  send(list, ST_DOWN, "A", 0, "x");
  send(list, ST_ERROR, "A", 5000, "y"); send(list, ST_ERROR, "A", 6000, "z");
  list.tick(9299, false, false);
  assert(list.current().state == ST_ERROR && same(list.current().target, "z"));
  list.tick(9300, false, false);
  return list.current().state == ST_DOWN && same(list.current().target, "x") && list.current().shown_ms >= 5000;
}

constexpr bool recovered_goes_idle() {
  Agents list;
  send(list, ST_RECOVERED, "A", 0, "x");
  list.tick(4199, false, false);
  assert(list.current().state == ST_RECOVERED);
  list.tick(4200, false, false);
  assert(list.current().state == IDLE && list.current().target[0] == 0);
  send(list, ST_RECOVERED, "A", 5000, "x"); send(list, ST_ERROR, "A", 5100, "y");
  list.tick(8400, false, false);
  return list.current().state == IDLE && list.current().target[0] == 0;
}

constexpr bool hidden_freezes_and_hold_keeps_animating() {
  Agents list;
  send(list, ST_ERROR, "A", 0);
  list.tick(10000, true, false);
  assert(list.current().state == ST_ERROR && list.current().shown_ms == 0);
  Agents held;
  send(held, IDLE, "A", 0); send(held, IDLE, "B", 0);
  held.tick(9000, false, true);
  assert(on_screen(held, "B") && held.current().shown_ms == 9000);
  held.tick(14999, false, false);
  assert(on_screen(held, "B"));
  held.tick(15000, false, false);
  return on_screen(held, "A");
}

constexpr bool expires_after_thirty_minutes() {
  Agents list;
  send(list, THINKING, "A", 0); send(list, IDLE, "B", 1000);
  list.tick(1799999, false, false);
  assert(list.count() == 2);
  list.tick(1800000, false, false);
  assert(list.count() == 1 && on_screen(list, "B"));
  list.tick(9000000, false, false);
  assert(list.count() == 1);

  Agents down;
  send(down, ST_DOWN, "A", 0); send(down, IDLE, "B", 1000);
  down.tick(5000000, false, false);
  assert(down.count() == 1 && on_screen(down, "A"));

  Agents both;
  send(both, IDLE, "A", 0); send(both, IDLE, "B", 1000);
  both.tick(5000000, false, false);
  return both.count() == 1 && on_screen(both, "B");
}

constexpr bool down_behind_an_error_does_not_expire() {
  Agents list;
  send(list, ST_DOWN, "A", 0); send(list, ST_ERROR, "A", 1000); send(list, IDLE, "B", 2000);
  list.tick(3000000, true, false);
  return has(list, "A");
}

constexpr bool ninth_replaces_oldest_even_if_visible() {
  Agents list;
  const char *names[] = {"1", "2", "3", "4", "5", "6", "7", "8"};
  for (int i = 0; i < 8; ++i) send(list, IDLE, names[i], i);
  list.next();
  assert(on_screen(list, "1"));
  send(list, IDLE, "9", 10);
  assert(list.count() == 8 && on_screen(list, "9") && !has(list, "1") && has(list, "2"));
  return list.visible() == 7;
}

constexpr bool works_across_millis_wrap() {
  Agents list;
  send(list, IDLE, "A", 0xfffff000u); send(list, IDLE, "B", 0xfffff100u);
  const uint32_t due = 0xfffff100u + 6000u;
  list.tick(due - 1, false, false);
  assert(on_screen(list, "B"));
  list.tick(due, false, false);
  return on_screen(list, "A") && list.count() == 2;
}

constexpr bool tap_and_local_state() {
  Agents list;
  list.set_current(HAPPY);
  assert(list.count() == 0 && list.current().state == HAPPY);
  send(list, IDLE, "A", 0); send(list, IDLE, "B", 0);
  list.tick(5000, false, false);
  list.next();
  assert(on_screen(list, "A"));
  list.tick(10999, false, false);
  assert(on_screen(list, "A"));
  list.set_current(CONFUSED);
  assert(list.at(0).state == CONFUSED && list.at(1).state == IDLE);
  return true;
}

constexpr bool alert_covers_every_agent() {
  Agents list;
  send(list, ST_DOWN, "A", 0);
  assert(list.alert());
  send(list, IDLE, "B", 1);
  assert(on_screen(list, "B") && list.alert());
  send(list, IDLE, "A", 2);
  return !list.alert();
}

// Um agente fora do ar não pode fechar o painel nem impedir a sacudida quando a tela é de outro.
constexpr bool hidden_alert_is_not_on_screen() {
  Agents list;
  send(list, ST_DOWN, "A", 0);
  assert(list.visible_alert());
  send(list, THINKING, "B", 1);
  assert(!Agents::alerting(list.current().state) && !list.visible_alert() && list.alert());
  assert(Agents::alerting(ST_DOWN) && Agents::alerting(ST_ERROR) && Agents::alerting(ST_RECOVERED));
  list.next();
  return list.visible_alert();
}

// Quem terminou (feliz ou ocioso) aparece uma vez e sai da vez enquanto outro trabalha.
constexpr bool resting_agents_leave_the_rotation() {
  Agents list;
  send(list, THINKING, "A", 0); send(list, IDLE, "B", 0); send(list, WAITING, "C", 0);
  send(list, HAPPY, "D", 0);
  assert(on_screen(list, "D"));
  assert(!list.tick(5999, false, false));
  assert(list.tick(6000, false, false) && on_screen(list, "A"));
  assert(list.tick(12000, false, false) && on_screen(list, "C"));
  assert(list.tick(18000, false, false) && on_screen(list, "A"));
  return true;
}

constexpr bool only_busy_agent_stays_on_screen() {
  Agents list;
  send(list, HAPPY, "A", 0); send(list, THINKING, "B", 0);
  for (uint32_t t = 1000; t <= 30000; t += 1000) assert(!list.tick(t, false, false) && on_screen(list, "B"));
  assert(list.current().shown_ms == 30000);
  return true;
}

constexpr bool tap_still_reaches_resting_agents() {
  Agents list;
  send(list, HAPPY, "A", 0); send(list, THINKING, "B", 0);
  list.next();
  assert(on_screen(list, "A"));
  assert(list.tick(6000, false, false) && on_screen(list, "B"));
  return true;
}

constexpr bool everyone_rotates_when_all_rest() {
  Agents list;
  send(list, HAPPY, "A", 0); send(list, THINKING, "B", 0);
  send(list, IDLE, "B", 1000);
  assert(list.tick(7000, false, false) && on_screen(list, "A"));
  assert(list.tick(13000, false, false) && on_screen(list, "B"));
  return true;
}

constexpr bool resting_news_waits_for_error_then_shows_once() {
  Agents list;
  send(list, THINKING, "A", 0); send(list, ST_ERROR, "A", 0); send(list, HAPPY, "B", 100);
  assert(on_screen(list, "A"));
  assert(list.tick(3300, false, false) && on_screen(list, "B"));
  assert(list.tick(9300, false, false) && on_screen(list, "A"));
  assert(!list.tick(15300, false, false) && on_screen(list, "A"));
  return true;
}

static_assert(starts_with_placeholder(), "o estado inicial nao conta como agente");
static_assert(blank_identity_is_anonymous(), "identificacao vazia e o agente anonimo");
static_assert(aliases_and_case(), "apelidos e maiusculas do harness");
static_assert(names_lose_accents_and_are_cut(), "nomes em ASCII e ate 24 caracteres");
static_assert(rotates_every_six_seconds(), "rodizio em ordem de chegada");
static_assert(single_agent_never_rotates(), "um agente so nao roda");
static_assert(command_shows_immediately(), "comando aparece na hora");
static_assert(error_finishes_before_switch(), "erro termina antes da troca");
static_assert(own_command_replaces_error(), "o proprio agente substitui o erro");
static_assert(error_restores_own_state(), "erro volta ao estado do agente");
static_assert(recovered_goes_idle(), "recuperado termina em ocioso");
static_assert(hidden_freezes_and_hold_keeps_animating(), "pausas do rodizio");
static_assert(expires_after_thirty_minutes(), "validade de 30 minutos");
static_assert(down_behind_an_error_does_not_expire(), "fora do ar por baixo de um erro fica");
static_assert(ninth_replaces_oldest_even_if_visible(), "limite de oito agentes");
static_assert(works_across_millis_wrap(), "volta do contador de milissegundos");
static_assert(tap_and_local_state(), "toque e estado local");
static_assert(alert_covers_every_agent(), "alerta de qualquer agente");
static_assert(hidden_alert_is_not_on_screen(), "alerta so do agente na tela");
static_assert(resting_agents_leave_the_rotation(), "quem terminou sai da vez");
static_assert(only_busy_agent_stays_on_screen(), "um so trabalhando fica na tela");
static_assert(tap_still_reaches_resting_agents(), "toque alcanca quem terminou");
static_assert(everyone_rotates_when_all_rest(), "sem ninguem trabalhando, todos rodam");
static_assert(resting_news_waits_for_error_then_shows_once(), "novidade de quem terminou aparece uma vez");
