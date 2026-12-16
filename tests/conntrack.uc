'use strict';
import { parse_line, rate, local_ip } from 'luci.conntrack';

function check(condition, message) { if (!condition) die(message); }

const udp = parse_line('ipv4 2 udp 17 29 src=192.168.0.12 dst=8.8.8.8 sport=54321 dport=53 packets=1 bytes=80 src=8.8.8.8 dst=10.30.10.20 sport=53 dport=23456 packets=2 bytes=128 [ASSURED] mark=0 use=1');
check(udp != null && udp.src == '192.168.0.12' && udp.reply_dst == '10.30.10.20', 'NAT tuples');
check(udp.bytes1 == 80 && udp.bytes2 == 128 && udp.state == 'ASSURED', 'UDP accounting');
const tcp = parse_line('ipv4 2 tcp 6 10 ESTABLISHED src=192.168.0.1 dst=1.1.1.1 sport=111 dport=443 src=1.1.1.1 dst=192.168.0.1 sport=443 dport=111 [ASSURED] mark=0 use=1');
check(tcp.state == 'ESTABLISHED' && tcp.bytes1 == null && tcp.bytes2 == null, 'TCP without accounting');
const icmp = parse_line('ipv6 10 icmpv6 58 28 src=2001:db8::1 dst=2001:db8::2 type=128 code=0 id=2 packets=1 bytes=64 src=2001:db8::2 dst=2001:db8::1 type=129 code=0 id=2 packets=1 bytes=64 mark=0 use=1');
check(icmp.family == 'ipv6' && icmp.sport == '' && icmp.bytes2 == 64, 'IPv6 ICMP');
check(parse_line('invalid input') == null, 'invalid input');
check(rate(1000, 0, 1.0) == 1000 && rate(1000, 500, 2.0) == 250 && rate(0, 100, 1.0) == null && rate(100, null, 1.0) == null, 'rate delta');
check(local_ip('192.168.0.1') && local_ip('fd00::2') && !local_ip('8.8.8.8'), 'local addresses');
const plugin = loadfile('package/luci-app-conntrack/root/usr/share/rpcd/ucode/luci.conntrack')();
const response = plugin['luci.conntrack'].snapshot.call({args:{rows:50,hide_local:true,sort:'rate'}});
check(response.error == 'conntrack_unavailable' || type(response.rows) == 'array', 'RPC snapshot');
print('Native conntrack parser and RPC smoke tests passed\n');
