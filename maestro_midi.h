#ifndef MAESTRO_MIDI_H
#define MAESTRO_MIDI_H

#include <stdint.h>
#include <stddef.h>

typedef enum {
  MIDI_EV_NOTE_ON = 1,
  MIDI_EV_NOTE_OFF = 2,
  MIDI_EV_PROG_CHANGE = 3,
  MIDI_EV_CTRL_CHANGE = 4
} midi_event_type_t;

typedef struct {
  uint32_t tick;
  uint8_t type;
  uint8_t channel;
  uint8_t data1;
  uint8_t data2;
  uint16_t track;
} midi_event_t;

typedef struct {
  midi_event_t *events;
  size_t count;
  uint16_t ppqn;
  uint16_t ntrks;
} midi_song_t;

int maestro_midi_load(const char *path, midi_song_t *out_song);
void maestro_midi_free(midi_song_t *song);

#endif
