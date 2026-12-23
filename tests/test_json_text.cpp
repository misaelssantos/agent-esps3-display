#include <cassert>
#include "../src/olhos/json_text.h"

using display::json_text;

constexpr bool same(const char *a, const char *b) {
  while (*a && *a == *b) { ++a; ++b; }
  return *a == *b;
}
constexpr bool reads(const char *body, const char *key, const char *expected) {
  char out[32] = {'x'};
  return json_text(body, key, out, sizeof(out)) && same(out, expected);
}
constexpr bool missing(const char *body, const char *key) {
  char out[32] = {'x'};
  return !json_text(body, key, out, sizeof(out)) && out[0] == 0;
}
constexpr bool cuts_long_values() {
  char out[4] = {};
  return json_text("{\"agente\":\"abcdef\"}", "agente", out, sizeof(out)) && same(out, "abc");
}

static_assert(reads("{\"estado\":\"feliz\",\"agente\":\"x\"}", "agente", "x"), "le o valor da chave");
static_assert(missing("{\"agente\":\"alvo\",\"estado\":\"feliz\"}", "alvo"), "um valor nao e uma chave");
static_assert(reads("{\"agente\":\"alvo\",\"alvo\":\"api\"}", "alvo", "api"), "acha a chave depois do valor igual");
static_assert(reads("{\"agente\" : \"a\\\"b\\\\c\"}", "agente", "a\"b\\c"), "espacos e escapes");
static_assert(reads("{\"agente\":\"\\u00e1gil\"}", "agente", "\xC3\xA1gil"), "acento em \\u vira UTF-8");
static_assert(reads("{\"agente\":\"\\u20ac\"}", "agente", "\xE2\x82\xAC"), "tres bytes");
static_assert(reads("{\"agente\":\"\\ud83d\\ude00\"}", "agente", "?"), "emoji vira ?");
static_assert(reads("{\"agente\":\"\"}", "agente", ""), "valor vazio existe");
static_assert(missing("{\"agente\":null}", "agente"), "so aceita texto");
static_assert(missing("{\"agente\":null,\"alvo\":\"x\"}", "agente"), "nao pega o texto seguinte");
static_assert(missing("{\"agente\":\"sem fim", "agente"), "texto sem fim");
static_assert(missing("{\"agente\":\"\\u00", "agente"), "escape sem fim");
static_assert(missing("processando", "estado"), "corpo que nao e JSON");
static_assert(cuts_long_values(), "corta no tamanho do destino");
