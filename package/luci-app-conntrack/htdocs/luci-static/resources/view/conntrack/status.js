'use strict';
'require view';
'require rpc';
'require poll';

const snapshot = rpc.declare({
	object: 'luci.conntrack',
	method: 'snapshot',
	params: ['rows', 'src', 'dst', 'hide_local', 'sort'],
	expect: { '': {} },
	reject: true
});

const defaults = { interval: 1, rows: 50, src: '', dst: '', hideLocal: true, sort: 'rate', bits: true };
let settings = Object.assign({}, defaults);
try {
	const saved = JSON.parse(sessionStorage.getItem('luci.conntrack.settings') || '{}');
	settings = Object.assign(settings, saved);
} catch (e) { /* browser storage is optional */ }
if (![1, 2, 5, 10].includes(Number(settings.interval))) settings.interval = 1;
if (![20, 50, 100, 200, 500].includes(Number(settings.rows))) settings.rows = 50;
settings.sort = settings.sort === 'bytes' ? 'bytes' : 'rate';
settings.src = String(settings.src || '').slice(0, 128);
settings.dst = String(settings.dst || '').slice(0, 128);

function save() {
	try { sessionStorage.setItem('luci.conntrack.settings', JSON.stringify(settings)); }
	catch (e) { /* continue without storage */ }
}

function human(value, bits, perSecond) {
	if (value === null || value === undefined || !Number.isFinite(Number(value))) return '—';
	let n = Number(value) * (bits ? 8 : 1);
	const base = bits ? 1000 : 1024;
	const units = bits ? ['b', 'Kb', 'Mb', 'Gb', 'Tb'] : ['B', 'KiB', 'MiB', 'GiB', 'TiB'];
	let i = 0;
	while (n >= base && i < units.length - 1) { n /= base; i++; }
	return n.toFixed(i ? 2 : 0) + ' ' + units[i] + (perSecond ? '/s' : '');
}

function endpoint(ip, port, name) {
	const address = ip.includes(':') ? '[' + ip + ']' : ip;
	return (name || address) + (port ? ':' + port : '');
}

function inputSelect(values, current, changed) {
	const element = E('select', { class: 'cbi-input-select', change: changed },
		values.map(v => E('option', { value: v[0] }, v[1])));
	element.value = String(current);
	return element;
}

