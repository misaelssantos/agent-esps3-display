// Leitor mínimo de textos em um objeto JSON raso.
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace display {

namespace json {
constexpr int hex4(const char *p) {  // -1 se não forem 4 dígitos
  int value = 0;
  for (int i = 0; i < 4; ++i) {
    const char c = p[i];
    const int digit = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10
                    : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
    if (digit < 0) return -1;
    value = value * 16 + digit;
  }
  return value;
}

// p aponta para a aspa inicial. Copia o texto decodificado (cortado em cap-1) e
// devolve o caractere após a aspa final, ou nullptr se o texto não termina.
constexpr const char *read(const char *p, char *out, size_t cap) {
  size_t n = 0;
  auto put = [&](int byte) { if (n + 1 < cap) out[n++] = static_cast<char>(byte); };
  for (++p; *p; ++p) {
    if (*p == '"') { out[n] = 0; return p + 1; }
    if (*p != '\\') { put(*p); continue; }
    if (!*++p) break;
    if (*p != 'u') { put(*p == 'n' || *p == 't' || *p == 'r' ? ' ' : *p); continue; }
    const int code = hex4(p + 1);
    if (code < 0) { put('?'); continue; }
    p += 4;
    if (code >= 0xD800 && code < 0xDC00) {  // par substituto (emoji): a fonte não tem
      if (p[1] == '\\' && p[2] == 'u' && hex4(p + 3) >= 0xDC00) p += 6;
      put('?');
    } else if (code < 0x80) {
      put(code ? code : ' ');
    } else if (code < 0x800) {
      put(0xC0 | code >> 6); put(0x80 | (code & 63));
    } else {
      put(0xE0 | code >> 12); put(0x80 | (code >> 6 & 63)); put(0x80 | (code & 63));
    }
  }
  out[0] = 0;
  return nullptr;
}

constexpr const char *skip_spaces(const char *p) {
  while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') ++p;
  return p;
}
}  // namespace json

// true se a chave existe com um valor de texto; senão, out fica vazio.
constexpr bool json_text(const char *body, const char *key, char *out, size_t cap) {
  out[0] = 0;
  for (const char *p = body; *p;) {
    if (*p != '"') { ++p; continue; }
    char token[25] = {};
    p = json::read(p, token, sizeof(token));
    if (!p) return false;
    const char *after = json::skip_spaces(p);
    if (*after != ':') continue;  // era um valor, não uma chave
    const char *a = token, *b = key;
    while (*a && *a == *b) { ++a; ++b; }
    if (*a != *b) continue;
    after = json::skip_spaces(after + 1);
    return *after == '"' && json::read(after, out, cap);
  }
  return false;
}

}  // namespace display
