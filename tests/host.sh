#!/usr/bin/env bash
set -euo pipefail
src="$PWD/package/luci-app-conntrack/src"
tests="$PWD/tests"
dir=$(mktemp -d)
cd "$dir"
flags=(-std=gnu11 -Wall -Wextra -Werror -I"$src")
gcc "${flags[@]}" -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all \
    -fno-omit-frame-pointer "$src/conntrack.c" "$tests/test.c" -o check
./check
gcc "${flags[@]}" -O2 "$src/conntrack.c" "$tests/bench.c" -o bench
for count in 100 711 1000 3000 5000 8192; do
    python3 "$tests/fixture.py" . "$count"
    ./bench "$count"
done
