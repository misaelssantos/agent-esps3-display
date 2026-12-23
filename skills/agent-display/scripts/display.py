#!/usr/bin/env python3
"""Set or read the state of the robot-eyes display (agent-display skill).

Usage:
  display.py status [-v]                     availability check: print current state (exit 1 if unreachable)
  display.py <estado> [alvo] [-v]            estado: ocioso | aguardando | processando | feliz | confuso
                                             | fora_do_ar | erro | recuperado (ou o nome do evento
                                             monitoring.target.down | monitoring.errors.new |
                                             monitoring.target.recovered); alvo: nome opcional na tela
             [--harness <h>] [--agente <a>]   who is speaking: harness (claude, hermes-agent, kiro...) and
                                             agent name (default, marketing...); defaults come from
                                             AGENT_DISPLAY_HARNESS and AGENT_DISPLAY_AGENT
  display.py imagem <arquivo> [segundos] [-v]  show an image for N seconds (default 5, 0.5..120)

Base URL: AGENT_DISPLAY_URL (default http://olhos.local). mDNS lookups can take
seconds, so the resolved IP is cached in <tmp>/agent-display.ip and reused; on
failure the name is re-resolved once. Setting a state or image exits 0 silently
when the display is unreachable (-v explains on stderr). Bad arguments exit 2.

Images: the display decodes baseline JPEG (max 512 KB) and fills its round
466x466 screen (center crop). With Pillow installed any format (PNG, WebP...)
is converted and resized automatically; without it, send a baseline JPEG.
"""
import io, json, os, socket, sys, tempfile, threading, urllib.parse, urllib.request

STATES = ("ocioso", "aguardando", "processando", "feliz", "confuso",
          "fora_do_ar", "erro", "recuperado",
          "monitoring.target.down", "monitoring.errors.new", "monitoring.target.recovered")
CACHE = os.path.join(tempfile.gettempdir(), "agent-display.ip")
SIZE = 466


def resolve(host, timeout):
    out = []

    def lookup():
        try:
            out.append(socket.gethostbyname(host))
        except OSError:
            pass

    t = threading.Thread(target=lookup, daemon=True)
    t.start()
    t.join(timeout)
    if not out:
        raise OSError("cannot resolve %s" % host)
    with open(CACHE, "w") as f:
        f.write("%s %s\n" % (host, out[0]))
    return out[0]


def cached(host):
    try:
        with open(CACHE) as f:
            h, ip = f.read().split()
        return ip if h == host else None
    except Exception:
        return None


def call(ip, port, path, body, headers, timeout):
    url = "http://%s%s%s" % (ip, ":%d" % port if port else "", path)
    req = urllib.request.Request(url, data=body, headers=headers, method="POST" if body else "GET")
    try:
        with urllib.request.urlopen(req, timeout=timeout) as r:
            return json.loads(r.read().decode() or "{}")
    except urllib.error.HTTPError as e:  # 400/413: the display answered, report its message
        return json.loads(e.read().decode() or "{}")


def load_image(path):
    """Return JPEG bytes ready for the display, or raise ValueError."""
    raw = open(path, "rb").read()
    try:
        from PIL import Image, ImageOps
    except ImportError:
        if raw[:2] != b"\xff\xd8":
            raise ValueError("not a JPEG; install Pillow to convert other formats")
        return raw
    im = Image.open(io.BytesIO(raw)).convert("RGB")
    im = ImageOps.fit(im, (SIZE, SIZE))  # fill the round screen, center crop
    buf = io.BytesIO()
    im.save(buf, "JPEG", quality=85, progressive=False)
    return buf.getvalue()


def take_option(args, name, default):
    """Remove `name value` from args and return the value; None if the value is missing."""
    if name not in args:
        return default
    i = args.index(name)
    value = args[i + 1] if i + 1 < len(args) else None
    del args[i:i + 2]
    return value


def main(argv):
    args = list(argv)
    who = {"harness": take_option(args, "--harness", os.environ.get("AGENT_DISPLAY_HARNESS", "")),
           "agente": take_option(args, "--agente", os.environ.get("AGENT_DISPLAY_AGENT", ""))}
    if None in who.values():
        print("--harness and --agente need a value", file=sys.stderr)
        return 2
    verbose = "-v" in args
    args = [a for a in args if a != "-v"]
    if not args:
        print(__doc__.strip(), file=sys.stderr)
        return 2
    cmd = args[0].strip().lower()
    headers, path = {}, "/estado"
    if cmd == "imagem" and len(args) in (2, 3):
        try:
            body = load_image(args[1])
            secs = float(args[2]) if len(args) == 3 else 5.0
        except (OSError, ValueError) as e:
            print("imagem: %s" % e, file=sys.stderr)
            return 2
        path = "/imagem"
        headers = {"Content-Type": "image/jpeg", "X-Segundos": "%g" % secs}
        timeout = 8  # upload + decode
    elif (len(args) == 1 and cmd == "status") or (len(args) in (1, 2) and cmd in STATES):
        req = {"estado": cmd}
        if len(args) == 2:
            req["alvo"] = args[1]  # nome do alvo mostrado embaixo dos olhos
        req.update({k: v for k, v in who.items() if v})
        body = None if cmd == "status" else json.dumps(req).encode()
        if body:
            headers = {"Content-Type": "application/json"}
        timeout = 5 if cmd == "status" else 2  # first check tolerates slow mDNS
    else:
        print("usage: display.py status | <estado> [alvo] [--harness h] [--agente a] | imagem <arquivo> [segundos]", file=sys.stderr)
        print("estados: %s" % ", ".join(STATES), file=sys.stderr)
        return 2

    u = urllib.parse.urlsplit(os.environ.get("AGENT_DISPLAY_URL", "http://olhos.local"))
    host, port = u.hostname or "olhos.local", u.port
    data, err = None, None
    ip = None if cmd == "status" else cached(host)
    for attempt in range(2):
        try:
            if ip is None:
                ip = resolve(host, 5 if cmd == "status" else 2)
            data = call(ip, port, path, body, headers, timeout)
            break
        except Exception as e:  # unreachable, timeout, bad JSON
            err, ip = e, None  # re-resolve once
    if data is None:
        if verbose:
            print("display unavailable at %s: %s" % (host, err), file=sys.stderr)
        return 1 if cmd == "status" else 0
    if data.get("ok") is False:
        print("display: %s" % data.get("erro", "erro"), file=sys.stderr)
        return 0
    if cmd == "status":
        print(data.get("estado", ""))
    elif verbose:
        print("display: %s (%s)" % (data.get("imagem") or data.get("estado", cmd), ip), file=sys.stderr)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
