#!/bin/sh
# host unit tests for the frame encoder
set -e
cd "$(dirname "$0")/.."
mkdir -p build/host
cc -std=c11 -D_DEFAULT_SOURCE -Wall -Wextra -Werror -O1 -fsanitize=address,undefined \
   tests/test_jjy.c src/jjy.c -o build/host/test_jjy
exec build/host/test_jjy
