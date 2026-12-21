PREFIX ?= $(HOME)/.local
CFLAGS ?= -O2 -g
OPT_FLAGS = -flto -ffunction-sections -fdata-sections
OPT_LDFLAGS = -Wl,--gc-sections
PKGS = wayland-client libcanberra x11 xfixes
FLAGS = -std=c11 -Wall -Wextra -Wpedantic -D_GNU_SOURCE -Ibuild $(shell pkg-config --cflags $(PKGS) libsodium)
LIBS = $(shell pkg-config --libs $(PKGS))
XML = protocol/ext-data-control-v1.xml
WLR_XML = protocol/wlr-data-control-unstable-v1.xml
SOURCES = src/main.c src/wayland.c src/x11.c src/text.c build/protocol.c build/wlr-protocol.c
BIN = build/bin/proofclick
UI_BIN = build/bin/proofclick-ui
ARCH := $(shell uname -m)
PORTABLE = build/proofclick-linux-$(subst aarch64,arm64,$(ARCH))
SODIUM_NOTICE ?= /usr/share/doc/libsodium-dev/copyright
UNIT = share/systemd/user/proofclick.service
LICENSES = share/licenses/proofclick
DEST = $(DESTDIR)$(PREFIX)

.PHONY: all ui clean install install-portable install-ui uninstall test portable
all: $(BIN)
ui: $(UI_BIN)

build/client.h build/protocol.c: $(XML)
	@mkdir -p build
	wayland-scanner $(if $(filter %.c,$@),private-code,client-header) $< $@

build/wlr-client.h build/wlr-protocol.c: $(WLR_XML)
	@mkdir -p build
	wayland-scanner $(if $(filter %.c,$@),private-code,client-header) $< $@

# Both builds carry the same PCM files. Only the portable build links libsodium statically.
build/snap.inc: assets/snap.wav
	@mkdir -p build
	od -An -v -tu1 $< | sed -E 's/([0-9]+)/\1,/g' > $@

build/thock.inc: assets/thock.wav
	@mkdir -p build
	od -An -v -tu1 $< | sed -E 's/([0-9]+)/\1,/g' > $@

build/pop.inc: assets/pop.wav
	@mkdir -p build
	od -An -v -tu1 $< | sed -E 's/([0-9]+)/\1,/g' > $@

build/logo.inc: assets/proofclick.svg
	@mkdir -p build
	od -An -v -tu1 $< | sed -E 's/([0-9]+)/\1,/g' > $@

build/notices.inc: LICENSE $(XML) $(WLR_XML) $(SODIUM_NOTICE)
	@mkdir -p build
	(cat LICENSE; sed -n '/<copyright>/,/<\/copyright>/p' $(XML) $(WLR_XML); cat "$(SODIUM_NOTICE)") | \
	  od -An -v -tu1 | sed -E 's/([0-9]+)/\1,/g' > $@

$(BIN) $(PORTABLE): $(SOURCES) src/text.h src/proofclick.h build/client.h build/wlr-client.h build/snap.inc build/thock.inc build/pop.inc

$(BIN):
	@mkdir -p $(@D)
	$(CC) $(CPPFLAGS) $(FLAGS) $(OPT_FLAGS) $(CFLAGS) $(SOURCES) $(OPT_LDFLAGS) $(LDFLAGS) $(LIBS) $(shell pkg-config --libs libsodium) -o $@

$(UI_BIN): src/ui.c build/snap.inc build/thock.inc build/pop.inc build/logo.inc
	@mkdir -p $(@D)
	$(CC) $(CPPFLAGS) -std=c11 -Wall -Wextra -Wpedantic -D_GNU_SOURCE -Ibuild $(OPT_FLAGS) $(CFLAGS) src/ui.c $(OPT_LDFLAGS) $(LDFLAGS) $(shell pkg-config --cflags --libs gtk+-3.0 libcanberra) -o $@

$(PORTABLE): build/notices.inc
	$(CC) $(CPPFLAGS) $(FLAGS) $(OPT_FLAGS) $(CFLAGS) -DPORTABLE $(SOURCES) $(OPT_LDFLAGS) $(LDFLAGS) $(LIBS) -l:libsodium.a -s -o $@

portable: $(PORTABLE)
	cd build && sha256sum $(notdir $(PORTABLE)) > $(notdir $(PORTABLE)).sha256

test: all
	python3 tests/test.py $(BIN)

install: $(BIN)
install-portable: $(PORTABLE)
install install-portable:
	sed 's|@PREFIX@|$(PREFIX)|g' proofclick.service.in > build/proofclick.service
	install -Dm755 $< "$(DEST)/bin/proofclick"
	install -Dm644 build/proofclick.service "$(DEST)/$(UNIT)"
	install -Dm644 LICENSE "$(DEST)/$(LICENSES)/LICENSE"
	install -Dm644 $(XML) "$(DEST)/$(LICENSES)/ext-data-control-v1.xml"
	install -Dm644 $(WLR_XML) "$(DEST)/$(LICENSES)/wlr-data-control-unstable-v1.xml"

install-ui: ui
	install -Dm755 $(UI_BIN) "$(DEST)/bin/proofclick-ui"
	install -Dm644 packaging/proofclick.desktop "$(DEST)/share/applications/proofclick.desktop"
	install -Dm644 assets/proofclick.svg "$(DEST)/share/icons/hicolor/scalable/apps/proofclick.svg"

uninstall:
	rm -f "$(DEST)/bin/proofclick" "$(DEST)/bin/proofclick-ui" "$(DEST)/$(UNIT)" \
	  "$(DEST)/share/applications/proofclick.desktop" \
	  "$(DEST)/share/icons/hicolor/scalable/apps/proofclick.svg" \
	  "$(DEST)/$(LICENSES)/LICENSE" "$(DEST)/$(LICENSES)/ext-data-control-v1.xml" \
	  "$(DEST)/$(LICENSES)/wlr-data-control-unstable-v1.xml"

clean:
	rm -rf build

.PHONY: test-desktop
test-desktop: all ui build/test-owner build/bin/test-ui
	python3 tests/desktop.py

build/test-owner: tests/x11.c
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -Wall -Wextra $< -lX11 -o $@

build/bin/test-ui: tests/ui.c $(UI_BIN)
	$(CC) $(CFLAGS) -Wall -Wextra -D_GNU_SOURCE -Ibuild $< $(shell pkg-config --cflags --libs gtk+-3.0 libcanberra) -o $@
