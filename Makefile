CFLAGS ?= -O2 -g
PKGS = wayland-client libsodium libcanberra
FLAGS = -std=c11 -Wall -Wextra -Wpedantic -D_GNU_SOURCE -Ibuild $(shell pkg-config --cflags $(PKGS))
LIBS = $(shell pkg-config --libs $(PKGS))
XML = protocol/ext-data-control-v1.xml
SOURCES = src/main.c src/wayland.c src/text.c build/protocol.c
BIN = build/bin/proofclick
WAV = share/proofclick/snap.wav

.PHONY: all clean
all: $(BIN) build/$(WAV)

build/client.h build/protocol.c: $(XML)
	@mkdir -p build
	wayland-scanner $(if $(filter %.c,$@),private-code,client-header) $< $@

$(BIN): $(SOURCES) src/text.h src/proofclick.h build/client.h
	@mkdir -p $(@D)
	$(CC) $(CPPFLAGS) $(FLAGS) $(CFLAGS) $(SOURCES) $(LDFLAGS) $(LIBS) -o $@

build/$(WAV): assets/snap.wav
	install -Dm644 $< "$@"

clean:
	rm -rf build
