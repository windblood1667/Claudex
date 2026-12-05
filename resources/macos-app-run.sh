#!/bin/sh
# Finder launches a .app without a terminal. Hand the real TUI binary to
# Terminal so double-clicking ClaudeX.app opens a usable window.
here=$(cd "$(dirname "$0")" && pwd)
exec open -a Terminal "$here/ClaudeX-bin"
