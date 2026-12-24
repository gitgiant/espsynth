#!/bin/sh
# Checks padplay.cpp on this computer, with the numpad's own engine (the keychron submodule).
set -e
cd "$(dirname "$0")"
K=../../../keychron/keyboards/keychron/k0_max/keymaps/midi O=../../out
mkdir -p $O
cc -std=c11 -g -fsanitize=address,undefined -I $K -c $K/engine.c -o $O/engine.o
c++ -std=c++17 -g -Wall -fsanitize=address,undefined -I $K -I ../../.. padplay.cpp padplay_test.cpp $O/engine.o -o $O/padplay_test
$O/padplay_test
