.PHONY: clean compile install
.NOTPARALLEL:

compile: conntrack.so

conntrack.so: conntrack.c conntrack.h rpc.c
	$(CC) $(CPPFLAGS) $(CFLAGS) $(FPIC) -fPIC -shared -o $@ conntrack.c rpc.c $(LDFLAGS) -lubus -lubox

install: conntrack.so
	install -Dm755 conntrack.so $(DESTDIR)/usr/lib/rpcd/conntrack.so

clean:
	rm -f conntrack.so
