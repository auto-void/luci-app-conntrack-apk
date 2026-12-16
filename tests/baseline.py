"""Profile the actual 1.0.4-r4 snapshot with only the file paths and clock probes changed."""
import subprocess
import sys
from pathlib import Path

from fixture import generate

revision = "f8c528ab34affe4a6a47474f4394da63417eca4a"
folder = Path(sys.argv[1]).resolve()
generate(folder, 711)


def original(path):
    source = f"{revision}:package/luci-app-conntrack/root/usr/share/{path}"
    return subprocess.check_output(["git", "show", source], text=True)


(folder / "luci").mkdir(exist_ok=True)
(folder / "luci/conntrack.uc").write_text(original("ucode/luci/conntrack.uc"))
plugin = original("rpcd/ucode/luci.conntrack")
plugin = plugin.replace("'/proc/net/nf_conntrack'", "'flows'").replace("'/tmp/dhcp.leases'", "'leases'")
plugin = plugin.replace("const now = uptime();", "const now = uptime(); let parsing = 0;")
plugin = plugin.replace("const f = parse_line(line);", """
        const start_parse = uptime();
        const f = parse_line(line);
        parsing += uptime() - start_parse;""")
plugin = plugin.replace("fp.close();", """fp.close();
    printf('parse=%.3f ms, rest of collection=%.3f ms, ', parsing * 1000,
           (uptime() - now - parsing) * 1000);""")
plugin = plugin.replace("const hosts = hostnames();", "const select_start = uptime(); const hosts = hostnames();")
plugin = plugin.replace("sort(rows,", "const sort_start = uptime(); sort(rows,")
plugin = plugin.replace("const matched =", """
    printf('filter+rows=%.3f ms, sort=%.3f ms, ', (sort_start - select_start) * 1000,
           (uptime() - sort_start) * 1000);
    const matched =""")
(folder / "baseline.uc").write_text(plugin)
(folder / "run.uc").write_text("""
'use strict';
import { readfile, writefile } from 'fs';
function ms() {
    const t = clock(true);
    return t[0] * 1000.0 + t[1] / 1000000.0;
}
const method = loadfile('baseline.uc')()['luci.conntrack'].snapshot;
for (let n = 0; n < 4; n++) {
    writefile('flows', readfile('flows' + (n ? 1 : 0)));
    const start = ms();
    const data = method.call({args:{rows:50,hide_local:true,sort:'rate'}});
    const elapsed = ms() - start;
    if (data.count != 711 || data.matched != 1422 || length(data.rows) != 50)
        die('baseline sample mismatch');
    printf('ucode snapshot=%.3f ms\\n', elapsed);
    sleep(400);
}
""")
build = Path(sys.argv[2]).resolve()
subprocess.run([build / "ucode", "-L", build, "-L", folder, "run.uc"], cwd=folder, check=True)
