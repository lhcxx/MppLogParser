#!/bin/bash
set -e

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
SRC_TEST="$SCRIPT_DIR/mpp_log_parser_test.cpp"
BIN_TEST="$SCRIPT_DIR/mpp_log_parser_test"

echo "Compiling mpp_log_parser_test.cpp ..."
g++ -std=c++20 -I/opt/homebrew/include -L/opt/homebrew/lib \
    -o "$BIN_TEST" "$SRC_TEST"
echo "Compilation successful."
echo ""

echo "Running unit tests ..."
echo ""
exec "$BIN_TEST"
