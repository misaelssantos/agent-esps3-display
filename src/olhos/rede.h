// Wi-Fi + mDNS + HTTP para o agente comandar os olhos pela rede.
#pragma once
#include <Arduino.h>
#include "display_settings.h"

// Aplica um comando (nome do estado e, opcional, nome do alvo); devolve true se ok e preenche msg.
typedef bool (*SetStateFn)(const String &name, const String &alvo, String &msg);
typedef const char *(*GetStateFn)();

// Devolve true se há credenciais (wifi_secrets.h) e a conexão foi iniciada.
// A conexão em si é assíncrona: o servidor sobe quando o Wi-Fi conectar.
bool rede_begin(SetStateFn set_fn, GetStateFn get_fn, const char *const *names, int n_names);
void rede_loop();

// Nome do alvo atual, devolvido em GET /estado.
void rede_set_alvo_getter(GetStateFn fn);

// Mostra um JPEG por alguns segundos; devolve true se ok e preenche msg.
typedef bool (*ShowImageFn)(const uint8_t *jpg, size_t len, float seconds, String &msg);
void rede_set_image_handler(ShowImageFn fn);

using GetSettingsFn = const display::Settings &(*)();
using ApplySettingsFn = bool (*)(const display::Settings &);
using GetTurnFn = uint8_t (*)();
using GetFlagFn = bool (*)();
void rede_set_settings_handlers(GetSettingsFn get, ApplySettingsFn apply, GetTurnFn turn,
                                GetFlagFn accel, GetFlagFn clock_visible);

enum RedeStatus { REDE_DESLIGADA, REDE_CONECTANDO, REDE_CONECTADA, REDE_CAIU };
RedeStatus rede_status();

// Últimas linhas do log do Wi-Fi (a mais antiga primeiro); devolve quantas.
int rede_log_lines(const char **out, int max);
