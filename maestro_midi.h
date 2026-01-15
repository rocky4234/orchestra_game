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
  uint32_t tick;
  const char *text; // 由 midi_song_t 管理生命周期
} midi_marker_t;

typedef struct {
  midi_event_t *events;
  size_t count;
  uint16_t ppqn;
  uint16_t ntrks;

  // meta 信息（用于拍点/小节与华彩段标记）
  uint8_t ts_num;   // 拍号分子，默认 4
  uint8_t ts_den;   // 拍号分母，实际值（4/8/16...），默认 4

  // track 名称（可选）
  char **track_names; // ntrks 个元素；可能为 NULL
  char **track_instruments; // meta 0x04 Instrument Name（可选）

  // 每轨使用到的 MIDI 通道位图（bit0..bit15）
  uint16_t *track_channels; // ntrks 个元素；可能为 NULL

  // 每轨“首个 program change”（若存在），否则为 255
  uint8_t *track_first_program; // ntrks 个元素；可能为 NULL

  // Marker/Text（可选，用于 CADENZA_START / CADENZA_END 等）
  midi_marker_t *markers;
  size_t marker_count;
} midi_song_t;

int maestro_midi_load(const char *path, midi_song_t *out_song);
void maestro_midi_free(midi_song_t *song);

// 便捷接口（用于联调/打印）
const char *maestro_midi_track_name(const midi_song_t *song, uint16_t trk);
const char *maestro_midi_track_instrument(const midi_song_t *song, uint16_t trk);
int maestro_midi_find_marker_tick(const midi_song_t *song, const char *needle, uint32_t *out_tick);
void maestro_midi_debug_dump(const midi_song_t *song);

#endif
