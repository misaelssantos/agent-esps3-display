---
name: agent-display
description: Use when a physical ESP32 robot-eyes display should show agent status, monitoring events, or a temporary image, or when the user asks about its brightness, digital, analog, or hybrid clock screensaver, inactivity delay, screen rotation, accelerometer, or shake animation.
---

# agent-display

A small round AMOLED screen (ESP32-S3) on the user's desk shows animated robot eyes, or a face of its
own for some agents (Claude and Hermes). Several agents can share it.
You can change its expression with one HTTP call so the user sees, at a glance, what you are doing.
This is purely cosmetic: it must never slow down, block or fail the user's task.

Base URL: `$AGENT_DISPLAY_URL` if set, otherwise `http://olhos.local`.

## 1. Availability check (once per session)

Resolving `olhos.local` (mDNS) can take 0.2-3+ s and varies per call; a direct IP answers in
~0.2 s. So: check once with a generous timeout, then talk to the IP.

The bundled script does all of this (resolves once, caches the IP in
`<tmp>/agent-display.ip`, re-resolves once if a later call fails):

```bash
python scripts/display.py status    # prints the current state, exit 0; exit 1 if unreachable
```

Manual equivalent:

```bash
curl -s -m 5 -w '\n%{remote_ip}\n' "${AGENT_DISPLAY_URL:-http://olhos.local}/estado"
```

Expected: `{"agentes":[],"estado":"ocioso","alvo":"","harness":"","agente":"","estados":["ocioso","aguardando","processando","feliz","confuso","fora_do_ar","erro","recuperado"]}`
followed by the board's IP. If you are not using the script, remember that IP and use
`http://<ip>` as the base URL for the rest of the session.

- Got JSON with `"estado"` → the display is available for this session.
- Timeout, DNS failure, connection refused, anything else → **not available**. Do not call it
  again for the rest of the session, do not retry, do not loop, and do not mention it to the user
  unless they ask about the display.

## 2. Which state to send

State names are Portuguese; they are the API values. Send exactly these strings.

| Your situation | State |
|---|---|
| Starting a task, running tools, reading code, thinking | `processando` |
| Asking the user a question, waiting for approval, input or a decision | `aguardando` |
| Task finished successfully | `feliz` (optionally `ocioso` later, e.g. at the next idle moment) |
| Error, blocked, unsure how to proceed, tests failing, task aborted | `confuso` |
| Idle, nothing to do, end of session | `ocioso` |

### Identify yourself

Add who you are to **every** state you send, always with the same values. Both fields are optional;
without them you appear as an anonymous agent with the robot eyes.

| Field | Value |
|---|---|
| `harness` | The program you run in, lowercase: `claude` for Claude Code, `hermes-agent` for Hermes Agent, otherwise its own name (`kiro`, `openbot`...) |
| `agente` | Your agent or profile name, such as `marketing` or `agente pessoal`; `default` if you have none |

```bash
python scripts/display.py --harness claude --agente default processando
curl -s -m 2 -X POST "http://<ip>/estado" -H 'Content-Type: application/json' \
  -d '{"estado":"processando","harness":"claude","agente":"default"}'
```

Instead of the options, you can set `AGENT_DISPLAY_HARNESS` and `AGENT_DISPLAY_AGENT`.

- `claude` and `hermes-agent` have their own faces. Any other harness shows the robot eyes: nothing fails. With the setting `animacao: "padrao"` every agent shows the robot eyes; keep sending your identity anyway.
- The agent name appears small at the bottom. Up to 24 characters; accents are removed.
- With more than one agent, they take turns of 6 s, with one dot per agent at the bottom. While any
  agent is busy, those in `feliz` or `ocioso` show once and then leave the rotation, so send `feliz` or
  `ocioso` when you finish. A new state
  shows right away, so never resend a state just to stay on screen.
- Your state only replaces your own: it does not clear another agent's.
- An agent that sends nothing for 30 minutes leaves the screen (unless it is `fora_do_ar`) and comes
  back with its next state. Up to 8 agents fit.

## 3. Monitoring events

If you watch services, alerts or health checks (or relay events from a monitoring tool), show
them on the display. Send the event name or the state name, plus the optional `alvo` (the affected
target: host, service, URL, job), which appears under the eyes.

| Event | State | Animation | How long |
|---|---|---|---|
| `monitoring.target.down` | `fora_do_ar` | Startled eyes turn into a red X, red alarm ring pulsing, ▼ at the top | Stays until another state arrives |
| `monitoring.errors.new` | `erro` | Glitch, frowning amber eyes, blinking "!" | ~3 s, then returns to the previous state (and its `alvo`) |
| `monitoring.target.recovered` | `recuperado` | Green ring closes around, the X turns into happy bouncing eyes with sparkles | ~4 s, then `ocioso` |

