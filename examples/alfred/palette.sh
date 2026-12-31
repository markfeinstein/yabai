#!/bin/sh
# Alfred supplies the query/command ID as a single argument, never as shell source.
mode=${1-}
value=${2-}

find_yabai() {
    if [ -n "${YABAI_BIN:-}" ]; then
        case $YABAI_BIN in /*) [ -f "$YABAI_BIN" ] && [ -x "$YABAI_BIN" ] || return 1;; *) return 1;; esac
        printf '%s\n' "$YABAI_BIN"
        return
    fi
    for path in \
        "$HOME/.nix-profile/bin/yabai" \
        "$HOME/.local/state/nix/profiles/profile/bin/yabai" \
        "/etc/profiles/per-user/$(/usr/bin/id -un)/bin/yabai" \
        /run/current-system/sw/bin/yabai \
        "$HOME/Applications/Yabai.app/Contents/MacOS/yabai" \
        /Applications/Yabai.app/Contents/MacOS/yabai \
        "$HOME/.local/bin/yabai" \
        /opt/homebrew/bin/yabai /usr/local/bin/yabai; do
        if [ -f "$path" ] && [ -x "$path" ]; then
            printf '%s\n' "$path"
            return
        fi
    done
    command -v yabai
}

case $mode in
    filter)
        if ! binary=$(find_yabai); then
            printf '%s\n' '{"items":[{"title":"Yabai not found","subtitle":"Set YABAI_BIN in the workflow to the full executable path.","valid":false}]}'
        elif json=$("$binary" --palette --alfred "$value"); then
            printf '%s\n' "$json"
        else
            printf '%s\n' '{"items":[{"title":"This yabai could not list palette commands","subtitle":"Set YABAI_BIN to a build with --palette support. See the workflow debugger for details.","valid":false}]}'
        fi
        ;;
    run)
        binary=$(find_yabai) || { printf '%s\n' 'Set YABAI_BIN to the full path of a yabai executable.' >&2; exit 1; }
        exec "$binary" --palette --run "$value"
        ;;
    *) exit 2 ;;
esac
