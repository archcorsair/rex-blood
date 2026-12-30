# Sourced by the scripts here: which container engine, and what every container of a checkout gets.
#   ENGINE=docker|podman   the first of the two that answers
#   LIMITS='...'           replaces the memory and CPU limits, for a caller that sets its own
#   CACHE=NAME|/a/dir      where /root/.cache is kept, by default a volume for each checkout
# shellcheck shell=sh disable=SC2034
ENGINE=${ENGINE:-$(for e in docker podman; do if "$e" info >/dev/null 2>&1; then echo "$e"; break; fi; done)}
[ -n "$ENGINE" ] || { echo "neither Docker nor Podman answers: is one installed and running?" >&2; exit 1; }
ARCH=${ARCH:-$(uname -m | sed 's/x86_64/amd64/;s/aarch64/arm64/')}
IMG=rexblood-dev:$ARCH
# Neither engine takes a CPU limit above what it has, and CI runners have few.
limits() {
  [ -z "${LIMITS+set}" ] || { echo "$LIMITS"; return; }
  have=$("$ENGINE" info --format "$(if [ "$ENGINE" = podman ]; then echo '{{.Host.CPUs}}'; else echo '{{.NCPU}}'; fi)")
  want=${CPUS:-6}
  echo "--memory ${MEM:-6g} --cpus $(awk -v h="$have" -v w="$want" 'BEGIN { print (h < w ? h : w) }')"
}
