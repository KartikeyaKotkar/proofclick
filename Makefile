PREFIX ?= $(HOME)/.local
CFLAGS ?= -O2 -g
PKGS = wayland-client libsodium libcanberra
FLAGS = -std=c11 -Wall -Wextra -Wpedantic -D_GNU_SOURCE -Ibuild $(shell pkg-config --cflags $(PKGS))
LIBS = $(shell pkg-config --libs $(PKGS))
XML = protocol/ext-data-control-v1.xml
SOURCES = src/main.c src/wayland.c src/text.c build/protocol.c
BIN = build/bin/proofclick
WAV = share/proofclick/snap.wav
UNIT = share/systemd/user/proofclick.service
LICENSES = share/licenses/proofclick
DEST = $(DESTDIR)$(PREFIX)

.PHONY: all clean install uninstall test
all: $(BIN) build/$(WAV)

build/client.h build/protocol.c: $(XML)
	@mkdir -p build
	wayland-scanner $(if $(filter %.c,$@),private-code,client-header) $< $@

$(BIN): $(SOURCES) src/text.h src/proofclick.h build/client.h
	@mkdir -p $(@D)
	$(CC) $(CPPFLAGS) $(FLAGS) $(CFLAGS) $(SOURCES) $(LDFLAGS) $(LIBS) -o $@

build/$(WAV): assets/snap.wav
	install -Dm644 $< "$@"

test: all
	python3 tests/test.py $(BIN)

install: all
	sed 's|@PREFIX@|$(PREFIX)|g' proofclick.service.in > build/proofclick.service
	install -Dm755 $(BIN) "$(DEST)/bin/proofclick"
	install -Dm644 assets/snap.wav "$(DEST)/$(WAV)"
	install -Dm644 build/proofclick.service "$(DEST)/$(UNIT)"
	install -Dm644 LICENSE "$(DEST)/$(LICENSES)/LICENSE"
	install -Dm644 $(XML) "$(DEST)/$(LICENSES)/ext-data-control-v1.xml"

uninstall:
	rm -f "$(DEST)/bin/proofclick" "$(DEST)/$(WAV)" "$(DEST)/$(UNIT)" \
	  "$(DEST)/$(LICENSES)/LICENSE" "$(DEST)/$(LICENSES)/ext-data-control-v1.xml"

clean:
	rm -rf build
