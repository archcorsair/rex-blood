# Host keys: refused, shown, trusted only when asked, and never when changed.
. /e2e/lib.sh
account ann /bin/bash; allow ann; start_sshd 22 plain; start_sshd 2222 other; host 127.0.1.1 box; rex_server ann
known=/home/me/.ssh/known_hosts
printf 'HashKnownHosts no\n' > /home/me/.ssh/config; chown me /home/me/.ssh/config # Debian's own default is yes.
out=$(as me 'driver connect ssh://ann@box' 2>&1)
has "an unknown key is refused" "$out" "ended UnknownHostKey"
yes "and nothing was written" "[ ! -e $known ]"
out=$(as me 'driver key ssh://ann@box' 2>&1)
has "the fingerprint is the machine's" "$out" "offered ED25519 $(print_of plain) box $known"
yes "looking changes nothing" "[ ! -e $known ]"
out=$(trust ssh://ann@box)
has "trusting works" "$out" "ms trusted"
yes "one line was added" "[ \"\$(cat $known)\" = \"box \$(cut -d' ' -f1,2 /etc/e2e/plain/key.pub)\" ]"
yes "only the person can read it" "[ \$(stat -c %a:%U $known) = 600:me ]"
hold a ssh://ann@box; heard 15 a ready && ok "then the tunnel opens" || bad "then the tunnel opens" "$(cat /tmp/a.log)"
st=$(as ann 'true'; su -s /bin/bash me -c "/rex0/rex -S unix://$(sock a) server status" 2>&1)
has "a real Rex client talks through it" "$st" "unix://"
drop a; yes "closing removes the socket" "[ ! -e '$(sock a)' ]"
out=$(as me 'driver key ssh://ann@box' 2>&1); has "a known key is not offered again" "$out" "trusted already"

out=$(as me 'driver key ssh://ann@box:2222' 2>&1)
has "another port has its own name" "$out" "$(print_of other) [box]:2222"
printf 'HashKnownHosts yes\n' > /home/me/.ssh/config; chown me /home/me/.ssh/config
out=$(trust ssh://ann@box:2222); has "a hashed name is accepted by ssh" "$out" "ms trusted"
yes "and hides the machine" "tail -1 $known | grep -q '^|1|' && ! grep -q 2222 $known"
printf 'Host gate\n  HostName box\n  ProxyJump ann@127.0.1.7\nHost lax\n  HostName box\n  StrictHostKeyChecking no\n  UserKnownHostsFile /home/me/.ssh/lax\n' > /home/me/.ssh/config
out=$(as me 'driver key ssh://ann@gate' 2>&1); has "a key behind a proxy is left to the person" "$out" "Connect once with ssh in a terminal"
out=$(as me 'driver connect ssh://ann@lax' 2>&1); has "a lax configuration does not loosen the check" "$out" "ended UnknownHostKey"
out=$(as me 'driver key ssh://ann@lax' 2>&1); has "nor lets a key be trusted" "$out" "turns host key checking off"
yes "and its file stays away" "[ ! -e /home/me/.ssh/lax ]"
rm /home/me/.ssh/config

kill $(cat /etc/e2e/plain/pid); rm -rf /etc/e2e/plain; start_sshd 22 plain; before=$(cat $known)
out=$(as me 'driver connect ssh://ann@box' 2>&1); has "a changed key is refused" "$out" "ended ChangedHostKey"
out=$(trust ssh://ann@box); has "and never offered" "$out" "key failed ChangedHostKey"
yes "known_hosts is as it was" "[ \"\$(cat $known)\" = '$before' ]"
finish
