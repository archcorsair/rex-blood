# What ends a tunnel is reported, and nothing outlives it.
. /e2e/lib.sh
start_sshd 22 plain; host 127.0.1.1 box; account ann /bin/bash; allow ann; rex_server ann; trust ssh://ann@box >/dev/null
base=/tmp/rex-blood-$(id -u me)
hold d ssh://ann@box; heard 15 d ready || bad "the tunnel opens" "$(cat /tmp/d.log)"
yes "its folder is private" "[ \$(stat -c %a:%U $base) = 700:me ] && [ \$(stat -c %a:%U \$(dirname $(sock d))) = 700:me ]"
yes "a remote cat holds it" "pgrep -u ann -x cat >/dev/null"
pkill -u ann sshd; heard 5 d "ended Unreachable" && ok "a dropped connection is reported" || bad "a dropped connection is reported" "$(cat /tmp/d.log)"
yes "and its socket is gone" "[ ! -e '$(sock d)' ]"

hold r ssh://ann@box; heard 15 r ready; kill $(cat /home/ann/rex.pid); within 5 "! pgrep -u ann -x rex >/dev/null"
as me "python3 -c \"import socket;s=socket.socket(socket.AF_UNIX);s.connect('$(sock r)');s.recv(1)\""
heard 5 r "refused ForwardRefused" && ok "a server that stopped is told from a dead tunnel" || bad "a server that stopped is told from a dead tunnel" "$(cat /tmp/r.log)"
yes "while the tunnel stands" "[ -S '$(sock r)' ]"; drop r
within 3 "! pgrep -u ann -x cat >/dev/null"; yes "closing ends the login over there" "! pgrep -u ann -x cat >/dev/null"

rm -rf /home/ann/.local/state/rex/run; rex_server ann
hold k ssh://ann@box; heard 15 k ready; left=$(sock k); kill -9 $(cat /tmp/k.pid)
within 5 "! pgrep -u me -x ssh >/dev/null"; yes "a crash here ends ssh" "! pgrep -u me -x ssh >/dev/null"
within 5 "! pgrep -u ann -x cat >/dev/null"; yes "and the login over there" "! pgrep -u ann -x cat >/dev/null"
hold n ssh://ann@box; heard 15 n ready && ok "the next tunnel opens" || bad "the next tunnel opens" "$(cat /tmp/n.log)"
yes "and clears the crashed one's folder away" "[ ! -e '$(dirname "$left")' ]"
hold m ssh://ann@box; heard 15 m ready; yes "two tunnels to one machine stand side by side" "[ -S '$(sock n)' ] && [ -S '$(sock m)' ] && [ '$(sock n)' != '$(sock m)' ]"
drop n; drop m; yes "nothing is left behind" "[ -z \"\$(find $base -mindepth 1 -type d)\" ] && ! pgrep -u me -x ssh >/dev/null"
finish
