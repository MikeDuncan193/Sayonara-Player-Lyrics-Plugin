#!/usr/bin/env bash
#
# Apply the external-player-plugin loader patch to a Sayonara Player checkout.
#
# Usage: scripts/integrate-host.sh /path/to/sayonara-player

set -euo pipefail

if [[ $# -ne 1 ]]; then
	echo "Usage: $0 /path/to/sayonara-player" >&2
	exit 2
fi

script_dir="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
project_dir="$(cd -- "$script_dir/.." && pwd)"
patch_file="$project_dir/patches/sayonara-external-player-plugins.patch"
target_dir="$1"

if [[ ! -f "$patch_file" ]]; then
	echo "Patch not found: $patch_file" >&2
	exit 1
fi

if [[ ! -f "$target_dir/src/Application/Application.cpp" || ! -f "$target_dir/src/Gui/Plugins/PlayerPluginBase.h" ]]; then
	echo "Not a Sayonara Player source checkout: $target_dir" >&2
	exit 1
fi

git_apply=(git -C "$target_dir" apply)

if "${git_apply[@]}" --reverse --check "$patch_file" >/dev/null 2>&1; then
	echo "The external-player-plugin patch is already applied to $target_dir"
	exit 0
fi

if ! "${git_apply[@]}" --check "$patch_file"; then
	echo >&2
	echo "The patch does not apply cleanly to $target_dir." >&2
	echo "This patch targets Sayonara Player 1.12.0-stable1 (commit f9cd12c227af2709801776781b60f4e603edd4d5)." >&2
	echo "Check out that revision, or rebase patches/sayonara-external-player-plugins.patch onto your version." >&2
	exit 1
fi

"${git_apply[@]}" "$patch_file"
echo "Applied the external-player-plugin patch to $target_dir"
echo "Rebuild and install Sayonara Player, then build/install sayonara-live-lyrics against the same Qt version."
