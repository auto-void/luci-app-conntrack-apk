#!/usr/bin/env python3
"""Small, fail-closed compatibility changes for upstream 1.0.4."""
from pathlib import Path
import sys

pkg = Path(sys.argv[1])

def change(text, old, new, count=1):
    if text.count(old) != count:
        raise RuntimeError(f"Unexpected upstream source ({text.count(old)} matches): {old[:100]}")
    return text.replace(old, new)

make = pkg / "Makefile"
s = make.read_text()
s = change(s, "LUCI_DEPENDS:=+luci-lib-jsonc", "LUCI_DEPENDS:=+luci-lib-jsonc +luci-lua-runtime +luci-compat")
s = change(s, "PKG_RELEASE:=1", "PKG_RELEASE:=2")
make.write_text(s)
# LuCI 25.12 uses BCP47 source directories; package suffix remains zh-cn.
(pkg / "po/zh-cn").rename(pkg / "po/zh_Hans")

ctrl = pkg / "luasrc/controller/conntrack.lua"
s = ctrl.read_text()
s = change(s, 'nixio.fs.access("/proc/net/nf_conntrack")', 'require("nixio.fs").access("/proc/net/nf_conntrack")')
s = change(s, 'call("action_set_settings")', 'post("action_set_settings")')
s = change(s, 'local raw_body = luci.http.content()', 'local raw_body = luci.http.formvalue("payload")')
s = change(s, 'or "false"\n\t}', 'or "false"\n\t}') if False else s
# Drop inactive experimental stream (depends on custom kernel events).
start = s.index("-- Experiment: the performance")
end = s.index("function action_stream()", start)
s = s[:start] + s[end:]
s = change(s, 'local max_rows = tonumber(http.formvalue("rows")) or 50', 'local max_rows = math.max(1, math.min(500, math.floor(tonumber(http.formvalue("rows")) or 50)))')
s = change(s, 'http.context.redirect = false', '-- Use LuCI HTTP bridge rather than legacy stdout.')
s = change(s, 'http.write("retry: 1000\\n\\n")\n\tio.flush()', 'http.write("retry: 1000\\n\\n")')
s = change(s, 'io.write("data: " .. json_str .. "\\n\\n")\n\t\t\tio.flush()', 'http.write("data: " .. json_str .. "\\n\\n")')
# Reconnect periodically so a disconnected browser cannot leave an unlimited collector running.
s = change(s, 'while true do\n\t\tlocal sec = math.floor(interval / 1000)', 'for _ = 1, math.max(2, math.floor(25000 / interval)) do\n\t\tlocal sec = math.floor(interval / 1000)')
s = change(s, 'if remain then payload = remain:match("payload=(%S+)") or "" end', '-- No nonstandard kernel payload telemetry in this build.')
s = change(s, 'if luci.http.getenv("HTTP_CONNECTION") == "close" then\n                        break\n                end', '-- The finite stream reconnects automatically.')
ctrl.write_text(s)
# Keep the normal connection monitor local; don't send destinations to an external GeoIP service
# or load remote JavaScript into the authenticated LuCI session.
view = pkg / "luasrc/view/conntrack/conntrack.htm"
s = view.read_text()
s = "\n".join(line for line in s.split("\n") if not (
    ('<link ' in line or '<script ' in line) and ('https://' in line or 'conntrack_custom_js' in line)))
s = "\n".join(line for line in s.split("\n") if "conntrack_icons_config" not in line)
s = change(s, 'function fetchGeoIp(ip, srcId, dstId, payload) {', 'function fetchGeoIp(ip, srcId, dstId, payload) {\n\t\treturn; // Local-only build')
s = change(s, 'method: "POST",\n\t\t\t\theaders: { "Content-Type": "application/json" },\n\t\t\t\tbody: JSON.stringify(payload)', 'method: "POST",\n\t\t\t\tbody: new URLSearchParams({ token: "<%=luci.dispatcher.context.authtoken%>", payload: JSON.stringify(payload) })')
s = change(s, 'c3.innerHTML = src_display;', 'c3.textContent = src_display;')
s = change(s, 'c4.innerHTML = dst_display;', 'c4.textContent = dst_display;')
# Keep checkbox element for upstream JS but disable the experimental mode.
s = change(s, 'id="show_appname_checkbox"', 'id="show_appname_checkbox" disabled')
view.write_text(s)
# No custom-icon settings pages in the local-only variant.
(pkg / "luasrc/controller/conntrack_icons.lua").unlink()
(pkg / "luasrc/model/cbi/conntrack_icons.lua").unlink()
# The UCI settings package needs an actual file for commits.
config = pkg / "root/etc/config/conntrack"
config.parent.mkdir(parents=True, exist_ok=True)
config.write_text("config global 'settings'\n\toption interval '1500'\n\toption rows '50'\n\toption filter_local 'true'\n\toption show_appname 'false'\n")
# Remove the optional out-of-tree kernel patch from the build tree.
for p in pkg.glob("*.patch"):
    p.unlink()
print("Compatibility edits applied")
