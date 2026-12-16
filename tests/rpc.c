/* Run the packaged .so with musl and the SDK's real blobmsg implementation.
 * Substitute file input and the two ubus transport calls in this test process. */
#include <rpcd/plugin.h>
#include <assert.h>
#include <stdlib.h>
#include <string.h>

static struct ubus_object *object;
static int sample;
static int replies;

FILE *fopen(const char *path, const char *mode)
{
	if (!strcmp(path, "/proc/net/nf_conntrack"))
		path = sample ? "flows1" : "flows0";
	else if (!strcmp(path, "/tmp/dhcp.leases"))
		path = "leases";
	else
		return NULL;
	int fd = open(path, O_RDONLY);
	return fd < 0 ? NULL : fdopen(fd, mode);
}

int ubus_add_object(struct ubus_context *ctx, struct ubus_object *obj)
{
	(void)ctx;
	object = obj;
	return 0;
}

int ubus_send_reply(struct ubus_context *ctx, struct ubus_request_data *req, struct blob_attr *msg)
{
	(void)ctx;
	(void)req;
	char *json = blobmsg_format_json(msg, true);
	assert(json);
	puts(json);
	free(json);
	replies++;
	return 0;
}

int main(int argc, char **argv)
{
	assert(argc == 2);
	void *handle = dlopen(argv[1], RTLD_NOW);
	if (!handle) {
		fprintf(stderr, "%s\n", dlerror());
		return 1;
	}
	struct rpc_plugin *plugin = dlsym(handle, "rpc_plugin");
	if (!plugin) {
		fprintf(stderr, "rpc_plugin lookup failed: %s\n", dlerror());
		return 1;
	}
	assert(!plugin->init(NULL, NULL));
	assert(object && !strcmp(object->name, "luci.conntrack"));
	const struct ubus_method *method = object->methods;
	assert(method && !strcmp(method->name, "snapshot"));
	struct blob_buf args = { 0 };
	blob_buf_init(&args, 0);
	blobmsg_add_u32(&args, "rows", 50);
	blobmsg_add_u8(&args, "hide_local", 1);
	blobmsg_add_string(&args, "sort", "rate");
	assert(!method->handler(NULL, object, NULL, method->name, args.head));
	sleep(1);
	sample = 1;
	assert(!method->handler(NULL, object, NULL, method->name, args.head));
	blob_buf_init(&args, 0);
	blobmsg_add_u32(&args, "rows", 500);
	blobmsg_add_string(&args, "sort", "bytes");
	blobmsg_add_string(&args, "dst", "CLIENT-");
	assert(!method->handler(NULL, object, NULL, method->name, args.head));
	blob_buf_free(&args);
	assert(replies == 3);
	return 0;
}
