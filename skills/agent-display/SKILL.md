---
name: agent-display
description: Show your own working status (thinking/working, waiting for the user, success, error/confused, idle) on a physical ESP32 "robot eyes" display on the local network, if one is reachable. Use at the start of a session to check for the display, then on major task transitions (start working, ask the user something, finish, fail). Also use it to surface monitoring events (target down, new errors, target recovered) with the affected target's name. It can also show an image (chart, screenshot, photo) for a few seconds. Silently skip if the display is not reachable.
---

# agent-display

A small round AMOLED screen (ESP32-S3) on the user's desk shows animated robot eyes.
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

Expected: `{"estado":"ocioso","alvo":"","estados":["ocioso","aguardando","processando","feliz","confuso","fora_do_ar","erro","recuperado"]}`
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
python scripts/display.py monitoring.target.down api.example.com
python scripts/display.py erro "checkout: 12 novos erros"
python scripts/display.py recuperado api.example.com
curl -s -m 2 -X POST "http://<ip>/estado" -H 'Content-Type: application/json' \
  -d '{"estado":"monitoring.target.down","alvo":"api.example.com"}'
```

- `alvo` is optional and works with any state. Keep it short: up to 16 characters show large, up
  to ~25 smaller, longer names are cut and end in `..`. Accents are shown without the accent; other
  non-ASCII characters become `?`.
- Only one target is shown at a time: the last one sent. If several are down, send the most
  important one, or a summary such as `3 alvos fora`.
- `fora_do_ar` stays on screen on purpose. When the target comes back, send `recuperado` (or
  `monitoring.target.recovered`) with the same `alvo`.
- An `erro` alert comes back to whatever was on screen before, so it never hides a target that is
  still down.
- These events are about systems you monitor, not about your own work: keep using section 2 for
  your own status. A monitoring event wins over your own status while it lasts.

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
or until anything else replaces it (a new state, another image, a touch on the screen); then the
eyes come back.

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

## 6. Commands

Preferred (stdlib Python, works on Windows/macOS/Linux; paths relative to this skill folder):

```bash
python scripts/display.py processando     # exit 0 even if unreachable; -v explains on stderr
sh scripts/display.sh feliz               # curl version, same caching
```

`display.py` exits 2 for unknown state names.

bash / curl (replace `<ip>` with the IP from the check):

```bash
curl -s -m 2 -X POST "http://<ip>/estado" \
  -H 'Content-Type: application/json' -d '{"estado":"processando"}' >/dev/null 2>&1 || true
```

PowerShell:

```powershell
try { Invoke-RestMethod -Method Post -Uri 'http://<ip>/estado' -ContentType 'application/json' `
        -Body '{"estado":"processando"}' -TimeoutSec 2 | Out-Null } catch {}
```

## API reference

| Request | Effect |
|---|---|
| `GET /estado` | Current state and the list of valid states |
| `POST /estado` with JSON `{"estado":"<name>","alvo":"<optional target>"}` | Set state (or monitoring event name) → 200 `{"ok":true,...}`, unknown → 400 `{"ok":false,"erro":"..."}` |
| `GET /estado?set=<name>&alvo=<target>` | Same as POST (browser shortcut) |
| `POST /imagem` with a JPEG body, `Content-Type: image/jpeg`, optional `X-Segundos: <n>` | Show the image for n seconds (default 5) or until another action |

No authentication; LAN only. If `olhos.local` does not resolve on the user's network, the user can
set `AGENT_DISPLAY_URL=http://<ip-of-the-board>`. The device also advertises DNS-SD `_olhos._tcp`.
