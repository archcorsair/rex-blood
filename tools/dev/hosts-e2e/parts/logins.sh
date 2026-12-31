# Logins that ask something, and what the person answers.
. /e2e/lib.sh
start_sshd 22 words "PasswordAuthentication yes" "PerSourcePenalties no"; start_sshd 2200 keys; host 127.0.1.1 box
account ann /bin/bash; usermod -p "$(openssl passwd -6 'right one')" ann; rex_server ann; trust ssh://ann@box >/dev/null; trust ssh://ann@box:2200 >/dev/null
# login NAME ENDPOINT ANSWER...: holds the tunnel like `hold`.
login() { n=$1 e=$2; shift 2; printf '%s\n' "$@" > "/tmp/$n.answers"; [ $# -gt 0 ] || : > "/tmp/$n.answers"; chown me "/tmp/$n.answers"
  as me "ANSWERS=/tmp/$n.answers STOP=/tmp/$n.stop driver login $e > /tmp/$n.log 2>&1 & echo \$! > /tmp/$n.pid"; }
works() { heard 20 "$1" ready && ok "$2" || bad "$2" "$(cat /tmp/$1.log)"; }
clean='[ -z "$(find /tmp/rex-blood-* -mindepth 1 -type d 2>/dev/null)" ] && ! pgrep -u me -x ssh >/dev/null'

out=$(as me 'driver connect ssh://ann@box' 2>&1); has "without asking a password is refused" "$out" "ended AuthRefused"
login p ssh://ann@box 'right one'; works p "a password lets the person in"
yes "asked once" "[ \$(grep -c ' asked ' /tmp/p.log) = 1 ] && grep -q 'asked AskKind.Password\|asked Password' /tmp/p.log"
hasnt "and is on no command line" "$(cat /proc/[0-9]*/cmdline 2>/dev/null | tr '\0' '\n')" "right one"
door=$(dirname "$(find /tmp/rex-blood-* -name a -type s | head -1)")
yes "the socket for questions is private" "[ \$(stat -c %a:%U $door) = 700:me ] && [ \$(stat -c %a:%U $door/a) = 600:me ]"
st=$(su -s /bin/bash me -c "/rex0/rex -S unix://$(sock p) server status" 2>&1); has "a real Rex client talks through it" "$st" "unix://"
drop p; within 5 "$clean"; yes "nothing is left behind" "$clean"
login w ssh://ann@box wrong 'right one'; works w "a wrong password is asked for again"; yes "twice in all" "[ \$(grep -c ' asked ' /tmp/w.log) = 2 ]"; drop w
login x ssh://ann@box a b c d; heard 30 x "ended AuthRefused" && ok "three wrong ones end it" || bad "three wrong ones end it" "$(cat /tmp/x.log)"
login c ssh://ann@box; heard 20 c '^closed' && ok "cancelling ends it" || bad "cancelling ends it" "$(cat /tmp/c.log)"
within 5 "$clean"; yes "with nothing left behind" "$clean"

as me 'mv ~/.ssh/id_ed25519 ~/.ssh/plain; mv ~/.ssh/id_ed25519.pub ~/.ssh/plain.pub; ssh-keygen -q -t ed25519 -N "open sesame" -f ~/.ssh/id_ed25519'; allow ann
login k ssh://ann@box:2200 nope 'open sesame'; works k "a key with a passphrase opens"; yes "which is asked for as one" "grep -q 'asked .*Passphrase' /tmp/k.log"; drop k
as me 'mv ~/.ssh/id_ed25519 ~/.ssh/locked; mv ~/.ssh/id_ed25519.pub ~/.ssh/locked.pub; mv ~/.ssh/plain ~/.ssh/id_ed25519; mv ~/.ssh/plain.pub ~/.ssh/id_ed25519.pub'; allow ann
hold s ssh://ann@box:2200; works s "a key without one needs no question"; drop s

start_sshd 2222 fresh; account gate /bin/bash; allow gate
printf 'Host behind\n  HostName 127.0.0.1\n  Port 2222\n  User ann\n  ProxyJump gate@box:2200\n' > /home/me/.ssh/config; chown me /home/me/.ssh/config
out=$(as me 'driver connect ssh://behind' 2>&1); has "a new key behind a jump host is refused" "$out" "ended UnknownHostKey"
login j ssh://behind yes; works j "and trusted when the person says so"; yes "having seen it" "grep 'asked .*Trust' /tmp/j.log | grep -q '$(print_of fresh)'"; drop j
login no ssh://behind; heard 20 no ready && ok "then it is known" || bad "then it is known" "$(cat /tmp/no.log)"; drop no

as me 'mv ~/.ssh/known_hosts ~/.ssh/known_before'; sed -i 's/@box/@127.0.1.1/' /home/me/.ssh/config
out=$(as me 'driver connect ssh://behind' 2>&1); has "a new jump host is told too" "$out" "ended UnknownHostKey"
login jj ssh://behind yes yes; works jj "and both are asked about"; drop jj
as me 'mv ~/.ssh/known_before ~/.ssh/known_hosts'

# A machine that holds a login until it was approved elsewhere.
printf 'To log in, visit: https://login.example/a/1\n' > /etc/e2e/banner
printf '#!/bin/sh\nsleep 12\ncat /home/me/.ssh/id_ed25519.pub\n' > /usr/local/bin/late-keys; chmod 755 /usr/local/bin/late-keys
start_sshd 2300 late "Banner /etc/e2e/banner" "AuthorizedKeysFile none" "AuthorizedKeysCommand /usr/local/bin/late-keys" "AuthorizedKeysCommandUser root"; trust ssh://ann@box:2300 >/dev/null
out=$(as me 'driver connect ssh://ann@box:2300' 2>&1); has "a held login is told from a dead one" "$out" "ended AuthRefused box waits for you"
login h ssh://ann@box:2300; heard 30 h ready && ok "and stands once it was approved" || bad "and stands once it was approved" "$(cat /tmp/h.log)"
yes "with its message" "grep -q 'says .*https://login.example/a/1' /tmp/h.log"; drop h

mkdir -p /tmp/old; printf '#!/bin/sh\n[ "$1" = -V ] && { echo "OpenSSH_8.2p1 Ubuntu-4, OpenSSL 1.1.1f" >&2; exit; }\nexec /usr/bin/ssh "$@"\n' > /tmp/old/ssh; chmod 755 /tmp/old/ssh
out=$(as me 'PATH=/tmp/old:$PATH ANSWERS=/tmp/p.answers driver login ssh://ann@box' 2>&1); has "an old ssh is told plainly" "$out" "needs OpenSSH 8.4 or newer, and it has 8.2"
finish
