PKGS = gtk+-3.0 gtk-layer-shell-0 json-glib-1.0 gio-unix-2.0 wayland-client
WLP = $(shell pkg-config --variable=pkgdatadir wayland-protocols)/staging/ext-idle-notify/ext-idle-notify-v1.xml
CFLAGS ?= -O2 -pipe
CFLAGS += -Wall -Wextra -Wno-deprecated-declarations $(shell pkg-config --cflags $(PKGS))
LDLIBS = $(shell pkg-config --libs $(PKGS)) -lm
PREFIX ?= $(HOME)/.local

glassd: ext-idle-notify-v1-protocol.c ext-idle-notify-v1-client.h grab.c privacy.c screentime.c share.c quicklook.c input.c idle.c stack.c appmenu.c focus.c sound.c nightshift.c keys.c timer.c corners.c power.c nc.c shot.c menu.c overview.c minfx.c desk.c wall.c weather.c switcher.c osd.c main.c draw.c config.c dock.c widgets.c media.c notify.c panels.c spotlight.c netmenu.c settings.c about.c common.h
	$(CC) $(CFLAGS) -I. $(filter %.c,$^) -o $@ $(LDLIBS)

# Wayland's idle protocol, for Screen Time: generated from the system's wayland-protocols
ext-idle-notify-v1-client.h:
	wayland-scanner client-header $(WLP) $@
ext-idle-notify-v1-protocol.c:
	wayland-scanner private-code $(WLP) $@

install: glassd
	install -Dm755 glassd $(PREFIX)/bin/glassd

clean:
	rm -f glassd ext-idle-notify-v1-client.h ext-idle-notify-v1-protocol.c
.PHONY: install clean