```bash
python scripts/display.py --harness "<harness>" --agente monitor monitoring.target.down api.example.com
python scripts/display.py --harness "<harness>" --agente monitor erro "checkout: 12 novos erros"
python scripts/display.py --harness "<harness>" --agente monitor recuperado api.example.com
curl -s -m 2 -X POST "http://<ip>/estado" -H 'Content-Type: application/json' \
  -d '{"estado":"monitoring.target.down","alvo":"api.example.com","harness":"<harness>","agente":"monitor"}'
```

- `alvo` is optional and works with any state. Keep it short: up to 16 characters show large, up
  to ~25 smaller, longer names are cut and end in `..`. Accents are shown without the accent; other
  non-ASCII characters become `?`.
- Each agent shows one target at a time: the last one it sent. If several are down, send the most
  important one, or a summary such as `3 alvos fora`.
- `fora_do_ar` stays on screen on purpose. When the target comes back, send `recuperado` (or
  `monitoring.target.recovered`) with the same `alvo`, `harness` and `agente`.
- After an `erro` alert, your agent returns to the state it had before, so it never hides a target that
  is still down.
- These events are about systems you monitor, not about your own work: keep using section 2 for
  your own status. If you do both, send monitoring events with a different `agente` (for example
  `monitor`), so your own status does not replace a target that is still down.

## 4. Rules

- **Send only on transitions.** One call when the state changes, not on every tool call or message.
  If you are already `processando`, stay there across many tool calls.
- **Fire and forget.** Use the IP and a 2 s timeout, ignore the response and any error. Never wait
  on it, never let a failure change what you do for the user.
- **Skip trivial turns.** A one-line answer or a quick chat reply does not need a state change.
- **Keep it cheap.** No polling, no status reads after the initial check, no extra output to the user
  about the display.
- If a call fails, re-resolve the name once (the script does this). If that also fails, stop using
  the display for the rest of the session.
- Always POST JSON with `Content-Type: application/json`.

## 5. Showing an image

The display can show a picture for a few seconds instead of the eyes: a chart you generated, a
screenshot of the result, a logo, a photo the user asked to see. It stays until the time runs out
or until anything else replaces it (a new state, another image, a touch on the screen). When it
expires, the display resumes the eyes or shows the clock if the enabled screensaver is already due.

- Use it only when the picture itself is useful to the user at that moment (they asked for it, or it
  sums up a result better than words). Never for decoration on every step, never in a loop.
- Format: baseline JPEG, up to 512 KB. The screen is round, 466x466: the image is scaled down to
  fill it and the edges are cropped, so keep the subject in the center. The bundled `display.py`
  converts and resizes any format (PNG, WebP, progressive JPEG...) when Pillow is installed.
- Duration: header `X-Segundos` (0.5–120, default 5). A query string is ignored on this endpoint.
- Sending a state right after an image replaces it immediately, so show the image after your
  final state change (for example `feliz`, then the image).

```bash
python scripts/display.py imagem result.png 8     # exit 0 even if unreachable; errors on stderr
sh scripts/display.sh imagem result.jpg 8         # curl version: send a baseline JPEG yourself
curl -s -m 8 -X POST "http://<ip>/imagem" -H 'Content-Type: image/jpeg' -H 'X-Segundos: 8' \
  --data-binary @result.jpg
```

```powershell
Invoke-RestMethod -Method Post -Uri 'http://<ip>/imagem' -ContentType 'image/jpeg' `
  -Headers @{ 'X-Segundos' = '8' } -InFile result.jpg -TimeoutSec 8
```

Responses: 200 `{"ok":true,"imagem":"466x466","segundos":8.0}`; 400 `{"ok":false,"erro":"..."}`
(not a baseline JPEG, empty body); 413 if larger than 512 KB.

## 6. Display settings

Swipe down from the top to open **Ajustes** at **Brilho**. Swipe left to reach **Relógio** and **Rotação**, or right to go back. Start the swipe outside the brightness slider to change pages. **X** or 15 seconds without touch returns to the eyes and starts the separate clock screensaver timer.

On **Relógio**, tap the current style to cycle through **Digital**, **Analógico**, and **Híbrido**.
The hybrid face shows local time in red, the date in green, and agent state, Wi-Fi, and the current target in amber.

The user can also change settings in a browser at the display's base URL (`http://olhos.local/`).

The page, panel and API share persistent settings (`animacao` is not on the touch panel). Only change them when the user asks. Use `GET /configuracoes` to inspect them and `POST /configuracoes` with a JSON object containing only the fields to change.

