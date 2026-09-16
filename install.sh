#!/usr/bin/bash
set -euo pipefail

project_dir="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
if [[ $EUID -eq 0 ]]; then
    echo "Run this installer as your desktop user, without sudo." >&2
    exit 1
fi
for required in make cc niri systemctl; do
    command -v "$required" >/dev/null || {
        echo "Missing required command: $required" >&2
        exit 1
    }
done
systemctl --user cat niri.service >/dev/null || {
    echo "A systemd user niri.service is required for this installer." >&2
    exit 1
}
config_dir="${XDG_CONFIG_HOME:-$HOME/.config}/niri"
bin_dir="$HOME/.local/bin"
library_dir="${XDG_DATA_HOME:-$HOME/.local/share}/niri-trackpad-curve"
override_dir="${XDG_CONFIG_HOME:-$HOME/.config}/systemd/user/niri.service.d"

make -C "$project_dir" all
mkdir -p "$config_dir" "$bin_dir" "$library_dir" "$override_dir"

# Replace the library atomically: a running Niri may still have the old inode mapped.
library_stage="$(mktemp "$library_dir/.libniri-trackpad-curve.XXXXXX")"
trap 'rm -f -- "$library_stage"' EXIT
install -m 0755 "$project_dir/libniri-trackpad-curve.so" "$library_stage"
mv -T -- "$library_stage" "$library_dir/libniri-trackpad-curve.so"
trap - EXIT

install -m 0755 "$project_dir/bin/niri-trackpad-session" "$bin_dir/niri-trackpad-session"
install -m 0755 "$project_dir/bin/trackpad-curve" "$bin_dir/trackpad-curve"
install -m 0644 "$project_dir/systemd/user/niri.service.d/20-trackpad-curve.conf" \
    "$override_dir/20-trackpad-curve.conf"

# Preserve values tuned in the live session. Project configs seed new installs only.
if [[ ! -e "$config_dir/trackpad-curve.conf" ]]; then
    install -m 0644 "$project_dir/curve.conf" "$config_dir/trackpad-curve.conf"
fi
if [[ ! -e "$config_dir/trackpad-scroll.conf" ]]; then
    install -m 0644 "$project_dir/scroll.conf" "$config_dir/trackpad-scroll.conf"
fi

systemctl --user daemon-reload
echo "Installed. Existing cursor and scroll settings were preserved."
echo "Log out and back in to load the new library; this script does not restart Niri."
