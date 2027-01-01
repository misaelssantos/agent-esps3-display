// API na rede local:
//   GET  http://olhos.local/estado            -> {"estado":"ocioso","estados":[...]}
//   POST http://olhos.local/estado            corpo {"estado":"processando"} (ou só: processando)
//   GET  http://olhos.local/estado?set=feliz  atalho para testar no navegador
//   alvo opcional: {"estado":"fora_do_ar","alvo":"api.exemplo.com"} ou ?set=...&alvo=...
//   identificação opcional do agente: "harness":"claude","agente":"default" (ou na query)
//   POST http://olhos.local/imagem  corpo = JPEG (Content-Type: image/jpeg),
//        cabecalho opcional X-Segundos: 5 (0,5..120)
//   GET  http://olhos.local/        página de configuração (usa /configuracoes)
// Descoberta: mDNS "olhos.local" e serviço DNS-SD _olhos._tcp (porta 80).
#include "rede.h"
#include "json_text.h"
#include "pagina.h"
#include <stdarg.h>

#if __has_include("wifi_secrets.h")
#include "wifi_secrets.h"
#define HAS_WIFI 1
#else
#define HAS_WIFI 0
#endif

// ---------------------------------------------------------------- log
// Guarda as últimas linhas para a tela e repete tudo na serial.
#define LOG_N 4
#define LOG_W 40
static char log_buf[LOG_N][LOG_W];
static int log_count = 0;
static bool last_is_live = false;  // a última linha é o contador "aguardando Ns"

static void net_log_v(bool live, const char *fmt, va_list ap) {
  char tmp[LOG_W];
  vsnprintf(tmp, sizeof tmp, fmt, ap);
  if (!(live && last_is_live) || log_count == 0) {  // linha nova
    if (log_count == LOG_N) {
      memmove(log_buf[0], log_buf[1], (LOG_N - 1) * LOG_W);
      log_count--;
    }
    log_count++;
    if (!live) Serial.printf("Wi-Fi: %s\n", tmp);
  }
  strcpy(log_buf[log_count - 1], tmp);
  last_is_live = live;
}
static void net_log(const char *fmt, ...) {
  va_list ap; va_start(ap, fmt); net_log_v(false, fmt, ap); va_end(ap);
}
static void net_log_live(const char *fmt, ...) {
  va_list ap; va_start(ap, fmt); net_log_v(true, fmt, ap); va_end(ap);
}

int rede_log_lines(const char **out, int max) {
  int n = min(max, log_count);
  for (int i = 0; i < n; i++) out[i] = log_buf[log_count - n + i];
  return n;
}

static RedeStatus status = REDE_DESLIGADA;
RedeStatus rede_status() { return status; }

#if HAS_WIFI
#include <ESPmDNS.h>
#include <WebServer.h>
#include <WiFi.h>
#include <time.h>

#ifndef HOSTNAME
#define HOSTNAME "olhos"
#endif
#ifndef DISPLAY_TZ
#define DISPLAY_TZ "<-03>3"  // Fortaleza (UTC-3); pode ser sobrescrito em wifi_secrets.h
#endif

#define RETRY_MS 20000  // sem IP depois disso: recomeça a conexão

static WebServer server(80);
static SetStateFn set_state_fn;
static GetAgentsFn get_agents_fn;
static const char *const *state_names;
static int n_states;
static bool services_up = false;
static ShowImageFn image_fn;
static GetSettingsFn settings_get;
static ApplySettingsFn settings_apply;
static GetTurnFn settings_turn;
static GetFlagFn settings_accel;
static GetFlagFn settings_clock_visible;

// upload da imagem: o corpo chega em pedaços e vai para um buffer na PSRAM
#define IMG_MAX (512 * 1024)
static uint8_t *up_buf;
static size_t up_len;
static bool up_overflow;

// eventos do Wi-Fi chegam em outra tarefa: passam por uma fila até rede_loop()
struct NetEv { arduino_event_id_t id; uint16_t reason; };
static QueueHandle_t evq;
static uint32_t attempt_ms = 0;
static uint16_t last_reason = 0;

