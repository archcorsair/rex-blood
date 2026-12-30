# A pretend `tailscale`, and real Rex servers where it says machines are.
. /e2e/lib.sh
mkdir -p /srv/tls; cd /srv/tls
openssl req -x509 -newkey ec -pkeyopt ec_paramgen_curve:P-256 -nodes -keyout ca.key -out ca.crt -days 2 -subj /CN=e2e-ca 2>/dev/null
cert() { openssl req -newkey ec -pkeyopt ec_paramgen_curve:P-256 -nodes -keyout "$1.key" -out "$1.csr" -subj "/CN=$2" 2>/dev/null
  printf 'subjectAltName=DNS:%s\n' "$2" > "$1.ext"; openssl x509 -req -in "$1.csr" -CA ca.crt -CAkey ca.key -CAcreateserial -days 2 -extfile "$1.ext" -out "$1.crt" 2>/dev/null; }
cert served served.tail.test; cert strange elsewhere.tail.test
cp ca.crt /usr/local/share/ca-certificates/e2e.crt; update-ca-certificates >/dev/null 2>&1
# What `tailscale serve` does: TLS in front of a plain port.
cat > front.py <<'P'
import socket, ssl, sys, threading
host, cert, back = sys.argv[1], sys.argv[2], sys.argv[3]
c = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER); c.load_cert_chain(cert + ".crt", cert + ".key")
s = socket.create_server((host, 443))
def pump(a, b):
    try:
        while d := a.recv(65536): b.sendall(d)
    except OSError: pass
    try: b.shutdown(socket.SHUT_RDWR)
    except OSError: pass
def serve(conn):
    try: t = c.wrap_socket(conn, server_side=True)
    except OSError: return
    u = socket.create_connection((back, 7297)); threading.Thread(target=pump, args=(u, t), daemon=True).start(); pump(t, u)
while True: threading.Thread(target=serve, args=(s.accept()[0],), daemon=True).start()
P
peer=0
node() { peer=$((peer + 1)); [ -z "${4:-}" ] || host "$2" "$1.tail.test"
  peers="$peers${peers:+,}\"k$peer\":{\"HostName\":\"$1\",\"DNSName\":\"$1.tail.test.\",\"OS\":\"${5:-linux}\",\"Online\":$3,\"TailscaleIPs\":[\"$2\"]}"; }
serve_rex() { # DIR ADDRESS NAME
  useradd -m "$3"; install -m 755 "$1/rex" "/usr/local/bin/rex-$3"
  as "$3" "cd; nohup rex-$3 server run --restore=false --state-dir ~/st --listen unix:///home/$3/s.sock --extra-listen http://$2:7297 --allow-anonymous > ~/log 2>&1 &"
  within 20 "ss -ltn | grep -q '$2:7297'" || bad "$3's Rex server starts" "$(tail -5 /home/$3/log)"; }
peers=""
node plain 127.0.1.1 true resolves; serve_rex /rex0 127.0.1.1 plain
node served 127.0.1.2 true resolves; serve_rex /rex0 127.0.1.12 behind; python3 front.py 127.0.1.2 served 127.0.1.12 &
node strange 127.0.1.3 true resolves; python3 front.py 127.0.1.3 strange 127.0.1.12 &
node refuses 127.0.1.4 true resolves
node hangs 127.0.1.5 true resolves; python3 -c 'import socket,time
l=[socket.create_server(("127.0.1.5",p)) for p in (443,7297)]; time.sleep(600)' &
node web 127.0.1.6 true resolves; mkdir -p /srv/www; python3 -m http.server -b 127.0.1.6 -d /srv/www 7297 >/dev/null 2>&1 &
node nodns 127.0.1.1 true
node away 127.0.1.8 false resolves
node phone 127.0.1.9 true resolves iOS
i=0; for d in /rex1 /rex2; do i=$((i + 1)); [ -d $d ] && { node "old$i" "127.0.2.$i" true resolves; serve_rex $d "127.0.2.$i" "old$i"; }; done
sleep 0.5
printf '#!/bin/sh\n[ "$*" = "status --json" ] || exit 9\ncat /srv/status.json\n' > /usr/local/bin/tailscale; chmod 755 /usr/local/bin/tailscale
printf '{"BackendState":"Running","Self":{"HostName":"here","DNSName":"here.tail.test.","OS":"linux","Online":true},"CurrentTailnet":{"MagicDNSEnabled":true},"Peer":{%s}}' "$peers" > /srv/status.json
clients() { as plain 'rex-plain -S unix:///home/plain/s.sock api call client.list' 2>&1; }; sessions() { as plain 'rex-plain -S unix:///home/plain/s.sock api call session.list' 2>&1; }
s0=$(sessions)
out=$(as me 'driver discover' 2>&1); echo "$out" | sed 's/^/      /'
yes "the list comes first" "printf '%s' '$(printf '%s' "$out" | head -1)' | grep -q 'ms machines '"
hasnt "phones are left out" "$out" phone; hasnt "and this computer" "$out" "here="; has "an offline machine is listed" "$out" "away=offline"; hasnt "and not checked" "$out" "checked away"
has "a server on plain 7297" "$out" "checked plain.tail.test rex http://plain.tail.test:7297 api="
has "with its listeners" "$out" "anyone who can reach it"
has "a served name on 443" "$out" "checked served.tail.test rex https://served.tail.test api="
has "a certificate for another name" "$out" "checked strange.tail.test unknown: https 443: its certificate is for another name"
has "a machine that refuses" "$out" "checked refuses.tail.test nothing"
has "a server that hangs" "$out" "checked hangs.tail.test unknown: "; has "with the reason" "$(echo "$out" | grep hangs.tail.test\ unknown)" "timed out"
has "another web server" "$(echo "$out" | grep web.tail.test\ unknown)" "http 7297: another web server answers there (HTTP 404)"
has "a name that does not resolve goes by its IP" "$out" "checked nodns.tail.test rex http://127.0.1.1:7297"
[ -d /rex1 ] && has "an older build" "$out" "checked old1.tail.test rex http://old1.tail.test:7297 api="
[ -d /rex2 ] && has "another build" "$out" "checked old2.tail.test rex http://old2.tail.test:7297 api="
hang=$(echo "$out" | sed -n 's/^\([0-9]*\)ms checked hangs.*/\1/p'); found=$(echo "$out" | sed -n 's/^\([0-9]*\)ms checked plain.*/\1/p')
yes "answers do not wait for the one that hangs ($found ms, $hang ms)" "[ $found -lt 3000 ] && [ $hang -lt 12000 ]"
s1=$(sessions); yes "no session was made or attached" '[ "$s0" = "$s1" ]'; hasnt "no client stays" "$(clients)" "discovery"
out=$(as me 'driver check served.tail.test' 2>&1); has "a typed name finds the server" "$out" "checked rex https://served.tail.test"
printf '{"BackendState":"Stopped"}' > /srv/status.json; out=$(as me 'driver discover' 2>&1); has "Tailscale turned off" "$out" "no tailnet: Tailscale is turned off"
printf '#!/bin/sh\nsleep 60\n' > /usr/local/bin/tailscale; out=$(as me 'driver discover' 2>&1); has "Tailscale that hangs" "$out" "no tailnet: Tailscale didn't answer"
rm /usr/local/bin/tailscale; out=$(as me 'driver discover' 2>&1); has "no Tailscale" "$out" "no tailnet: Tailscale isn't installed"
finish
