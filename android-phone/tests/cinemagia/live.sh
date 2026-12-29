#!/bin/bash
# Live Cinemagia iframe/MP4 and classic IMDb trailer resolution.
# www.cinemagia.ro is often Cloudflare-blocked from datacenter IPs; the iframe and MP4 hosts are the playback path.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
CA="$ROOT/assets/cacert.pem"
UA_CH='Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/124.0.0.0 Safari/537.36'
UA_APP='StremioOrigin/0.1 (Android; phone)'
fail=0
say() { printf '%s\n' "$*"; }

say "== Cinemagia autocomplete (may be Cloudflare-blocked here) =="
ac=$(curl -sS -o /tmp/cine-live-ac.json -w '%{http_code}' --cacert "$CA" -A "$UA_CH" -H 'Referer: https://www.cinemagia.ro/' -H 'Accept-Language: ro-RO,ro;q=0.9' --max-time 20 \
  'https://www.cinemagia.ro/dispatcher.php?controller=HeaderAutocomplete&q=Inception' || echo 000)
say "autocomplete HTTP $ac"
if [ "$ac" = 200 ] && grep -q 'inception-inceputul-34077' /tmp/cine-live-ac.json; then
  say "ok  live autocomplete found Inception"
else
  say "note  live autocomplete not reachable from this host (HTTP $ac); fixture lookup still covers parsing"
fi

say "== Cinemagia iframe + MP4 =="
IF='https://video.cinemagia.ro/if/265781&_ref=1&movie_id=34077&width=640&height=390&allowfullscreen=1&skip_ads=1&skip_related=1&config_name=cinemagia_videojs&embed_js=0&id=cinemagiaObject265781'
ifc=$(curl -sS -o /tmp/cine-live-if.html -w '%{http_code}' --cacert "$CA" -A "$UA_CH" -H 'Referer: https://www.cinemagia.ro/' --max-time 20 "$IF")
if [ "$ifc" != 200 ] || ! grep -q 'content.video.imedia.ro/storage/movie/.*.mp4' /tmp/cine-live-if.html; then
  say "FAIL  iframe HTTP $ifc or no MP4 source"; fail=1
else
  mp4=$(python3 - <<'PY'
import re
from pathlib import Path
t=Path('/tmp/cine-live-if.html').read_text(errors='replace')
m=re.findall(r'https://content\.video\.imedia\.ro/storage/movie/[^"\']+\.mp4', t)
print(m[0] if m else '')
PY
)
  say "iframe MP4 $mp4"
  code=$(curl -sS -o /dev/null -w '%{http_code} %{content_type}' --cacert "$CA" -A "$UA_APP" --max-time 20 -L -r 0-1023 "$mp4")
  say "MP4 range $code"
  case "$code" in
    200*video/mp4*|206*video/mp4*) say "ok  Cinemagia MP4 reachable without Referer, app player UA" ;;
    *) say "FAIL  Cinemagia MP4 $code"; fail=1 ;;
  esac
fi

say "== Clayface latest trailer iframe + timestamped MP4 =="
CIF='https://video.cinemagia.ro/if/1rhacang3m'
cif=$(curl -sS -o /tmp/cine-live-clay.html -w '%{http_code}' --cacert "$CA" -A "$UA_CH" -H 'Referer: https://www.cinemagia.ro/' --max-time 20 "$CIF")
if [ "$cif" != 200 ] || ! grep -q '1rhacang3m_mp4_.*\.mp4' /tmp/cine-live-clay.html; then
  say "FAIL  Clayface iframe HTTP $cif or missing timestamped MP4"; fail=1
else
  python3 - <<'PY' || fail=1
import re
from pathlib import Path
t = Path('/tmp/cine-live-clay.html').read_text(errors='replace')
urls = re.findall(r'https://[^"\']+\.mp4', t)
print('clayface iframe mp4s', len(urls))
for u in urls:
    print(u)
if not any('1rhacang3m_mp4_' in u and u.endswith('.mp4') for u in urls):
    raise SystemExit(1)
Path('/tmp/cine-live-clay-mp4s.txt').write_text('\n'.join(urls) + '\n')
PY
  while IFS= read -r cmp4; do
    [ -n "$cmp4" ] || continue
    ccode=$(curl -sS -o /dev/null -w '%{http_code} %{content_type}' --cacert "$CA" -A "$UA_APP" --max-time 20 -L -r 0-1023 "$cmp4")
    say "Clayface MP4 range $cmp4 -> $ccode"
    case "$ccode" in
      200*video/mp4*|206*video/mp4*) say "ok  Clayface timestamped MP4 reachable" ;;
      *) say "FAIL  Clayface MP4 $ccode"; fail=1 ;;
    esac
  done < /tmp/cine-live-clay-mp4s.txt
fi

say "== classic IMDb trailer =="
im=$(curl -sS -o /tmp/imdb-live.json -w '%{http_code}' --cacert "$CA" -A 'Mozilla/5.0' -H 'x-imdb-client-name: imdb-web-next' -H 'Content-Type: application/json' --max-time 20 \
  -d '{"query":"query{title(id:\"tt1375666\"){primaryVideos(first:3){edges{node{name{value} playbackURLs{url mimeType videoDefinition}}}}}}"}' \
  'https://api.graphql.imdb.com/')
if [ "$im" != 200 ]; then say "FAIL  IMDb GraphQL HTTP $im"; fail=1
else
  python3 - <<'PY' || fail=1
import json
from pathlib import Path
j=json.loads(Path('/tmp/imdb-live.json').read_text())
urls=[]
for e in j['data']['title']['primaryVideos']['edges']:
    for p in e['node']['playbackURLs']:
        if p.get('url'): urls.append(p)
hls=next((p['url'] for p in urls if p.get('mimeType')=='application/x-mpegurl'), '')
mp4=next((p['url'] for p in urls if p.get('mimeType')=='video/mp4'), '')
Path('/tmp/imdb-live-urls.txt').write_text(hls+'\n'+mp4+'\n')
print('imdb videos', len(j['data']['title']['primaryVideos']['edges']), 'hls', bool(hls), 'mp4', bool(mp4))
if not hls and not mp4: raise SystemExit(1)
PY
  HLS=$(sed -n '1p' /tmp/imdb-live-urls.txt); MP4=$(sed -n '2p' /tmp/imdb-live-urls.txt)
  if [ -n "$HLS" ]; then
    hc=$(curl -sS -o /tmp/imdb-live.m3u8 -w '%{http_code}' --cacert "$CA" -A 'Mozilla/5.0 (Web0S; Linux) StremioOrigin' --max-time 20 "$HLS")
    if [ "$hc" = 200 ] && grep -q '#EXTM3U' /tmp/imdb-live.m3u8; then say "ok  classic IMDb HLS playlist"
    else say "FAIL  IMDb HLS HTTP $hc"; fail=1; fi
  fi
  if [ -n "$MP4" ]; then
    mc=$(curl -sS -o /dev/null -w '%{http_code} %{content_type}' --cacert "$CA" -A "$UA_APP" --max-time 20 -L -r 0-1023 "$MP4")
    say "IMDb MP4 range $mc"
    case "$mc" in
      200*|206*) say "ok  classic IMDb MP4 reachable with the phone player UA" ;;
      *) say "FAIL  IMDb MP4 $mc"; fail=1 ;;
    esac
  fi
fi

if [ "$fail" != 0 ]; then say "live checks failed"; exit 1; fi
say "live checks passed"
