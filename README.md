# luci-app-conntrack APK for ImmortalWrt

Unofficial, reproducible build recipe for [simonchen/luci-app-conntrack](https://github.com/simonchen/luci-app-conntrack) 1.0.4. This repository contains only the build workflow and compatibility script; the upstream source is fetched at a fixed commit.

## Target

- ImmortalWrt 25.12.2 / mediatek/filogic / aarch64_cortex-a53
- Official SDK, GCC 14.3.0, musl; SHA256 pinned in workflow
- APK application plus Simplified Chinese translation (zh-cn)

## Changes

- Declare LuCI Lua runtime and compatibility dependencies; convert PO source directory to zh_Hans.
- Use LuCI HTTP bridge for the normal conntrack stream, bound each connection's lifetime, validate the settings POST with LuCI CSRF token, and ship an initial UCI config.
- No custom kmod, no kernel patch, no experimental payload telemetry.
- Disable external GeoIP requests and remote icons/scripts in the local-only build. Basic IP/port/protocol, per-direction rate, filters, sorting and local hostnames remain.
- Builds are published as **prereleases** pending real-device validation.

## Install (after CI produces a release)

1. Download both APKs and SHA256SUMS from [Releases](https://github.com/auto-void/luci-app-conntrack-apk/releases).
2. GitHub Release replaces `~` in the translation filename with `.`. For build 1, rename `luci-i18n-conntrack-zh-cn-26.257.63807.a9d3b8d.apk` to `luci-i18n-conntrack-zh-cn-26.257.63807~a9d3b8d.apk` to match the checksum manifest (the APK contents are unchanged). In the directory containing the two APKs, run `sha256sum -c SHA256SUMS`.
3. Check dependencies: `apk search -x luci-lua-runtime`, `apk search -x luci-compat`, `apk search -x luci-lib-jsonc`.
4. Preview using `apk add --simulate --allow-untrusted ./luci-app-conntrack-*.apk ./luci-i18n-conntrack-zh-cn-*.apk`. Install using the same command without `--simulate` only if the preview succeeds. These are unofficial unsigned packages; checksums verify file integrity, not publisher trust.
5. Check `ls -l /proc/net/nf_conntrack` and `sysctl net.netfilter.nf_conntrack_acct`. Byte counters are required; if accounting is disabled, enabling the existing sysctl is optional (does not require a kernel patch). New connections may be required.
6. Open Network → ConnTrack in LuCI. Verify live rates with a known transfer, IPv4/IPv6, filters, and that closing the page ends collection.

Uninstall: `apk del luci-i18n-conntrack-zh-cn luci-app-conntrack`.

## Status

[Build 1](https://github.com/auto-void/luci-app-conntrack-apk/actions/runs/49739365475) passed both build and release jobs. The [test release](https://github.com/auto-void/luci-app-conntrack-apk/releases/tag/immortalwrt-25.12.2-build-1) includes both noarch APKs. Router runtime tests remain pending; compile success does not establish runtime compatibility. The source repository has no explicit license file at the inspected revision; preserve upstream attribution and check upstream permissions before further redistribution.
