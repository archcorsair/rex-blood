# Hosts saved in the Rex on this computer.
. /e2e/lib.sh
mv /usr/local/bin/rex /root/rex
out=$(as me 'driver rexhosts' 2>&1); has "no Rex here" "$out" "Rex isn't installed on this computer"
mv /root/rex /usr/local/bin/rex; usermod -aG rexers me
out=$(as me 'driver rexhosts' 2>&1); has "Rex without a server" "$out" "Rex isn't running on this computer"
yes "which was not started" "! pgrep -u me -x rex >/dev/null"
rex_server me
out=$(as me 'driver rexhosts' 2>&1); yes "nothing saved" "printf '%s' '$out' | grep -q 'ms rex hosts\$'"
as me 'rex api call hosts.put '"'"'{"host":{"label":"Studio","endpoints":["ssh://me@studio","studio.example"]}}'"'" >/dev/null 2>&1 || bad "a host is saved in Rex"
out=$(as me 'driver rexhosts' 2>&1); has "a saved host, its bare name spelled out" "$out" "Studio=ssh://me@studio,https://studio.example,https://studio.example:7297,http://studio.example:7297"
finish
