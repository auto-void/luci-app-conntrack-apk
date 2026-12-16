# ImmortalWrt 25.12.2 ConnTrack APK

Native LuCI JavaScript + ucode RPC connection monitor, adapted to the current ImmortalWrt release. The earlier compatibility build was inspired by and packaged [simonchen/luci-app-conntrack](https://github.com/simonchen/luci-app-conntrack); this native implementation replaces the earlier Lua/SSE code.

- Current version: 1.0.4-r4 (test build).
- Target SDK: ImmortalWrt 25.12.2, mediatek/filogic, aarch64_cortex-a53; LuCI application architecture: all.
- Native RPC, no Lua, SSE, additional HTTP server, kernel patch, or persistent collector.
- The first sample shows connection counters; the next sample determines rates. Refresh options: 1/2/5/10 s.
- Reads /proc/net/nf_conntrack and, where available, /tmp/dhcp.leases. Up to 8192 connections sampled, up to 500 directional rows returned; larger tables show a truncation warning.
- Standard protocol and state, original/reply direction, counter delta, source/destination filters, DHCP hostnames. Reply endpoints use the reverse original tuple, with translated kernel addresses in tooltips. No experimental application identification.
- CI uses the exact ucode source version of ImmortalWrt 25.12.2 and validates the parser and RPC module and builds the APKs using the pinned SDK.

## Install on the router

Download the application APK, Simplified Chinese language APK, and SHA256SUMS from the same test release, then upload them to the router.

```sh
sha256sum -c SHA256SUMS
apk add --simulate --allow-untrusted ./*.apk
apk add --allow-untrusted ./*.apk
```

If you manually added the earlier Lua menu entry, delete only that manual file:

```sh
rm -f /usr/share/luci/menu.d/luci-app-conntrack-local.json
/etc/init.d/rpcd restart
rm -f /tmp/luci-indexcache*
rm -rf /tmp/luci-modulecache
```

Sign out and back into LuCI. The menu is **Status → ConnTrack (连接跟踪)**.

Runtime test:
```sh
ls -l /proc/net/nf_conntrack
sysctl net.netfilter.nf_conntrack_acct
ubus -v list luci.conntrack
ubus call luci.conntrack snapshot '{"rows":5,"hide_local":false,"sort":"rate"}'
sleep 1
ubus call luci.conntrack snapshot '{"rows":5,"hide_local":false,"sort":"rate"}'
```

Release packages are unofficial and unsigned; checksum verification checks integrity, not publisher identity. Router runtime testing of the new native build is still required. The previous compatibility version is retained in its own release for rollback.
