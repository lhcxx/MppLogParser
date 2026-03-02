#!/bin/bash
set -e

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
SRC="$SCRIPT_DIR/mpp_log_parser.cpp"
BIN="$SCRIPT_DIR/mpp_log_parser"

# Compile
echo "Compiling mpp_log_parser.cpp ..."
g++ -std=c++20 -I/opt/homebrew/include -L/opt/homebrew/lib -o "$BIN" "$SRC"
echo "Compilation successful."
echo ""

# Run, forwarding all arguments
exec "$BIN" "$@"
