#!/bin/sh
# Builds and runs the PC tests of the BLE MIDI parser.
set -e
cd "$(dirname "$0")"
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
${CXX:-g++} -std=c++17 -Wall -Wextra -g -fsanitize=address,undefined parser_test.cpp -o "$out/t"
"$out/t"
