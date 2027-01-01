#!/bin/sh
# Install or remove the lzcc daemon as a systemd user service (Linux) or
# launchd user agent (macOS). This only wires up the platform service manager;
# the compiler itself still runs as `lzcc daemon --foreground`.
set -eu

mode=install
if [ $# -gt 0 ]; then
    case "$1" in
        install|--install) mode=install ;;
        uninstall|--uninstall) mode=uninstall ;;
        -h|--help)
            echo "Usage: lzcc-daemon-setup [install|uninstall]"
            exit 0
            ;;
        *)
            echo "lzcc-daemon-setup: unknown argument: $1" >&2
            exit 2
            ;;
    esac
fi

bindir=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
prefix=$(CDPATH= cd -- "$bindir/.." && pwd)
lzcc="$bindir/lzcc"
if [ ! -x "$lzcc" ] && [ -x "$bindir/lzcc.exe" ]; then
    lzcc="$bindir/lzcc.exe"
fi
if [ ! -x "$lzcc" ]; then
    echo "lzcc-daemon-setup: cannot find lzcc next to $0" >&2
    exit 1
fi
share="$prefix/share/lzcc"

case "$(uname -s)" in
    Linux)
        unit_dir="${XDG_CONFIG_HOME:-$HOME/.config}/systemd/user"
        unit="$unit_dir/lzccd.service"
        if [ "$mode" = uninstall ]; then
            systemctl --user disable --now lzccd.service 2>/dev/null || true
            rm -f "$unit"
            systemctl --user daemon-reload 2>/dev/null || true
            echo "removed $unit"
            exit 0
        fi
        template="$share/lzccd.service"
        if [ ! -f "$template" ]; then
            echo "lzcc-daemon-setup: missing $template" >&2
            exit 1
        fi
        mkdir -p "$unit_dir"
        sed "s|@LZCC@|$lzcc|g" "$template" > "$unit"
        systemctl --user daemon-reload
        systemctl --user enable --now lzccd.service
        echo "installed and started $unit"
        echo "clients can use the daemon with: export LZCCD_SOCKET=\${XDG_RUNTIME_DIR:-/tmp}/lzccd-\$(id -u).sock"
        ;;
    Darwin)
        agent_dir="$HOME/Library/LaunchAgents"
        agent="$agent_dir/com.lzcc.lzccd.plist"
        domain="gui/$(id -u)"
        if [ "$mode" = uninstall ]; then
            launchctl bootout "$domain" "$agent" 2>/dev/null || true
            rm -f "$agent"
            echo "removed $agent"
            exit 0
        fi
        template="$share/lzccd.plist"
        if [ ! -f "$template" ]; then
            echo "lzcc-daemon-setup: missing $template" >&2
            exit 1
        fi
        mkdir -p "$agent_dir"
        sed "s|@LZCC@|$lzcc|g" "$template" > "$agent"
        launchctl bootout "$domain" "$agent" 2>/dev/null || true
        launchctl bootstrap "$domain" "$agent"
        echo "installed and started $agent"
        ;;
    *)
        echo "lzcc-daemon-setup: unsupported system $(uname -s); use 'lzcc daemon' directly" >&2
        exit 1
        ;;
esac
