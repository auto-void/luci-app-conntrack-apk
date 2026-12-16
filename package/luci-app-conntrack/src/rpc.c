#include <rpcd/plugin.h>
#include <string.h>
#include <time.h>

#include "conntrack.h"

#define CT_TABLE "/proc/net/nf_conntrack"
#define CT_LEASES "/tmp/dhcp.leases"

enum { ROWS, SRC, DST, HIDE_LOCAL, SORT, N_ARGS };

static const struct blobmsg_policy policy[N_ARGS] = {
	[ROWS] = { .name = "rows", .type = BLOBMSG_TYPE_INT32 },
	[SRC] = { .name = "src", .type = BLOBMSG_TYPE_STRING },
	[DST] = { .name = "dst", .type = BLOBMSG_TYPE_STRING },
	[HIDE_LOCAL] = { .name = "hide_local", .type = BLOBMSG_TYPE_BOOL },
	[SORT] = { .name = "sort", .type = BLOBMSG_TYPE_STRING },
};

static struct ct_sample *cache;

static void expire(struct uloop_timeout *timeout)
{
	(void)timeout;
	ct_free(cache);
	cache = NULL;
}

static struct uloop_timeout expiry = { .cb = expire };

static void parse_query(struct blob_attr *msg, struct ct_query *q)
{
	struct blob_attr *args[N_ARGS] = { 0 };
	if (msg)
		blobmsg_parse(policy, N_ARGS, args, blob_data(msg), blob_len(msg));
	q->rows = args[ROWS] ? (int32_t)blobmsg_get_u32(args[ROWS]) : 50;
	q->hide_local = args[HIDE_LOCAL] && blobmsg_get_bool(args[HIDE_LOCAL]);
	q->by_bytes = args[SORT] && !strcmp(blobmsg_get_string(args[SORT]), "bytes");
	if (args[SRC])
		snprintf(q->src, sizeof(q->src), "%s", blobmsg_get_string(args[SRC]));
	if (args[DST])
		snprintf(q->dst, sizeof(q->dst), "%s", blobmsg_get_string(args[DST]));
}

static int add_null(struct blob_buf *buf)
{
	return blobmsg_add_field(buf, BLOBMSG_TYPE_UNSPEC, NULL, NULL, 0);
}

static bool add_row(struct blob_buf *buf, const struct ct_row *row)
{
	const struct ct_flow *f = row->flow;
	const int d = row->dir;
	const struct ct_tuple *t = &f->key.tuple[0];
	const struct ct_tuple *actual = &f->key.tuple[d];
	void *array = blobmsg_open_array(buf, NULL);
	if (!array)
		return false;

	/* Logical reverse endpoints for display, translated addresses for tooltips. */
	if (blobmsg_add_string(buf, NULL, f->key.family) ||
	    blobmsg_add_string(buf, NULL, f->key.proto) ||
	    blobmsg_add_string(buf, NULL, f->state) ||
	    blobmsg_add_string(buf, NULL, d ? "reply" : "original") ||
	    blobmsg_add_string(buf, NULL, d ? t->dst : t->src) ||
	    blobmsg_add_string(buf, NULL, d ? t->dport : t->sport) ||
	    blobmsg_add_string(buf, NULL, d ? t->src : t->dst) ||
	    blobmsg_add_string(buf, NULL, d ? t->sport : t->dport))
		return false;
	if (!f->accounted[d]) {
		if (add_null(buf))
			return false;
	} else if (f->bytes[d] > INT64_MAX) {
		if (blobmsg_add_double(buf, NULL, (double)f->bytes[d]))
			return false;
	} else if (blobmsg_add_u64(buf, NULL, f->bytes[d])) {
		return false;
	}
	if ((f->rate[d] < 0 ? add_null(buf) : blobmsg_add_double(buf, NULL, f->rate[d])) ||
	    blobmsg_add_string(buf, NULL, row->src_name) ||
	    blobmsg_add_string(buf, NULL, row->dst_name) ||
	    blobmsg_add_string(buf, NULL, actual->src) ||
	    blobmsg_add_string(buf, NULL, actual->dst))
		return false;
	blobmsg_close_array(buf, array);
	return true;
}

static bool encode(struct blob_buf *buf, const struct ct_result *result)
{
	void *rows = blobmsg_open_array(buf, "rows");
	if (!rows)
		return false;
	for (unsigned i = 0; i < result->length; i++)
		if (!add_row(buf, &result->rows[i]))
			return false;
	blobmsg_close_array(buf, rows);
	return !blobmsg_add_double(buf, "interval", result->interval) &&
	       !blobmsg_add_u32(buf, "count", result->count) &&
	       !blobmsg_add_u32(buf, "matched", result->matched) &&
	       !blobmsg_add_u32(buf, "missing", result->missing) &&
	       !blobmsg_add_u8(buf, "truncated", result->truncated);
}

static int snapshot(struct ubus_context *ctx, struct ubus_object *obj,
                    struct ubus_request_data *req, const char *method, struct blob_attr *msg)
{
	(void)obj;
	(void)method;
	struct timespec ts;
	struct ct_query query = { 0 };
	struct ct_result result;
	struct blob_buf buf = { 0 };
	if (clock_gettime(CLOCK_MONOTONIC, &ts) || blob_buf_init(&buf, 0))
		return UBUS_STATUS_UNKNOWN_ERROR;

	parse_query(msg, &query);
	double now = ts.tv_sec + ts.tv_nsec / 1e9;
	bool ok;
	if (ct_snapshot(&cache, CT_TABLE, CT_LEASES, now, &query, &result)) {
		uloop_timeout_set(&expiry, CT_MAX_AGE * 1000);
		ok = encode(&buf, &result);
	} else {
		ok = !blobmsg_add_string(&buf, "error", "conntrack_unavailable");
	}
	int status = ok ? ubus_send_reply(ctx, req, buf.head) : UBUS_STATUS_UNKNOWN_ERROR;
	blob_buf_free(&buf);
	return status;
}

static int init(const struct rpc_daemon_ops *ops, struct ubus_context *ctx)
{
	(void)ops;
	static const struct ubus_method methods[] = { UBUS_METHOD("snapshot", snapshot, policy) };
	static struct ubus_object_type type = UBUS_OBJECT_TYPE("luci.conntrack", methods);
	static struct ubus_object object = {
		.name = "luci.conntrack",
		.type = &type,
		.methods = methods,
		.n_methods = ARRAY_SIZE(methods),
	};
	return ubus_add_object(ctx, &object);
}

struct rpc_plugin rpc_plugin = { .init = init };
