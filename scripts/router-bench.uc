'use strict';

import { readfile, popen } from 'fs';
import { connect } from 'ubus';

function milliseconds() {
	const t = clock(true);
	return t[0] * 1000.0 + t[1] / 1000000.0;
}

function usage(pid) {
	const line = readfile('/proc/' + pid + '/stat');
	if (!line) die('rpcd stopped during measurement');
	const fields = split(trim(line), /\s+/);
	if (fields[1] != '(rpcd)') die('rpcd process changed');
	return { ticks: int(fields[13]) + int(fields[14]), start: fields[21] };
}

const proc = popen('pidof rpcd');
if (!proc) die('pidof failed');
const pid = trim(proc.read('all') ?? '');
proc.close();
if (!match(pid, /^[0-9]+$/)) die('Expected one rpcd process');
const bus = connect();
if (!bus) die('ubus unavailable');

const times = [];
const args = { rows: 50, hide_local: true, sort: 'rate' };
let minCount = 8192, maxCount = 0, intervals = 0, seconds = 0, late = 0;
const initial = usage(pid);
const start = milliseconds();
for (let n = 0; n < 30; n++) {
	const sent = milliseconds();
	const data = bus.call('luci.conntrack', 'snapshot', args);
	const elapsed = milliseconds() - sent;
	if (!data || data.error || type(data.rows) != 'array') die('snapshot failed');
	push(times, elapsed);
	minCount = min(minCount, data.count);
	maxCount = max(maxCount, data.count);
	if (n > 0 && data.interval > 0) {
		intervals++;
		seconds += data.interval;
	}
	if (elapsed >= 1000) late++;
	const remaining = 1000 - (milliseconds() - sent);
	if (remaining > 0) sleep(int(remaining + 0.5));
}
const duration = milliseconds() - start;
const finalUsage = usage(pid);
if (initial.start != finalUsage.start) die('rpcd restarted during measurement');
sort(times, (a, b) => a < b ? -1 : a > b ? 1 : 0);
// Linux arm64 exports process time in USER_HZ units (100 ticks per second).
const cpu = (finalUsage.ticks - initial.ticks) * 1000.0 / duration;
printf('flows %d..%d, 30 requests in %.2f s, rpcd %.2f%% of one core\n',
       minCount, maxCount, duration / 1000.0, cpu);
printf('ubus p50 %.2f ms, p95 %.2f ms, max %.2f ms, >=1s %d\n',
       (times[14] + times[15]) / 2.0, times[28], times[29], late);
if (intervals)
	printf('mean reported sample interval %.3f s (%d intervals)\n', seconds / intervals, intervals);
