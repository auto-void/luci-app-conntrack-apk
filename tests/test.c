#include "conntrack.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

#define UDP "ipv4 2 udp 17 29 src=192.168.0.12 dst=8.8.8.8 sport=54321 dport=53 packets=1 "
#define REPLY "src=8.8.8.8 dst=10.30.10.20 sport=53 dport=23456 packets=2 "
#define TCP "ipv4 2 tcp 6 10 ESTABLISHED src=10.0.0.1 dst=172.31.255.2 sport=100 dport=443 " \
            "src=172.31.255.2 dst=10.0.0.1 sport=443 dport=100 [ASSURED] mark=0 use=1\n"

static struct ct_sample *cache;
static struct ct_result result;
static struct ct_query query = { .rows = 50, .by_bytes = true };

static void write_text(const char *path, const char *text)
{
	FILE *fp = fopen(path, "w");
	assert(fp);
	assert(fputs(text, fp) >= 0);
	assert(!fclose(fp));
}

static void refresh(double at)
{
	assert(ct_snapshot(&cache, "table", "leases", at, &query, &result));
}

static void test_sampling(void)
{
	write_text("leases", "malformed\n0 aa 192.168.0.12 test-client *\n0 bb 8.8.8.8 * *\n");
	write_text("table", "garbage\nipv4 2 udp 17 5 src=x dst=y\n" TCP
	           UDP "bytes=80 " REPLY "bytes=128 [ASSURED] mark=0 use=1\n");
	refresh(10);
	assert(result.count == 2 && result.matched == 4 && result.length == 4);
	assert(result.missing == 1 && !result.interval);
	const struct ct_row *row = &result.rows[0];
	assert(row->dir == 1 && !strcmp(row->dst_name, "test-client"));
	assert(row->flow->bytes[1] == 128 && row->flow->rate[1] < 0);
	assert(!strcmp(row->flow->key.tuple[1].dst, "10.30.10.20"));
	assert(!strcmp(row->flow->state, "ASSURED"));
	assert(!strcmp(result.rows[2].flow->state, "ESTABLISHED"));
	assert(!result.rows[2].flow->accounted[0]);

	write_text("table", UDP "bytes=180 " REPLY "bytes=128 [ASSURED]\n" TCP);
	query.hide_local = true;
	query.by_bytes = false;
	strcpy(query.src, "CLIENT");
	strcpy(query.dst, "53");
	refresh(10.1);
	assert(!result.interval && result.length == 1 && result.rows[0].flow->bytes[0] == 80);
	query.src[0] = query.dst[0] = '\0';
	refresh(12);
	assert(result.interval == 2 && result.matched == 2);
	assert(result.rows[0].dir == 0 && result.rows[0].flow->rate[0] == 50);
	assert(result.rows[1].flow->rate[1] == 0);
	assert(!ct_snapshot(&cache, "nonexistent", "leases", 13, &query, &result));
	write_text("table", UDP "bytes=8 [UNREPLIED] " REPLY "bytes=130\n");
	refresh(14);
	assert(result.interval == 2 && result.rows[0].dir == 1);
	assert(result.rows[0].flow->rate[1] == 1 && result.rows[1].flow->rate[0] < 0);
	assert(!strcmp(result.rows[0].flow->state, "UNREPLIED"));
	refresh(45);
	assert(!result.interval && result.rows[0].flow->rate[0] < 0);
	refresh(1);
	assert(!result.interval);
}

static void test_protocols(void)
{
	write_text("table",
	    "ipv6 10 icmpv6 58 28 src=2001:db8::1 dst=2001:db8::2 type=128 code=0 id=2 "
	    "bytes=64 src=2001:db8::2 dst=2001:db8::1 type=129 code=0 id=2 bytes=64 use=1\n"
	    "ipv6 10 tcp 6 ESTABLISHED src=fd00::1 dst=fe80::1 sport=1 dport=2 "
	    "src=fe80::1 dst=fd00::1 sport=2 dport=1 [HW_OFFLOAD] use=1\n"
	    "ipv4 2 gre 47 15 src=1.2.3.4 dst=5.6.7.8 srckey=0x1 dstkey=0x2 "
	    "src=5.6.7.8 dst=1.2.3.4 srckey=0x2 dstkey=0x1 use=1\n"
	    UDP "bytes=80 " REPLY "bytes=128 zone=1\n"
	    UDP "bytes=400 " REPLY "bytes=200 zone=2\n");
	refresh(2);
	assert(result.count == 5 && result.matched == 8);
	assert(!strcmp(result.rows[0].flow->key.family, "ipv6"));
	assert(!result.rows[0].flow->key.tuple[0].sport[0]);
	assert(!strcmp(result.rows[2].flow->key.tuple[0].srckey, "0x1"));
	query.hide_local = false;
	refresh(2.1);
	assert(result.matched == 10 && !strcmp(result.rows[2].flow->state, "ESTABLISHED"));
	write_text("table",
	    UDP "bytes=410 " REPLY "bytes=200 zone=2\n"
	    UDP "bytes=100 " REPLY "bytes=128 zone=1\n"
	    UDP "bytes=900 " REPLY "bytes=1000 zone=3\n"
	    UDP "bytes=900 src=8.8.8.8 dst=10.30.10.21 sport=53 dport=23456 bytes=130 zone=2\n"
	    "ipv6 10 icmpv6 58 27 src=2001:db8::1 dst=2001:db8::2 type=128 code=0 id=3 "
	    "bytes=128 src=2001:db8::2 dst=2001:db8::1 type=129 code=0 id=3 bytes=128 use=1\n");
	refresh(3);
	assert(result.rows[0].flow->rate[0] == 20 && result.rows[1].flow->rate[0] == 10);
	for (unsigned i = 4; i < result.length; i++)
		assert(result.rows[i].flow->rate[result.rows[i].dir] < 0);
}

static void test_limits(void)
{
	write_text("table", UDP "bytes=18446744073709551615 " REPLY "bytes=18446744073709551616\n"
	           UDP "bytes=-1 " REPLY "bytes=0\n");
	query.by_bytes = true;
	refresh(4);
	assert(result.missing == 2 && result.rows[0].flow->bytes[0] == UINT64_MAX);
	assert(result.rows[1].dir == 1 && result.rows[1].flow->accounted[1]);
	FILE *fp = fopen("table", "w");
	assert(fp);
	for (int i = 0; i < 4096; i++)
		fputc('x', fp);
	fputs(TCP, fp);
	for (int i = 0; i <= CT_MAX_FLOWS; i++)
		fprintf(fp, UDP "bytes=%d " REPLY "bytes=%d zone=%d\n", 2 * i, 2 * i + 1, i);
	assert(!fclose(fp));
	query.rows = 10000;
	refresh(5);
	assert(result.count == CT_MAX_FLOWS && result.matched == 2 * CT_MAX_FLOWS);
	assert(result.length == CT_MAX_ROWS && result.truncated);
	for (unsigned i = 0; i < result.length; i++) {
		struct ct_row row = result.rows[i];
		assert(row.flow->bytes[row.dir] == CT_MAX_FLOWS * 2 - i - 1);
	}
	query.rows = -1;
	refresh(5.2);
	assert(result.length == 1 && result.rows[0].flow->bytes[1] == CT_MAX_FLOWS * 2 - 1);
	write_text("table", "");
	refresh(6);
	assert(!result.count && !result.length && !result.truncated);
}

int main(void)
{
	test_sampling();
	test_protocols();
	test_limits();
	ct_free(cache);
	puts("Snapshot regression tests passed");
	return 0;
}
