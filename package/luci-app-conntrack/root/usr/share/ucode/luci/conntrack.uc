'use strict';

// Parse the kernel's original and reply tuple without assuming TCP ports/state.
export function parse_line(line) {
	const f = split(trim(line), /\s+/);
	if (length(f) < 7 || (f[0] != 'ipv4' && f[0] != 'ipv6'))
		return null;

	let orig = {}, reply = {}, side = null, tuple_count = 0, zone = '';
	let state = match(f[5], /^[A-Z_]+$/) ? f[5] : '';
	for (let i = 5; i < length(f); i++) {
		const t = f[i];
		if (t == '[UNREPLIED]' && !state) state = 'UNREPLIED';
		else if (t == '[ASSURED]' && !state) state = 'ASSURED';
		const m = match(t, /^([a-z_]+)=(.*)$/);
		if (!m) continue;
		const k = m[1], v = m[2];
		if (k == 'zone') zone = v;
		if (k == 'src') {
			tuple_count++;
			if (tuple_count == 1) side = orig;
			else if (tuple_count == 2) side = reply;
			else { side = null; continue; }
		}
		if (side != null && match(k, /^(src|dst|sport|dport|bytes|type|code|id|srckey|dstkey|packets)$/))
			side[k] = v;
	}
	if (!orig.src || !orig.dst || !reply.src || !reply.dst)
		return null;

	const a = orig, b = reply;
	const key = join('|', [f[0], f[2], zone, a.src, a.dst, a.sport ?? '',
		a.dport ?? '', a.type ?? '', a.code ?? '', a.id ?? '', a.srckey ?? '', a.dstkey ?? '',
		b.src, b.dst, b.sport ?? '', b.dport ?? '', b.id ?? '']);
	const bytes1 = a.bytes != null ? int(a.bytes) : null;
	const bytes2 = b.bytes != null ? int(b.bytes) : null;
	return {
		key, family: f[0], proto: f[2], state: state || '-',
		src: a.src, dst: a.dst, sport: a.sport ?? '', dport: a.dport ?? '',
		reply_src: b.src, reply_dst: b.dst, reply_sport: b.sport ?? '', reply_dport: b.dport ?? '',
		bytes1, bytes2
	};
};

export function rate(current, previous, seconds) {
	if (current == null || previous == null || seconds <= 0 || current < previous)
		return null;
	return (current - previous) / seconds;
};

export function local_ip(ip) {
	return !!match(ip, /^(127\.|10\.|192\.168\.|169\.254\.|172\.(1[6-9]|2[0-9]|3[01])\.|0\.0\.0\.0$|::1$|::$|f[cCdD]|[fF][eE][89aAbB])/);
};
