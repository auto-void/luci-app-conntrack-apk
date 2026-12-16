#!/usr/bin/env bash
set -euo pipefail
sdk="$PWD/sdk"
target=( "$sdk"/staging_dir/target-aarch64_cortex-a53* )
toolchain=( "$sdk"/staging_dir/toolchain-aarch64_cortex-a53* )
cc=( "$toolchain"/bin/aarch64*-gcc )
export STAGING_DIR="$target"
root="$RUNNER_TEMP/conntrack-root"
mkdir -p "$root"
for apk in dist/*.apk; do
    "$sdk/staging_dir/host/bin/apk" extract --allow-untrusted --destination "$root" "$apk"
done
"$sdk/staging_dir/host/bin/apk" adbdump --allow-untrusted dist/luci-app-conntrack-*.apk | grep 'arch: aarch64_cortex-a53'
so="$root/usr/lib/rpcd/conntrack.so"
test -s "$root/www/luci-static/resources/view/conntrack/status.js"
test -s "$root/usr/share/rpcd/acl.d/luci-app-conntrack.json"
test -s "$root/usr/lib/lua/luci/i18n/conntrack.zh-cn.lmo"
test ! -e "$root/usr/share/rpcd/ucode/luci.conntrack"
readelf -h "$so" | grep AArch64
# SDK stripping may discard the section table. Check the exported entry point
# through the musl dynamic loader in tests/rpc.c, just as rpcd does.
libs="$target/usr/lib:$target/lib:$toolchain/lib"
"$cc" -O2 -Wall -Wextra -I"$target/usr/include" -L"$target/usr/lib" -L"$target/lib" \
    -Wl,-rpath-link,"$libs" -Wl,--export-dynamic -o "$root/check" tests/rpc.c -lblobmsg_json -lubox
python3 tests/fixture.py "$root" 711
cd "$root"
qemu-aarch64 "$toolchain/lib/libc.so" --library-path "$libs" ./check "$so" > responses.jsonl
python3 - <<'PY'
import json
from pathlib import Path

first, second, filtered = map(json.loads, Path("responses.jsonl").read_text().splitlines())
for snapshot in (first, second, filtered):
    assert snapshot["count"] == 711 and not snapshot["truncated"] and not snapshot["missing"]
    assert all(len(row) == 14 for row in snapshot["rows"])
assert first["interval"] == 0 and all(row[9] is None for row in first["rows"])
assert second["interval"] > 0 and second["matched"] == 1422 and len(second["rows"]) == 50
top = second["rows"][0]
assert top[3] == "reply" and top[6].startswith("192.168.") and top[13] == "198.51.100.2"
assert abs(top[9] * second["interval"] - 30720) < 0.001
assert filtered["matched"] == 711 and len(filtered["rows"]) == 500
assert all(r[11].startswith("client-") for r in filtered["rows"])
assert filtered["rows"][0][8] == max(500000 + i + (i % 31) * 1024 for i in range(711))
print("ARM64 APK plugin load, snapshot, rates, NAT, filtering and 500-row encoding passed")
PY
