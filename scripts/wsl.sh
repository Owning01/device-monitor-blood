#!/bin/sh
# Build, test and run Device Monitor (Blood) inside WSL.
#
#   wsl -d archlinux -- sh /mnt/g/Proyectos/_herramientas/device-monitor-blood/scripts/wsl.sh test
#   wsl -d archlinux -- sh /mnt/g/Proyectos/_herramientas/device-monitor-blood/scripts/wsl.sh build
#   wsl -d archlinux -- sh /mnt/g/Proyectos/_herramientas/device-monitor-blood/scripts/wsl.sh run show --expanded
#
# Blood packages are mounted from a Linux file system: the project is synced to
# ~/devmon first, because the pkg mounts do not survive on /mnt/g (DrvFs).
set -eu
export PATH="$HOME/.blood/bin:$PATH"
SRC=/mnt/g/Proyectos/_herramientas/device-monitor-blood
WORK="$HOME/devmon"
BIN="$HOME/devmon-bin/devmon"

if ! command -v blood >/dev/null 2>&1; then
    echo "blood is not installed in this WSL distro; installing 0.0.19..." >&2
    curl -fsSL https://raw.githubusercontent.com/anomalyco/blood/HEAD/tools/install/install.sh -o /tmp/blood-install.sh
    sh /tmp/blood-install.sh
fi

sync_sources() {
    mkdir -p "$WORK"
    find "$WORK" -mindepth 1 -maxdepth 1 ! -name .blood -exec rm -rf {} +
    (cd "$SRC" && tar cf - --exclude=.blood .) | (cd "$WORK" && tar xf -)
}

cmd="${1:-all}"
[ $# -gt 0 ] && shift || true
sync_sources
cd "$WORK"

case "$cmd" in
    test)  blood test "$@" ;;
    check) blood check "$@" ;;
    lint)  blood lint "$@" ;;
    build)
        mkdir -p "$(dirname "$BIN")"
        blood build devmon.main -o "$BIN"
        echo "built $BIN"
        ;;
    run)
        mkdir -p "$(dirname "$BIN")"
        blood build devmon.main -o "$BIN" >/dev/null
        exec "$BIN" "$@"
        ;;
    all)
        blood check
        blood test
        mkdir -p "$(dirname "$BIN")"
        blood build devmon.main -o "$BIN"
        echo "built $BIN"
        ;;
    *)
        echo "usage: wsl.sh [test|check|lint|build|run ...|all]" >&2
        exit 2
        ;;
esac