static const char *reason_text(uint16_t r) {
  switch (r) {
    case 2: return "autenticacao expirou";
    case 3: case 8: return "saiu da rede";
    case 4: return "inativo";
    case 15: case 204: return "handshake falhou (senha?)";
    case 200: return "sinal perdido";
    case 201: return "rede nao encontrada";
    case 202: return "senha errada?";
    case 203: return "associacao falhou";
    case 205: return "conexao falhou";
    default: return nullptr;
  }
}

static String json_escape(const String &s) {
  String out;
  for (size_t i = 0; i < s.length(); i++) {
    char c = s[i];
    if (c == '"' || c == '\\') { out += '\\'; out += c; }
    else if ((uint8_t)c < 0x20) out += ' ';
    else out += c;
  }
  return out;
}

// "agentes" vem antes de "estado": o display.sh antigo lê a última ocorrência de "estado"
static String state_json(const display::Agent &top) {
  auto fields = [](const display::Agent &a) {
    return String("\"estado\":\"") + state_names[a.state] + "\",\"alvo\":\"" + json_escape(a.target) +
           "\",\"harness\":\"" + json_escape(a.harness) + "\",\"agente\":\"" + json_escape(a.name) + "\"";
  };
  const display::Agents &agents = get_agents_fn();
  String j = "{\"agentes\":[";
  for (int i = 0; i < agents.count(); i++) {
    if (i) j += ',';
    j += "{" + fields(agents.at(i)) + "}";
  }
  j += "]," + fields(top) + ",\"estados\":[";
  for (int i = 0; i < n_states; i++) {
    if (i) j += ',';
    j += '"'; j += state_names[i]; j += '"';
  }
  return j + "]}";
}

static String body_text(const String &body, const char *key) {
  char value[161];  // 40 caracteres de até 4 bytes
  display::json_text(body.c_str(), key, value, sizeof(value));
  return value;
}

static void apply(const Command &cmd) {
  String msg;
  const display::Agent *agent = nullptr;
  if (set_state_fn(cmd, agent, msg)) {
    server.send(200, "application/json",
                "{\"ok\":true," + state_json(agent ? *agent : get_agents_fn().current()).substring(1));
  } else {
    server.send(400, "application/json", "{\"ok\":false,\"erro\":\"" + json_escape(msg) + "\"}");
  }
}

static void handle_estado() {
  const bool post = server.method() == HTTP_POST;
  const char *state_arg = post ? "estado" : "set";
  if (server.hasArg(state_arg)) {  // formulário ou atalho do navegador
    apply({server.arg(state_arg), server.arg("alvo"), server.arg("harness"), server.arg("agente")});
  } else if (post) {
    // envie JSON (Content-Type: application/json) ou texto puro (text/plain);
    // corpo de formulário sem "=" é descartado pelo WebServer
    const String body = server.arg("plain");
    if (body.indexOf("\"estado\"") < 0) apply({body, "", "", ""});  // só o nome do estado
    else apply({body_text(body, "estado"), body_text(body, "alvo"), body_text(body, "harness"),
                body_text(body, "agente")});
  } else {
    server.send(200, "application/json", state_json(get_agents_fn().current()));
  }
}

static void handle_image_upload() {
  HTTPRaw &raw = server.raw();
  if (raw.status == RAW_START) {
    if (!up_buf) up_buf = (uint8_t *)heap_caps_malloc(IMG_MAX, MALLOC_CAP_SPIRAM);
    up_len = 0;
    up_overflow = !up_buf;
  } else if (raw.status == RAW_WRITE) {
    if (up_overflow || up_len + raw.currentSize > IMG_MAX) { up_overflow = true; return; }
    memcpy(up_buf + up_len, raw.buf, raw.currentSize);
    up_len += raw.currentSize;
  }
}

static void send_error(int code, const String &m) {
  server.send(code, "application/json", "{\"ok\":false,\"erro\":\"" + json_escape(m) + "\"}");
}

