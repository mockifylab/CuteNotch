#!/usr/bin/env bash
# SPDX-License-Identifier: BSD-3-Clause
#
# Places staged-rootfs on the system, or takes it back off. It only ever writes
# what the staged tree holds, keeps a manifest of the paths it placed, and
# refuses to overwrite something it did not place unless told to. The repository
# does not run this; it is here for when you decide to.
#
#   install.sh             place the tree
#   install.sh --check     say what would change, write nothing
#   install.sh --revert    remove exactly what was placed
#   install.sh --purge     with --revert, also drop the user's settings file
#   install.sh --force     overwrite files that are in the way
#
# ISLE_NOTCH_PREFIX installs under another root, which is how the script itself
# gets tested without touching the system.
set -euo pipefail

here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
root="${ISLE_NOTCH_STAGED:-$here/../staged-rootfs}"
prefix="${ISLE_NOTCH_PREFIX:-}"
manifest="${ISLE_NOTCH_MANIFEST:-${prefix}/var/lib/cutefish/isle-notch.manifest}"
config="${HOME:-/home/cosmire}/.config/cutefish/isle-notch.conf"

check=0 force=0 revert=0 purge=0
for argument in "$@"; do
    case "$argument" in
        --check) check=1 ;;
        --force) force=1 ;;
        --revert) revert=1 ;;
        --purge) purge=1 ;;
        -h|--help) sed -n '2,20p' "${BASH_SOURCE[0]}" | sed 's/^# \{0,1\}//'; exit 0 ;;
        *) echo "isle-notch install: unknown option '$argument'" >&2; exit 2 ;;
    esac
done

if [[ ! -d "$root" ]]; then
    echo "isle-notch install: no staged tree at $root" >&2
    exit 1
fi

# Every file the package would place, as an absolute path under the staged root.
mapfile -d '' placing < <(find "$root" -type f -print0 | sort -z)

placed_has() { [[ -f "$manifest" ]] && grep -qxF "$1" "$manifest"; }

if (( revert )); then
    if [[ ! -f "$manifest" ]]; then
        echo "isle-notch install: nothing was placed by this script, so nothing to remove."
        echo "                  (if the notch came from a .deb, use: apt remove cutefish-isle-notch)"
        exit 0
    fi
    removed=0
    while IFS= read -r rel; do
        [[ -n "$rel" ]] || continue
        if [[ -e "$prefix$rel" ]]; then
            rm -f "$prefix$rel"
            removed=$((removed + 1))
        fi
    done < "$manifest"
    # The directories this script made, deepest first, kept only if something
    # else still lives in them.
    for (( i = ${#placing[@]} - 1; i >= 0; --i )); do
        dir="$(dirname "${placing[$i]#"$root"}")"
        [[ -n "$dir" && "$dir" != "/" ]] || continue
        rmdir -p --ignore-fail-on-non-empty "$prefix$dir" 2>/dev/null || true
    done
    rm -f "$manifest"
    if (( purge )) && [[ -f "$config" && $EUID -ne 0 ]]; then
        rm -f "$config"
        echo "isle-notch install: also removed $config"
    fi
    echo "isle-notch install: removed $removed file(s). The notch is off the system."
    echo "                  Restart the session, or run: systemctl --user restart cutefish-isle-notch"
    exit 0
fi

if [[ $EUID -ne 0 && -z "$prefix" ]]; then
    echo "isle-notch install: run this as root, e.g. sudo $(basename "$0") $*" >&2
    exit 1
fi

if (( check )); then
    echo "isle-notch install: would place ${#placing[@]} file(s) under ${prefix:-/}"
    for src in "${placing[@]}"; do
        rel="${src#"$root"}"
        if [[ -e "$prefix$rel" ]] && ! placed_has "$rel"; then
            echo "  in the way  $rel   (yours; --force would replace it)"
        elif placed_has "$rel"; then
            echo "  replaces    $rel   (placed by this script before)"
        else
            echo "  new         $rel"
        fi
    done
    exit 0
fi

mkdir -p "$(dirname "$manifest")"
touch "$manifest"
placed=0 skipped=0
for src in "${placing[@]}"; do
    rel="${src#"$root"}"
    dest="$prefix$rel"
    if [[ -e "$dest" ]] && ! placed_has "$rel" && (( ! force )); then
        echo "  kept      $rel — not placed by this script; --force to replace"
        skipped=$((skipped + 1))
        continue
    fi
    mkdir -p "$(dirname "$dest")"
    install -m "$( [[ "$src" == */bin/* ]] && echo 755 || echo 644 )" "$src" "$dest"
    placed_has "$rel" || echo "$rel" >> "$manifest"
    placed=$((placed + 1))
    echo "  placed    $rel"
done

echo "isle-notch install: $placed placed, $skipped left alone. Manifest: $manifest"
echo
echo "To take it back off: sudo $0 --revert"
echo "To open its settings: isle-notch --settings, or the Isle Notch entry"
echo
echo "Note: the island places itself along the top edge, which the compositor allows"
echo "by executable path. This package names /usr/bin/isle-notch in"
echo "/usr/share/cutefish/compositor/window-placement-clients.d, which a compositor"
echo "that reads that directory grants on its own; an older one needs"
echo "--window-placement-client /usr/bin/isle-notch."
