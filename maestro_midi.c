#include "maestro_midi.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char *dup_bytes_as_cstr(const uint8_t *p, uint32_t len) {
  if (!p || len == 0) return NULL;
  char *s = (char *)calloc((size_t)len + 1, 1);
  if (!s) return NULL;
  memcpy(s, p, len);
  return s;
}

static uint16_t read_u16_be(const uint8_t *p) {
  return (uint16_t)((p[0] << 8) | p[1]);
}

static uint32_t read_u32_be(const uint8_t *p) {
  return (uint32_t)((p[0] << 24) | (p[1] << 16) | (p[2] << 8) | p[3]);
}

static int read_vlq(const uint8_t *buf, size_t len, size_t *off, uint32_t *out) {
  uint32_t value = 0;
  size_t i = 0;
  while (*off < len && i < 4) {
    uint8_t b = buf[(*off)++];
    value = (value << 7) | (b & 0x7F);
    i++;
    if (!(b & 0x80)) {
      *out = value;
      return 0;
    }
  }
  return -1;
}

static int push_event(midi_song_t *song, const midi_event_t *ev) {
  midi_event_t *next = realloc(song->events, (song->count + 1) * sizeof(midi_event_t));
  if (!next) return -1;
  song->events = next;
  song->events[song->count++] = *ev;
  return 0;
}

static int push_marker(midi_song_t *song, uint32_t tick, const uint8_t *text, uint32_t len) {
  if (!song || !text || len == 0) return 0;
  midi_marker_t *next = (midi_marker_t *)realloc(song->markers, (song->marker_count + 1) * sizeof(midi_marker_t));
  if (!next) return -1;
  song->markers = next;

  char *s = dup_bytes_as_cstr(text, len);
  if (!s) return -1;
  next[song->marker_count].tick = tick;
  next[song->marker_count].text = s;
  song->marker_count++;
  return 0;
}

static int ensure_track_arrays(midi_song_t *song) {
  if (!song || song->ntrks == 0) return -1;
  if (!song->track_names) {
    song->track_names = (char **)calloc(song->ntrks, sizeof(char *));
    if (!song->track_names) return -1;
  }
  if (!song->track_instruments) {
    song->track_instruments = (char **)calloc(song->ntrks, sizeof(char *));
    if (!song->track_instruments) return -1;
  }
  if (!song->track_channels) {
    song->track_channels = (uint16_t *)calloc(song->ntrks, sizeof(uint16_t));
    if (!song->track_channels) return -1;
  }
  if (!song->track_first_program) {
    song->track_first_program = (uint8_t *)calloc(song->ntrks, sizeof(uint8_t));
    if (!song->track_first_program) return -1;
    for (uint16_t i = 0; i < song->ntrks; i++) song->track_first_program[i] = 255;
  }
  return 0;
}

static int set_first_string(char **slot, const uint8_t *text, uint32_t len) {
  if (!slot || *slot) return 0;
  char *s = dup_bytes_as_cstr(text, len);
  if (!s) return -1;
  *slot = s;
  return 0;
}

static int cmp_event_tick(const void *a, const void *b) {
  const midi_event_t *ea = (const midi_event_t *)a;
  const midi_event_t *eb = (const midi_event_t *)b;
  if (ea->tick < eb->tick) return -1;
  if (ea->tick > eb->tick) return 1;
  return (int)ea->track - (int)eb->track;
}

