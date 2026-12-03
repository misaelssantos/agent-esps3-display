#!/bin/sh
# Set or read the robot-eyes display state (agent-display skill).
# Usage: display.sh status   |   display.sh <estado> [alvo]
#        estado: ocioso|aguardando|processando|feliz|confuso|fora_do_ar|erro|recuperado
#                or monitoring.target.down|monitoring.errors.new|monitoring.target.recovered
#        display.sh imagem <arquivo.jpg> [segundos]   (baseline JPEG, ideally 466x466, max 512 KB)
# Base URL: $AGENT_DISPLAY_URL (default http://olhos.local). mDNS can be slow, so the IP that
# curl connected to is cached in ${TMPDIR:-/tmp}/agent-display.ip and reused (re-resolved once
# on failure). Setting a state exits 0 silently when unreachable; `status` exits 1.
BASE="${AGENT_DISPLAY_URL:-http://olhos.local}"; BASE="${BASE%/}"
HOSTPORT="${BASE#*://}"; HOST="${HOSTPORT%%:*}"; PORT=""
[ "$HOST" != "$HOSTPORT" ] && PORT=":${HOSTPORT#*:}"
CACHE="${TMPDIR:-/tmp}/agent-display.ip"

# req <timeout> <url> [json]: prints "<body>\n<ip>"
req() {
  if [ -n "$IMG" ]; then
    curl -s -m "$1" -w '\n%{remote_ip}' -X POST "$2/imagem" -H 'Content-Type: image/jpeg' \
      -H "X-Segundos: ${SECS:-5}" --data-binary "@$IMG"
  elif [ -n "$3" ]; then
    curl -s -f -m "$1" -w '\n%{remote_ip}' -X POST "$2/estado" \
      -H 'Content-Type: application/json' -d "$3"
  else
    curl -s -f -m "$1" -w '\n%{remote_ip}' "$2/estado"
  fi
}

case "$1" in
  status) T=5; JSON="" ;;
  ocioso|aguardando|processando|feliz|confuso|fora_do_ar|erro|recuperado|monitoring.target.down|monitoring.errors.new|monitoring.target.recovered)
    T=2
    if [ -n "$2" ]; then
      A=$(printf '%s' "$2" | sed 's/\\/\\\\/g; s/"/\\"/g')   # escapa \ e " para JSON
      JSON="{\"estado\":\"$1\",\"alvo\":\"$A\"}"
    else
      JSON="{\"estado\":\"$1\"}"
    fi ;;
  imagem) [ -f "$2" ] || { echo "imagem: arquivo nao encontrado: $2" >&2; exit 2; }
          T=8; IMG="$2"; SECS="$3"; JSON="-" ;;
  *) echo "usage: display.sh status | <estado> [alvo] | imagem <arquivo> [segundos]" >&2; exit 2 ;;
esac

OUT=""
if [ -n "$JSON" ] && [ -f "$CACHE" ]; then
  read -r CH CIP < "$CACHE"
  case "$CIP" in *:*) CIP="[$CIP]" ;; esac   # IPv6
  [ "$CH" = "$HOST" ] && { OUT=$(req "$T" "http://$CIP$PORT" "$JSON") || OUT=""; }
fi
[ -z "$OUT" ] && { OUT=$(req "$T" "$BASE" "$JSON") || OUT=""; }   # (re)resolve via the name
if [ -z "$OUT" ]; then [ "$1" = status ] && exit 1; exit 0; fi

IP=$(printf '%s\n' "$OUT" | tail -n 1)
[ -n "$IP" ] && printf '%s %s\n' "$HOST" "$IP" > "$CACHE"
[ "$1" = status ] && printf '%s\n' "$OUT" | sed -n 's/.*"estado": *"\([a-z]*\)".*/\1/p'
exit 0
