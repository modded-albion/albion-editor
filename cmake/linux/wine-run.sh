#!/bin/sh
# Run a Windows test program with Wine. Wine uses a prefix of the project, shows no window, and prints no debug text.
export WINEPREFIX="${MOA_WINEPREFIX:-$HOME/.local/share/masters-of-albion/wine-tests}"
export WINEDEBUG="${WINEDEBUG:--all}"
export WINEDLLOVERRIDES="${WINEDLLOVERRIDES:-mscoree,mshtml=}"
unset DISPLAY WAYLAND_DISPLAY
mkdir -p "$WINEPREFIX"
exec wine "$@"
