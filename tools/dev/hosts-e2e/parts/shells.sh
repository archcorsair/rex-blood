# Login shells other than bash, and startup files that get in the way.
. /e2e/lib.sh
start_sshd 22 plain; host 127.0.1.1 box
try() { # USER SHELL WHAT
  allow "$1"; rex_server "$1"; trust "ssh://$1@box" >/dev/null; hold "$1" "ssh://$1@box"
  heard 20 "$1" ready && ok "$3" || bad "$3" "$(cat /tmp/$1.log)"
  drop "$1"
}
holdcat='held=$(command cat); printf "%s" "$held"'
account fishy /usr/bin/fish; mkdir -p /home/fishy/.config/fish
printf 'echo Welcome to fish\nfunction cat; set -l held (command cat); printf "%%s" "$held"; end\nalias rex="echo no"\n' > /home/fishy/.config/fish/config.fish; chown -R fishy /home/fishy/.config
try fishy /usr/bin/fish "fish that prints a greeting, wraps cat and aliases rex"
account tcshy /usr/bin/tcsh; printf 'echo Hello from tcsh\nalias cat "echo no"\n' > /home/tcshy/.tcshrc; chown tcshy /home/tcshy/.tcshrc
try tcshy /usr/bin/tcsh "tcsh with a greeting and an alias for cat"
account zshy /usr/bin/zsh; printf 'echo Hello from zsh\ncat() { %s; }\n' "$holdcat" > /home/zshy/.zshenv; chown zshy /home/zshy/.zshenv
try zshy /usr/bin/zsh "zsh that wraps cat"
account bashy /bin/bash; { printf 'printf "sock /tmp/not-this\\nMOTD\\n"\ncat() { %s; }\nexport -f cat\n' "$holdcat"; } > /home/bashy/.bashrc; chown bashy /home/bashy/.bashrc
try bashy /bin/bash "bash with a noisy .bashrc that exports its own cat"
account dashy /bin/dash; try dashy /bin/dash "plain sh"
finish
