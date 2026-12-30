#!/bin/sh
# host unit tests for the frame encoder
set -e
cd "$(dirname "$0")/.."
mkdir -p build/host
cc -std=c11 -D_DEFAULT_SOURCE -Wall -Wextra -Werror -O1 -fsanitize=address,undefined \
   tests/test_jjy.c src/jjy.c -o build/host/test_jjy
build/host/test_jjy
cc -std=c11 -D_DEFAULT_SOURCE -Wall -Wextra -Werror -O1 -fsanitize=address,undefined \
   tests/test_config.c src/config.c src/fat.c -o build/host/test_config
build/host/test_config
cc -std=c11 -D_DEFAULT_SOURCE -Wall -Wextra -Werror -O1 -fsanitize=address,undefined \
   tests/test_schedule.c src/schedule.c -o build/host/test_schedule
exec build/host/test_schedule
