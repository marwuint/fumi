CC ?= cc
PKG_CONFIG ?= pkg-config
PREFIX ?= /usr/local

CPPFLAGS += $(shell $(PKG_CONFIG) --cflags gtk4)
CFLAGS ?= -O2 -pipe
CFLAGS += -std=c11 -Wall -Wextra -Wpedantic
LDLIBS += $(shell $(PKG_CONFIG) --libs gtk4)

PROGRAMS := build/oneclock build/cuptimer build/onepoint build/lmbat build/kanon-info build/suzutodo

.PHONY: all clean install uninstall

all: $(PROGRAMS)

build:
	mkdir -p $@

build/oneclock: src/oneclock.c src/xpm-util.h assets/oneclock/char01.xpm assets/oneclock/char02.xpm assets/oneclock/char03.xpm assets/oneclock/char04.xpm assets/oneclock/char05.xpm assets/oneclock/char06.xpm | build
	$(CC) $(CPPFLAGS) $(CFLAGS) $< -o $@ $(LDFLAGS) $(LDLIBS)

build/cuptimer: src/cuptimer.c src/xpm-util.h assets/cuptimer/anim01.xpm assets/cuptimer/anim02.xpm assets/cuptimer/anim03.xpm | build
	$(CC) $(CPPFLAGS) $(CFLAGS) $< -o $@ $(LDFLAGS) $(LDLIBS)

build/onepoint: src/onepoint.c src/xpm-util.h assets/onepoint/misaki.xpm | build
	$(CC) $(CPPFLAGS) $(CFLAGS) $< -o $@ $(LDFLAGS) $(LDLIBS)

build/lmbat: src/lmbat.c src/xpm-util.h $(wildcard assets/battery/*.xpm) | build
	$(CC) $(CPPFLAGS) $(CFLAGS) $< -o $@ $(LDFLAGS) $(LDLIBS)

build/kanon-info: src/kanon-info.c src/xpm-util.h assets/kanon-info/snow.xpm | build
	$(CC) $(CPPFLAGS) $(CFLAGS) $< -o $@ $(LDFLAGS) $(LDLIBS) -lm

build/suzutodo: src/suzutodo.c src/xpm-util.h assets/suzutodo/background.xpm assets/suzutodo/suzu-smile.xpm | build
	$(CC) $(CPPFLAGS) $(CFLAGS) $< -o $@ $(LDFLAGS) $(LDLIBS)

install: all
	install -Dm755 build/oneclock $(DESTDIR)$(PREFIX)/bin/oneclock
	install -Dm755 build/cuptimer $(DESTDIR)$(PREFIX)/bin/cuptimer
	install -Dm755 build/onepoint $(DESTDIR)$(PREFIX)/bin/onepoint
	install -Dm755 build/lmbat $(DESTDIR)$(PREFIX)/bin/lmbat
	install -Dm755 build/kanon-info $(DESTDIR)$(PREFIX)/bin/kanon-info
	install -Dm755 build/suzutodo $(DESTDIR)$(PREFIX)/bin/suzutodo
	install -Dm644 data/oneclock.desktop $(DESTDIR)$(PREFIX)/share/applications/oneclock.desktop
	install -Dm644 data/cuptimer.desktop $(DESTDIR)$(PREFIX)/share/applications/cuptimer.desktop
	install -Dm644 data/onepoint.desktop $(DESTDIR)$(PREFIX)/share/applications/onepoint.desktop
	install -Dm644 data/lmbat.desktop $(DESTDIR)$(PREFIX)/share/applications/lmbat.desktop
	install -Dm644 data/kanon-info.desktop $(DESTDIR)$(PREFIX)/share/applications/kanon-info.desktop
	install -Dm644 data/suzutodo.desktop $(DESTDIR)$(PREFIX)/share/applications/suzutodo.desktop

uninstall:
	$(RM) $(DESTDIR)$(PREFIX)/bin/oneclock
	$(RM) $(DESTDIR)$(PREFIX)/bin/cuptimer
	$(RM) $(DESTDIR)$(PREFIX)/bin/onepoint
	$(RM) $(DESTDIR)$(PREFIX)/bin/lmbat
	$(RM) $(DESTDIR)$(PREFIX)/bin/kanon-info
	$(RM) $(DESTDIR)$(PREFIX)/bin/suzutodo
	$(RM) $(DESTDIR)$(PREFIX)/share/applications/oneclock.desktop
	$(RM) $(DESTDIR)$(PREFIX)/share/applications/cuptimer.desktop
	$(RM) $(DESTDIR)$(PREFIX)/share/applications/onepoint.desktop
	$(RM) $(DESTDIR)$(PREFIX)/share/applications/lmbat.desktop
	$(RM) $(DESTDIR)$(PREFIX)/share/applications/kanon-info.desktop
	$(RM) $(DESTDIR)$(PREFIX)/share/applications/suzutodo.desktop

clean:
	$(RM) -r build
