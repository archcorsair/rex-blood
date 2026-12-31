# Shared by the parts: accounts, an sshd, Rex servers and checks. Every key and account is made here and dies with
# the container.
set -u
export LANG=C.UTF-8 PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin
fails=0; checks=0
ok() { checks=$((checks + 1)); echo "ok    $1"; }
bad() { checks=$((checks + 1)); fails=$((fails + 1)); echo "FAIL  $1"; [ -z "${2:-}" ] || printf '%s\n' "$2" | sed 's/^/      | /'; }
has() { case "$2" in *"$3"*) ok "$1" ;; *) bad "$1 (wanted: $3)" "$2" ;; esac; }
hasnt() { case "$2" in *"$3"*) bad "$1 (not wanted: $3)" "$2" ;; *) ok "$1" ;; esac; }
yes() { if eval "$2"; then ok "$1"; else bad "$1" "$2"; fi; }
finish() { echo "$((checks - fails))/$checks checks passed"; [ "$fails" = 0 ]; }
within() { n=$(($1 * 10)); while [ $n -gt 0 ]; do eval "$2" && return 0; sleep 0.1; n=$((n - 1)); done; return 1; }

groupadd rexers; install -m 750 -g rexers /rex0/rex /usr/local/bin/rex
account() { # NAME SHELL [no-rex]
  useradd -m -s "$2" "$1"; usermod -p '*' "$1"; [ "${3:-}" = no-rex ] || usermod -aG rexers "$1"
  install -d -m 700 -o "$1" -g "$1" "/home/$1/.ssh"
}
as() { u=$1; shift; su -s /bin/bash "$u" -c "$*"; }
# The person at this computer, who has no Rex of their own on PATH unless a part gives them one.
account me /bin/bash no-rex
export HOME=/home/me
as me 'ssh-keygen -q -t ed25519 -N "" -f ~/.ssh/id_ed25519'
allow() { install -m 600 -o "$1" -g "$1" /home/me/.ssh/id_ed25519.pub "/home/$1/.ssh/authorized_keys"; }
start_sshd() { # PORT NAME [EXTRA LINE...]
  port=$1 name=$2; shift 2; mkdir -p /run/sshd "/etc/e2e/$name"
  ssh-keygen -q -t ed25519 -N "" -f "/etc/e2e/$name/key"
  # The first of two lines for one thing counts.
  { for l in "$@"; do echo "$l"; done; echo "Port $port"; echo "HostKey /etc/e2e/$name/key"; echo "PidFile /etc/e2e/$name/pid"; echo "PasswordAuthentication no"; echo "UsePAM no"
    echo "KbdInteractiveAuthentication no"; } > "/etc/e2e/$name/config"
  /usr/sbin/sshd -f "/etc/e2e/$name/config" -E "/etc/e2e/$name/log"
}
host() { echo "$1 $2" >> /etc/hosts; }
print_of() { ssh-keygen -lf "/etc/e2e/$1/key.pub" | cut -d' ' -f2; }
rex_server() { # USER [ARGS...]: the person's own server at the default place, started by them and not by the client
  u=$1; shift; as "$u" "cd; nohup rex server run --restore=false $* > ~/rex.log 2>&1 & echo \$! > ~/rex.pid"
  within 15 "[ -S /home/$u/.local/state/rex/run/server.sock ]" || bad "$u's Rex server starts" "$(cat /home/$u/rex.log)"
}
trust() { as me "driver trust $1" 2>&1; }
# Holds a tunnel in the background: `hold NAME ENDPOINT`, then ${NAME}.log, `sock NAME`, `drop NAME`.
hold() { as me "STOP=/tmp/$1.stop driver connect $2 > /tmp/$1.log 2>&1 & echo \$! > /tmp/$1.pid"; }
sock() { sed -n 's/.*ms ready \([^ ]*\) .*/\1/p' "/tmp/$1.log"; }
drop() { touch "/tmp/$1.stop"; within 5 "grep -q '^closed' /tmp/$1.log"; }
heard() { within "$1" "grep -q '$3' /tmp/$2.log"; }