int maestro_midi_load(const char *path, midi_song_t *out_song) {
  memset(out_song, 0, sizeof(*out_song));
  out_song->ts_num = 4;
  out_song->ts_den = 4;

  FILE *fp = fopen(path, "rb");
  if (!fp) return -1;

  fseek(fp, 0, SEEK_END);
  long fsz = ftell(fp);
  fseek(fp, 0, SEEK_SET);
  if (fsz <= 0) { fclose(fp); return -1; }

  uint8_t *buf = malloc((size_t)fsz);
  if (!buf) { fclose(fp); return -1; }
  if (fread(buf, 1, (size_t)fsz, fp) != (size_t)fsz) {
    free(buf);
    fclose(fp);
    return -1;
  }
  fclose(fp);

  size_t off = 0;
  if (fsz < 14 || memcmp(buf, "MThd", 4) != 0) {
    free(buf);
    return -1;
  }
  uint32_t hdr_len = read_u32_be(buf + 4);
  if (hdr_len < 6) { free(buf); return -1; }

  uint16_t format = read_u16_be(buf + 8);
  uint16_t ntrks = read_u16_be(buf + 10);
  uint16_t division = read_u16_be(buf + 12);
  out_song->ppqn = division;
  out_song->ntrks = ntrks;

  if (ensure_track_arrays(out_song) != 0) { free(buf); return -1; }

  off = 8 + hdr_len;
  for (uint16_t t = 0; t < ntrks && off + 8 <= (size_t)fsz; t++) {
    if (memcmp(buf + off, "MTrk", 4) != 0) break;
    uint32_t trk_len = read_u32_be(buf + off + 4);
    off += 8;
    size_t trk_end = off + trk_len;
    uint32_t tick = 0;
    uint8_t running_status = 0;

    while (off < trk_end) {
      uint32_t delta = 0;
      if (read_vlq(buf, (size_t)fsz, &off, &delta) != 0) break;
      tick += delta;
      if (off >= trk_end) break;
      uint8_t status = buf[off++];

      if (status < 0x80) {
        if (!running_status) break;
        off--;
        status = running_status;
      } else {
        running_status = status;
      }

      if (status == 0xFF) {
        if (off >= trk_end) break;
        uint8_t meta_type = buf[off++];
        uint32_t meta_len = 0;
        if (read_vlq(buf, (size_t)fsz, &off, &meta_len) != 0) break;
        if (off + meta_len > trk_end) break;

        const uint8_t *meta = buf + off;
        if (meta_type == 0x58 && meta_len >= 4) {
          // Time Signature: nn dd cc bb, 其中 dd 是 2^dd
          uint8_t nn = meta[0];
          uint8_t dd_pow = meta[1];
          uint8_t den = (uint8_t)(1u << dd_pow);
          if (nn >= 1 && den >= 1) {
            out_song->ts_num = nn;
            out_song->ts_den = den;
          }
        } else if (meta_type == 0x03) {
          // Track Name
          if (ensure_track_arrays(out_song) != 0) { free(buf); return -1; }
          if (set_first_string(&out_song->track_names[t], meta, meta_len) != 0) { free(buf); return -1; }
        } else if (meta_type == 0x04) {
          // Instrument Name
          if (ensure_track_arrays(out_song) != 0) { free(buf); return -1; }
          if (set_first_string(&out_song->track_instruments[t], meta, meta_len) != 0) { free(buf); return -1; }
        } else if (meta_type == 0x06 || meta_type == 0x01) {
          // Marker / Text
          if (push_marker(out_song, tick, meta, meta_len) != 0) { free(buf); return -1; }
        }

        off += meta_len;
        continue;
      }

      if (status == 0xF0 || status == 0xF7) {
        uint32_t syx_len = 0;
        if (read_vlq(buf, (size_t)fsz, &off, &syx_len) != 0) break;
        off += syx_len;
        continue;
      }

      uint8_t type = status & 0xF0;
      uint8_t ch = status & 0x0F;
      uint8_t d1 = 0, d2 = 0;
      if (type == 0xC0 || type == 0xD0) {
        if (off >= trk_end) break;
        d1 = buf[off++];
      } else {
        if (off + 1 >= trk_end) break;
        d1 = buf[off++];
        d2 = buf[off++];
      }

      midi_event_t ev;
      memset(&ev, 0, sizeof(ev));
      ev.tick = tick;
      ev.channel = ch;
      ev.track = t;

      if (ensure_track_arrays(out_song) != 0) { free(buf); return -1; }
      out_song->track_channels[t] |= (uint16_t)(1u << ch);

      if (type == 0x90) {
        if (d2 == 0) {
          ev.type = MIDI_EV_NOTE_OFF;
          ev.data1 = d1;
          ev.data2 = 64;
        } else {
          ev.type = MIDI_EV_NOTE_ON;
          ev.data1 = d1;
          ev.data2 = d2;
        }
      } else if (type == 0x80) {
        ev.type = MIDI_EV_NOTE_OFF;
        ev.data1 = d1;
        ev.data2 = d2;
      } else if (type == 0xC0) {
        ev.type = MIDI_EV_PROG_CHANGE;
        ev.data1 = d1;
        if (out_song->track_first_program[t] == 255) out_song->track_first_program[t] = d1;
      } else if (type == 0xB0) {
        ev.type = MIDI_EV_CTRL_CHANGE;
        ev.data1 = d1;
        ev.data2 = d2;
      } else {
        continue;
      }

      if (push_event(out_song, &ev) != 0) {
        free(buf);
        return -1;
      }
    }

    off = trk_end;
  }

  free(buf);
  qsort(out_song->events, out_song->count, sizeof(midi_event_t), cmp_event_tick);
  return (format == 0 || format == 1) ? 0 : -1;
}