return view.extend({
	load() {
		return snapshot(settings.rows, settings.src, settings.dst, !!settings.hideLocal, settings.sort)
			.catch(() => ({ error: 'rpc_failed' }));
	},

	render(initial) {
		const self = this;
		let latest = initial;
		let busy = false;
		let due = 0;
		let pending = false;
		let stopped = false;
		const tbl = E('table', { class: 'table', id: 'conntrack-table' });
		const body = E('tbody');
		const status = E('div', { class: 'cbi-map-descr', role: 'status' }, _('Collecting connection data...'));
		const refresh = E('button', { class: 'btn cbi-button cbi-button-action', click: () => update(true) }, _('Refresh'));
		const bytesHead = E('button', { class: 'btn', click: () => { settings.sort = 'bytes'; changed(); } }, _('Transferred'));
		const rateHead = E('button', { class: 'btn', click: () => { settings.sort = 'rate'; changed(); } }, _('Current rate'));
		const unit = E('button', { class: 'btn', click: () => {
			settings.bits = !settings.bits; save(); paint(latest);
		} }, settings.bits ? 'bit/s' : 'B/s');

		function changed() {
			save();
			due = 0;
			update(true);
		}

		function paint(data) {
			if (!data || data.error) {
				status.textContent = data?.error === 'conntrack_unavailable'
					? _('Connection tracking table is unavailable.')
					: _('RPC request failed; check rpcd and permissions.');
				return;
			}
			const rows = data.rows || [];
			const msgs = [
				_('Tracked connections: %d').format(data.count || 0),
				_('Matching directions: %d').format(data.matched || 0),
				_('Actual sampling interval: %s s').format(data.interval ? Number(data.interval).toFixed(2) : '—'),
			];
			if (!data.interval) msgs.push(_('First sample; rates available after the next refresh.'));
			if (data.missing) msgs.push(_('Some connections lack byte accounting.'));
			if (data.truncated) msgs.push(_('Connection limit reached; results are incomplete.'));
			status.textContent = msgs.join(' · ');
			bytesHead.textContent = _('Transferred') + (settings.sort === 'bytes' ? ' ↓' : '');
			rateHead.textContent = _('Current rate') + (settings.sort === 'rate' ? ' ↓' : '');
			unit.textContent = settings.bits ? 'bit/s' : 'B/s';
			const fragment = document.createDocumentFragment();
			for (const r of rows) {
				const tr = E('tr', { class: 'tr cbi-section-table-row' }, [
					E('td', { class: 'td' }, r[0].toUpperCase()),
					E('td', { class: 'td' }, r[1].toUpperCase()),
					E('td', { class: 'td' }, r[2] === '-' ? '—' : r[2]),
					E('td', { class: 'td' }, r[3] === 'original' ? _('Original') : _('Reply')),
					E('td', { class: 'td', title: r[4] + ' · ' + _('Kernel tuple') + ': ' + r[12] }, endpoint(r[4], r[5], r[10])),
					E('td', { class: 'td', title: r[6] + ' · ' + _('Kernel tuple') + ': ' + r[13] }, endpoint(r[6], r[7], r[11])),
					E('td', { class: 'td right' }, human(r[8], false, false)),
					E('td', { class: 'td right', style: r[9] > 0 ? 'color:#468847;font-weight:bold;' : '' }, human(r[9], settings.bits, true))
				]);
				fragment.appendChild(tr);
			}
			if (!rows.length) fragment.appendChild(E('tr', {}, E('td', { colspan: 8 }, _('No matching connections.'))));
			body.replaceChildren(fragment);
		}

		async function update(force) {
			if (stopped) return;
			if (busy) { if (force) pending = true; return; }
			if (!force && (document.visibilityState === 'hidden' || Date.now() < due)) return;
			busy = true;
			refresh.disabled = true;
			const started = Date.now();
			try {
				const data = await snapshot(settings.rows, settings.src, settings.dst, !!settings.hideLocal, settings.sort);
				latest = data;
				if (!stopped) paint(data);
			} catch (e) {
				if (!stopped) status.textContent = _('RPC request failed; check rpcd and permissions.');
			} finally {
				busy = false;
				if (!stopped) refresh.disabled = false;
				due = started + Number(settings.interval) * 1000 - 100;
				if (pending) { pending = false; update(true); }
			}
		}

		const filterSrc = E('input', { class: 'cbi-input-text', type: 'search', value: settings.src, placeholder: _('IP, hostname or port'), change: ev => {
			settings.src = ev.target.value.slice(0, 128); changed();
		} });
		const filterDst = E('input', { class: 'cbi-input-text', type: 'search', value: settings.dst, placeholder: _('IP, hostname or port'), change: ev => {
			settings.dst = ev.target.value.slice(0, 128); changed();
		} });
		const hide = E('input', { type: 'checkbox', change: ev => {
			settings.hideLocal = ev.target.checked; changed();
		} });
		hide.checked = !!settings.hideLocal;

		const controls = E('div', { class: 'cbi-section', style: 'display:flex;align-items:center;flex-wrap:wrap;gap:12px;' }, [
			E('label', {}, [_('Refresh interval'), ' ', inputSelect([[1,'1 s'],[2,'2 s'],[5,'5 s'],[10,'10 s']], settings.interval,
				ev => { settings.interval = Number(ev.target.value); changed(); })]),
			E('label', {}, [_('Maximum rows'), ' ', inputSelect([[20,'20'],[50,'50'],[100,'100'],[200,'200'],[500,'500']], settings.rows,
				ev => { settings.rows = Number(ev.target.value); changed(); })]),
			E('label', {}, [_('Source'), ' ', filterSrc]),
			E('label', {}, [_('Destination'), ' ', filterDst]),
			E('label', {}, [hide, ' ', _('Hide local-to-local connections')]),
			refresh
		]);

		tbl.appendChild(E('thead', {}, E('tr', { class: 'tr table-titles' }, [
			E('th', { class: 'th' }, _('Network')),
			E('th', { class: 'th' }, _('Protocol')),
			E('th', { class: 'th' }, _('State')),
			E('th', { class: 'th' }, _('Direction')),
			E('th', { class: 'th' }, _('Source')),
			E('th', { class: 'th' }, _('Destination')),
			E('th', { class: 'th' }, bytesHead),
			E('th', { class: 'th' }, [rateHead, ' ', unit])
		])));
		tbl.appendChild(body);
		paint(initial);
		due = Date.now() + Number(settings.interval) * 1000 - 100;
		const tick = () => update(false);
		poll.add(tick, 1);
		window.addEventListener('pagehide', () => { stopped = true; poll.remove(tick); }, { once: true });

		return E('div', {}, [
			E('h2', {}, _('ConnTrack')),
			E('p', { class: 'cbi-map-descr' }, _('Live connection rates from the kernel accounting table. Reply endpoints are shown in the logical reverse direction of the original connection.')),
			controls, status,
			E('div', { style: 'overflow-x:auto;' }, tbl)
		]);
	},
	handleSave: null,
	handleSaveApply: null,
	handleReset: null
});
