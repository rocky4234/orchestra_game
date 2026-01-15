CFLAGS ?= -O2 -Wall -Wextra
LDFLAGS ?=

FLUID_CFLAGS := $(shell pkg-config --cflags fluidsynth)
FLUID_LIBS := $(shell pkg-config --libs fluidsynth)

all: maestro

maestro: maestro.c maestro_midi.c
	$(CC) $(CFLAGS) $(FLUID_CFLAGS) -o $@ $^ $(FLUID_LIBS) $(LDFLAGS)

clean:
	rm -f maestro