| Field | Accepted values | Default |
|---|---|---|
| `brilho` | Integer 1–100 (%) | 100 |
| `relogio` | Boolean `true` / `false` | `false` |
| `estilo_relogio` | `"digital"`, `"analogico"`, or `"hibrido"` | `"digital"` |
| `inatividade_segundos` | Integer 1–3600: delay **before** the clock appears | 60 |
| `rotacao` | Number 0, 90, 180, 270, or string `"auto"` | 0 |
| `animacao` | `"por_agente"` (face chosen by `harness`) or `"padrao"` (robot eyes for every agent) | `"por_agente"` |

```bash
base="${AGENT_DISPLAY_URL:-http://olhos.local}"
curl -fsS -m 5 "$base/configuracoes"
curl -fsS -m 5 -X POST "$base/configuracoes" -H 'Content-Type: application/json' \
  -d '{"relogio":true,"estilo_relogio":"hibrido"}'
```

Both responses include the settings and read-only `rotacao_atual` (degrees), `rotacao_auto_disponivel`, `hora_sincronizada`, and `relogio_visivel`. Do not send those read-only fields back in a POST. Invalid fields or values return **400** and leave every setting unchanged. A **404** means the route isn't present in the installed firmware; **503** when enabling `"auto"` means use a manual angle.

The clock uses the device's network-synchronized local time (Fortaleza by default). With several agents, a tap shows the next one. A tap or state command wakes the eyes, and monitoring alerts and temporary images take priority. In automatic rotation, a stable tilt changes the orientation; when the display lies flat, it keeps its last angle. Use a manual angle to lock it.

### Testing the accelerometer

- **Auto rotation:** with **Auto** selected, hold the display upright by its edges, rotate it a quarter turn, and hold it still for a second. `GET /configuracoes` reports the resolved `rotacao_atual`; `rotacao_auto_disponivel` by itself does not confirm that the display changed angle.
- **Shake animation:** with the eyes or clock visible, shake the display firmly from side to side for about a second. The dizzy eyes and orbiting stars last 15 seconds. Picking up or repositioning the display should not trigger the effect. It works with manual rotation too, but does not interrupt alerts, temporary images, or the settings panel.
- **USB diagnostics:** at 115200 baud, send `acel` and Enter to read X, Y, and Z in g. The serial log also reports a detected shake. The shake animation is triggered by physical movement, not by an HTTP command.

## 7. Commands

Preferred (stdlib Python, works on Windows/macOS/Linux; paths relative to this skill folder):

```bash
python scripts/display.py --harness "<harness>" --agente "<agente>" processando   # exit 0 even if unreachable; -v explains on stderr
sh scripts/display.sh --harness "<harness>" --agente "<agente>" feliz          # curl version, same caching
```

`display.py` exits 2 for unknown state names.

bash / curl (replace `<ip>` with the IP from the check, and `<harness>` and `<agente>` with your own
identity from section 2, in every example):

```bash
curl -s -m 2 -X POST "http://<ip>/estado" \
  -H 'Content-Type: application/json' -d '{"estado":"processando","harness":"<harness>","agente":"<agente>"}' >/dev/null 2>&1 || true
```

PowerShell:

```powershell
try { Invoke-RestMethod -Method Post -Uri 'http://<ip>/estado' -ContentType 'application/json' `
        -Body '{"estado":"processando","harness":"<harness>","agente":"<agente>"}' -TimeoutSec 2 | Out-Null } catch {}
```

## API reference

| Request | Effect |
|---|---|
| `GET /estado` | Agent on screen (`estado`, `alvo`, `harness`, `agente`), every agent in `agentes`, and the list of valid states |
| `POST /estado` with JSON `{"estado":"<name>","alvo":"<optional target>","harness":"<optional>","agente":"<optional>"}` | Set state (or monitoring event name) → 200 `{"ok":true,...}`, unknown → 400 `{"ok":false,"erro":"..."}` |
| `GET /estado?set=<name>&alvo=<target>&harness=<h>&agente=<a>` | Same as POST (browser shortcut) |
| `POST /imagem` with a JPEG body, `Content-Type: image/jpeg`, optional `X-Segundos: <n>` | Show the image for n seconds (default 5) or until another action |
| `GET /configuracoes` / `POST /configuracoes` | Read / partially update persistent display settings (section 6) |

No authentication; LAN only. If `olhos.local` does not resolve on the user's network, the user can
set `AGENT_DISPLAY_URL=http://<ip-of-the-board>`. The device also advertises DNS-SD `_olhos._tcp`.
