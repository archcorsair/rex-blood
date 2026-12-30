# Every way a connection fails says which one it was.
. /e2e/lib.sh
start_sshd 22 plain; start_sshd 2200 closed "AllowStreamLocalForwarding no"; host 127.0.1.1 box
account ann /bin/bash; allow ann; account eve /bin/bash; account norex /bin/bash no-rex; allow norex; account idle /bin/bash; allow idle
rex_server ann; trust ssh://ann@box >/dev/null; trust ssh://ann@box:2200 >/dev/null
says() { out=$(as me "driver connect $2" 2>&1); has "$1" "$out" "$3"; }
says "a refused login" ssh://eve@box "ended AuthRefused"
has "in ssh's own words" "$out" "Permission denied (publickey)"
says "no Rex on the machine" ssh://norex@box "Rex isn't installed for norex on box"
says "Rex without a server" ssh://idle@box "No Rex server is running for idle on box"
yes "which was not started" "! pgrep -u idle rex >/dev/null && [ -z \"\$(find /home/idle -type s)\" ]"
says "a named socket that is not there" ssh://ann@box/run/none.sock "ended MissingSocket"
says "a name that does not resolve" ssh://ann@nowhere "ended Unreachable"
says "a port nobody listens on" ssh://ann@box:9 "ended Unreachable"
as me 'driver connect ssh://ann@-oProxyCommand=touch\ /tmp/pwned' >/dev/null 2>&1; yes "an option in place of a host never runs" "[ ! -e /tmp/pwned ]"
out=$(as me 'mkdir -p /tmp/empty; PATH=/tmp/empty /usr/local/bin/driver connect ssh://ann@box' 2>&1); has "ssh missing here" "$out" "ended SshMissing"
real=/home/ann/.local/state/rex/run/server.sock
hold n "ssh://ann@box$real"; heard 15 n "ready .* $real" && ok "a named socket that is there" || bad "a named socket that is there" "$(cat /tmp/n.log)"; drop n
hold c ssh://ann@box:2200; heard 15 c ready; as me "python3 -c \"import socket;s=socket.socket(socket.AF_UNIX);s.connect('$(sock c)');s.recv(1)\""
heard 5 c "refused ForwardRefused" && ok "a machine that forbids forwarding" || bad "a machine that forbids forwarding" "$(cat /tmp/c.log)"; drop c
yes "nothing is left behind" "[ -z \"\$(find /tmp/rex-blood-* -mindepth 1 -type d 2>/dev/null)\" ] && ! pgrep -u me ssh >/dev/null"
finish
