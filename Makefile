CFLAGS ?= -O2 -Wall -Wextra
LDFLAGS ?=
LDFLAGS += -lm

PKG_CONFIG := $(shell command -v pkg-config 2>/dev/null)
ifeq ($(PKG_CONFIG),)
  FLUID_CFLAGS :=
  FLUID_LIBS :=
  CFLAGS += -DMAESTRO_NO_FLUIDSYNTH=1
else
  FLUID_CFLAGS := $(shell pkg-config --cflags fluidsynth 2>/dev/null)
  FLUID_LIBS := $(shell pkg-config --libs fluidsynth 2>/dev/null)
  ifeq ($(strip $(FLUID_CFLAGS)$(FLUID_LIBS)),)
    CFLAGS += -DMAESTRO_NO_FLUIDSYNTH=1
  endif
endif

all: maestro

maestro: maestro.c maestro_midi.c maestro_audio.c
	$(CC) $(CFLAGS) $(FLUID_CFLAGS) -o $@ $^ $(FLUID_LIBS) $(LDFLAGS)

clean:
	rm -f maestro
