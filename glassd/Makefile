PKGS = gtk+-3.0 gtk-layer-shell-0 json-glib-1.0 gio-unix-2.0
CFLAGS ?= -O2 -pipe
CFLAGS += -Wall -Wextra -Wno-deprecated-declarations $(shell pkg-config --cflags $(PKGS))
LDLIBS = $(shell pkg-config --libs $(PKGS)) -lm
PREFIX ?= $(HOME)/.local

glassd: main.c draw.c config.c dock.c widgets.c notify.c panels.c netmenu.c settings.c about.c common.h
	$(CC) $(CFLAGS) $(filter %.c,$^) -o $@ $(LDLIBS)

install: glassd
	install -Dm755 glassd $(PREFIX)/bin/glassd

clean:
	rm -f glassd
.PHONY: install clean