void maestro_midi_free(midi_song_t *song) {
  if (!song) return;
  free(song->events);
  song->events = NULL;
  song->count = 0;

  if (song->track_names) {
    for (uint16_t i = 0; i < song->ntrks; i++) free(song->track_names[i]);
    free(song->track_names);
    song->track_names = NULL;
  }

  if (song->track_instruments) {
    for (uint16_t i = 0; i < song->ntrks; i++) free(song->track_instruments[i]);
    free(song->track_instruments);
    song->track_instruments = NULL;
  }

  free(song->track_channels);
  song->track_channels = NULL;

  free(song->track_first_program);
  song->track_first_program = NULL;

  if (song->markers) {
    for (size_t i = 0; i < song->marker_count; i++) free((void *)song->markers[i].text);
    free(song->markers);
    song->markers = NULL;
    song->marker_count = 0;
  }
}

const char *maestro_midi_track_name(const midi_song_t *song, uint16_t trk) {
  if (!song || trk >= song->ntrks) return NULL;
  if (song->track_names && song->track_names[trk] && song->track_names[trk][0]) return song->track_names[trk];
  return NULL;
}

const char *maestro_midi_track_instrument(const midi_song_t *song, uint16_t trk) {
  if (!song || trk >= song->ntrks) return NULL;
  if (song->track_instruments && song->track_instruments[trk] && song->track_instruments[trk][0]) return song->track_instruments[trk];
  return NULL;
}

int maestro_midi_find_marker_tick(const midi_song_t *song, const char *needle, uint32_t *out_tick) {
  if (!song || !needle || !out_tick) return -1;
  for (size_t i = 0; i < song->marker_count; i++) {
    const char *t = song->markers[i].text;
    if (t && strstr(t, needle)) {
      *out_tick = song->markers[i].tick;
      return 0;
    }
  }
  return -1;
}

static void print_channels(uint16_t mask) {
  int first = 1;
  putchar('[');
  for (int ch = 0; ch < 16; ch++) {
    if (mask & (uint16_t)(1u << ch)) {
      if (!first) printf(",");
      first = 0;
      printf("%d", ch);
    }
  }
  putchar(']');
}

void maestro_midi_debug_dump(const midi_song_t *song) {
  if (!song) return;
  printf("MIDI dump: PPQN=%u TimeSig=%u/%u Tracks=%u Events=%zu Markers=%zu\n",
         song->ppqn, song->ts_num, song->ts_den, song->ntrks, song->count, song->marker_count);
  for (uint16_t t = 0; t < song->ntrks; t++) {
    const char *name = maestro_midi_track_name(song, t);
    const char *inst = maestro_midi_track_instrument(song, t);
    uint16_t ch = song->track_channels ? song->track_channels[t] : 0;
    uint8_t prog = song->track_first_program ? song->track_first_program[t] : 255;
    printf("  T%u  name=%s  inst=%s  channels=", t, name ? name : "-", inst ? inst : "-");
    print_channels(ch);
    if (prog != 255) printf("  first_program=%u", prog);
    printf("\n");
  }
  for (size_t i = 0; i < song->marker_count; i++) {
    printf("  Marker@%u: %s\n", song->markers[i].tick, song->markers[i].text ? song->markers[i].text : "");
  }
}
