#!/usr/bin/env python3
"""Set or read the state of the robot-eyes display (agent-display skill).

Usage:
  display.py status [-v]     availability check: print current state (exit 1 if unreachable)
  display.py <estado> [-v]   estado: ocioso | aguardando | processando | feliz | confuso

Base URL: AGENT_DISPLAY_URL (default http://olhos.local). mDNS lookups can take
seconds, so the resolved IP is cached in <tmp>/agent-display.ip and reused; on
failure the name is re-resolved once. Setting a state exits 0 silently when the
display is unreachable (-v explains on stderr). Unknown state names exit 2.
"""
import json, os, socket, sys, tempfile, threading, urllib.parse, urllib.request

STATES = ("ocioso", "aguardando", "processando", "feliz", "confuso")
CACHE = os.path.join(tempfile.gettempdir(), "agent-display.ip")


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


def call(ip, port, body, timeout):
    url = "http://%s%s/estado" % (ip, ":%d" % port if port else "")
    hdr = {"Content-Type": "application/json"} if body else {}
    req = urllib.request.Request(url, data=body, headers=hdr, method="POST" if body else "GET")
    with urllib.request.urlopen(req, timeout=timeout) as r:
        return json.loads(r.read().decode() or "{}")


def main(argv):
    verbose = "-v" in argv
    args = [a for a in argv if a != "-v"]
    if len(args) != 1:
        print(__doc__.strip(), file=sys.stderr)
        return 2
    cmd = args[0].strip().lower()
    if cmd != "status" and cmd not in STATES:
        print("unknown state: %s (valid: %s)" % (cmd, ", ".join(STATES)), file=sys.stderr)
        return 2
    u = urllib.parse.urlsplit(os.environ.get("AGENT_DISPLAY_URL", "http://olhos.local"))
    host, port = u.hostname or "olhos.local", u.port
    body = None if cmd == "status" else json.dumps({"estado": cmd}).encode()
    timeout = 5 if cmd == "status" else 2  # first check tolerates slow mDNS

    data, err = None, None
    ip = None if cmd == "status" else cached(host)
    for attempt in range(2):
        try:
            if ip is None:
                ip = resolve(host, timeout)
            data = call(ip, port, body, timeout)
            break
        except Exception as e:  # unreachable, timeout, HTTP error, bad JSON
            err, ip = e, None  # re-resolve once
    if data is None:
        if verbose:
            print("display unavailable at %s: %s" % (host, err), file=sys.stderr)
        return 1 if cmd == "status" else 0
    if cmd == "status":
        print(data.get("estado", ""))
    elif verbose:
        print("display: %s (%s)" % (data.get("estado", cmd), ip), file=sys.stderr)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
