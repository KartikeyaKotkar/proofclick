PREFIX ?= $(HOME)/.local
CFLAGS ?= -O2 -g
PKGS = wayland-client libcanberra
FLAGS = -std=c11 -Wall -Wextra -Wpedantic -D_GNU_SOURCE -Ibuild $(shell pkg-config --cflags $(PKGS) libsodium)
LIBS = $(shell pkg-config --libs $(PKGS))
XML = protocol/ext-data-control-v1.xml
SOURCES = src/main.c src/wayland.c src/text.c build/protocol.c
BIN = build/bin/proofclick
PORTABLE = build/proofclick-linux-x86_64
SODIUM_NOTICE ?= /usr/share/doc/libsodium-dev/copyright
UNIT = share/systemd/user/proofclick.service
LICENSES = share/licenses/proofclick
DEST = $(DESTDIR)$(PREFIX)

.PHONY: all clean install uninstall test portable
all: $(BIN)

build/client.h build/protocol.c: $(XML)
	@mkdir -p build
	wayland-scanner $(if $(filter %.c,$@),private-code,client-header) $< $@

# Both builds carry the same PCM file. Only the portable build links libsodium statically.
build/snap.inc: assets/snap.wav
	@mkdir -p build
	od -An -v -tu1 $< | sed -E 's/([0-9]+)/\1,/g' > $@

build/notices.inc: LICENSE $(XML) $(SODIUM_NOTICE)
	@mkdir -p build
	(cat LICENSE; sed -n '/<copyright>/,/<\/copyright>/p' $(XML); cat "$(SODIUM_NOTICE)") | \
	  od -An -v -tu1 | sed -E 's/([0-9]+)/\1,/g' > $@

$(BIN) $(PORTABLE): $(SOURCES) src/text.h src/proofclick.h build/client.h build/snap.inc

$(BIN):
	@mkdir -p $(@D)
	$(CC) $(CPPFLAGS) $(FLAGS) $(CFLAGS) $(SOURCES) $(LDFLAGS) $(LIBS) $(shell pkg-config --libs libsodium) -o $@

$(PORTABLE): build/notices.inc
	@test "$$(uname -m)" = x86_64
	$(CC) $(CPPFLAGS) $(FLAGS) $(CFLAGS) -DPORTABLE $(SOURCES) $(LDFLAGS) $(LIBS) -l:libsodium.a -s -o $@

portable: $(PORTABLE)
	cd build && sha256sum $(notdir $(PORTABLE)) > $(notdir $(PORTABLE)).sha256

test: all
	python3 tests/test.py $(BIN)

install: all
	sed 's|@PREFIX@|$(PREFIX)|g' proofclick.service.in > build/proofclick.service
	install -Dm755 $(BIN) "$(DEST)/bin/proofclick"
	install -Dm644 build/proofclick.service "$(DEST)/$(UNIT)"
	install -Dm644 LICENSE "$(DEST)/$(LICENSES)/LICENSE"
	install -Dm644 $(XML) "$(DEST)/$(LICENSES)/ext-data-control-v1.xml"

uninstall:
	rm -f "$(DEST)/bin/proofclick" "$(DEST)/$(UNIT)" \
	  "$(DEST)/$(LICENSES)/LICENSE" "$(DEST)/$(LICENSES)/ext-data-control-v1.xml"

clean:
	rm -rf build