static void handle_settings() {
  if (server.method() != HTTP_GET && server.method() != HTTP_POST) {
    server.sendHeader("Allow", "GET, POST");
    return send_error(405, "use GET ou POST");
  }
  if (server.method() == HTTP_POST) {
    String type = server.header("Content-Type");
    int sep = type.indexOf(';');
    if (sep >= 0) type = type.substring(0, sep);
    type.trim();
    if (!type.equalsIgnoreCase("application/json")) return send_error(415, "envie application/json");
    if (server.args() != 1 || server.argName(0) != "plain") return send_error(400, "envie somente o corpo JSON");
    const String body = server.arg("plain");
    if (body.length() > 256) return send_error(413, "JSON maior que 256 bytes");
    display::Settings next;
    if (strlen(body.c_str()) != body.length() || !display::parse_settings(body.c_str(), settings_get(), next))
      return send_error(400, "ajustes invalidos: brilho 1..100, relogio true/false, estilo_relogio digital/analogico/hibrido, inatividade_segundos 1..3600, rotacao 0/90/180/270/auto, animacao por_agente/padrao");
    if (next.rotation == display::Rotation::Auto && !settings_accel() &&
        settings_get().rotation != display::Rotation::Auto)
      return send_error(503, "sensor de orientacao indisponivel; use rotacao manual");
    if (!settings_apply(next)) return send_error(500, "nao foi possivel salvar os ajustes");
  }

  const auto &s = settings_get();
  String out = "{\"ok\":true,\"brilho\":" + String(s.brightness);
  out += s.clock ? ",\"relogio\":true" : ",\"relogio\":false";
  out += ",\"estilo_relogio\":\"";
  out += display::clock_style_id(s.clock_style);
  out += "\",\"inatividade_segundos\":" + String(s.idle_seconds) + ",\"rotacao\":";
  out += s.rotation == display::Rotation::Auto ? String("\"auto\"") : String(display::rotation_degrees(s.rotation));
  out += s.default_face ? ",\"animacao\":\"padrao\"" : ",\"animacao\":\"por_agente\"";
  out += ",\"rotacao_atual\":" + String(settings_turn() * 90);
  out += settings_accel() ? ",\"rotacao_auto_disponivel\":true" : ",\"rotacao_auto_disponivel\":false";
  out += settings_clock_visible() ? ",\"relogio_visivel\":true" : ",\"relogio_visivel\":false";
  out += time(nullptr) >= 1704067200 ? ",\"hora_sincronizada\":true}" : ",\"hora_sincronizada\":false}";
  server.send(200, "application/json", out);
}

static void handle_image() {
  if (up_overflow) {
    up_len = 0;
    up_overflow = false;
    return send_error(413, "imagem maior que 512 KB");
  }
  if (up_len == 0) return send_error(400, "envie um JPEG no corpo com Content-Type: image/jpeg");
  // a query string não é lida quando o corpo vem cru: a duração vai no cabeçalho
  float secs = server.hasHeader("X-Segundos") ? server.header("X-Segundos").toFloat() : 5.f;
  secs = constrain(secs, 0.5f, 120.f);
  String msg;
  bool ok = image_fn && image_fn(up_buf, up_len, secs, msg);
  up_len = 0;
  if (!ok) return send_error(400, msg.length() ? msg : String("sem suporte a imagem"));
  server.send(200, "application/json",
              "{\"ok\":true,\"imagem\":\"" + json_escape(msg) + "\",\"segundos\":" + String(secs, 1) + "}");
}

static void handle_root() {
  server.sendHeader("Cache-Control", "no-cache");  // a página muda junto com o firmware
  server.send_P(200, "text/html; charset=utf-8", PAGINA);
}

static void handle_help() {
  String t = "olhos de robo\n\n"
             "GET  /                    pagina de configuracao\n"
             "GET  /estado              estado atual\n"
             "POST /estado              {\"estado\":\"<nome>\"}\n"
             "                          opcionais: alvo, harness, agente\n"
             "GET  /estado?set=<nome>   atalho para o navegador\n"
             "GET  /configuracoes      brilho, relogio, rotacao e animacao\n"
             "POST /configuracoes      ajustes parciais em JSON\n"
             "POST /imagem              corpo = JPEG (Content-Type: image/jpeg), X-Segundos: 5\n\n"
             "estados:";
  for (int i = 0; i < n_states; i++) { t += ' '; t += state_names[i]; }
  server.send(200, "text/plain; charset=utf-8", t + "\n");
}

