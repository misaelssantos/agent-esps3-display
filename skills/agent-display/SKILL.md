---
name: agent-display
description: Show your own working status (thinking/working, waiting for the user, success, error/confused, idle) on a physical ESP32 "robot eyes" display on the local network, if one is reachable. Use at the start of a session to check for the display, then on major task transitions (start working, ask the user something, finish, fail). Silently skip if the display is not reachable.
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

Expected: `{"estado":"ocioso","estados":["ocioso","aguardando","processando","feliz","confuso"]}`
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

## 3. Rules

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

## 4. Commands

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
| `POST /estado` with JSON `{"estado":"<name>"}` | Set state → 200 `{"ok":true,...}`, unknown → 400 `{"ok":false,"erro":"..."}` |
| `GET /estado?set=<name>` | Same as POST (browser shortcut) |

No authentication; LAN only. If `olhos.local` does not resolve on the user's network, the user can
set `AGENT_DISPLAY_URL=http://<ip-of-the-board>`. The device also advertises DNS-SD `_olhos._tcp`.