bool rede_begin(SetStateFn set_fn, GetAgentsFn get_fn, const char *const *names, int n_names) {
  set_state_fn = set_fn;
  get_agents_fn = get_fn;
  state_names = names;
  n_states = n_names;

  evq = xQueueCreate(16, sizeof(NetEv));
  WiFi.onEvent([](arduino_event_id_t id, arduino_event_info_t info) {
    NetEv e = {id, 0};
    if (id == ARDUINO_EVENT_WIFI_STA_DISCONNECTED) e.reason = info.wifi_sta_disconnected.reason;
    xQueueSend(evq, &e, 0);
  });

  WiFi.mode(WIFI_STA);
  WiFi.setHostname(HOSTNAME);
  WiFi.setSleep(false);  // responde mais rápido aos comandos
  WiFi.setAutoReconnect(true);
  status = REDE_CONECTANDO;
  net_log("conectando em %s", WIFI_SSID);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  attempt_ms = millis();
  return true;
}

static void start_services() {
  if (services_up) return;
  if (MDNS.begin(HOSTNAME)) {
    MDNS.addService("http", "tcp", 80);
    MDNS.addService("olhos", "tcp", 80);
  } else {
    net_log("mDNS falhou");
  }
  server.on("/", handle_root);
  server.on("/ajuda", handle_help);
  server.on("/estado", handle_estado);
  server.on("/configuracoes", handle_settings);
  server.on("/imagem", HTTP_POST, handle_image, handle_image_upload);
  static const char *headers[] = {"X-Segundos", "Content-Type"};
  server.collectHeaders(headers, 2);
  server.onNotFound([] { server.send(404, "text/plain", "nao encontrado\n"); });
  server.begin();
  configTzTime(DISPLAY_TZ, "pool.ntp.org", "time.google.com");
  services_up = true;
}

void rede_set_image_handler(ShowImageFn fn) { image_fn = fn; }
void rede_set_settings_handlers(GetSettingsFn get, ApplySettingsFn apply, GetTurnFn turn,
                                GetFlagFn accel, GetFlagFn clock_visible) {
  settings_get = get; settings_apply = apply; settings_turn = turn; settings_accel = accel;
  settings_clock_visible = clock_visible;
}

void rede_loop() {
  NetEv e;
  while (xQueueReceive(evq, &e, 0) == pdTRUE) {
    switch (e.id) {
      case ARDUINO_EVENT_WIFI_STA_CONNECTED:
        net_log("associado, canal %d", WiFi.channel());
        break;
      case ARDUINO_EVENT_WIFI_STA_GOT_IP:
        status = REDE_CONECTADA;
        last_reason = 0;
        start_services();
        net_log("IP %s  %d dBm", WiFi.localIP().toString().c_str(), (int)WiFi.RSSI());
        net_log("http://%s.local", HOSTNAME);
        Serial.printf("API: http://%s.local/estado  (ou http://%s/estado)\n", HOSTNAME,
                      WiFi.localIP().toString().c_str());
        break;
      case ARDUINO_EVENT_WIFI_STA_DISCONNECTED: {
        if (status == REDE_CONECTADA) { status = REDE_CAIU; attempt_ms = millis(); }
        if (e.reason == last_reason) break;  // não repete a mesma falha a cada tentativa
        last_reason = e.reason;
        const char *t = reason_text(e.reason);
        if (t) net_log("%s", t);
        else net_log("desconectado (motivo %u)", e.reason);
      } break;
      default: break;
    }
  }

  if (status != REDE_CONECTADA) {
    uint32_t el = millis() - attempt_ms;
    static uint32_t last_sec = 0;
    if (el / 1000 != last_sec) {
      last_sec = el / 1000;
      net_log_live("aguardando... %us", (unsigned)last_sec);
    }
    if (el > RETRY_MS) {
      net_log("nova tentativa");
      WiFi.disconnect();
      WiFi.begin(WIFI_SSID, WIFI_PASS);
      attempt_ms = millis();
      last_reason = 0;
    }
  }
  if (services_up) server.handleClient();
}

#else  // sem wifi_secrets.h

bool rede_begin(SetStateFn, GetAgentsFn, const char *const *, int) {
  Serial.println("Wi-Fi: desligado (crie src/olhos/wifi_secrets.h a partir do .example)");
  return false;
}
void rede_loop() {}
void rede_set_image_handler(ShowImageFn) {}
void rede_set_settings_handlers(GetSettingsFn, ApplySettingsFn, GetTurnFn, GetFlagFn, GetFlagFn) {}

#endif
