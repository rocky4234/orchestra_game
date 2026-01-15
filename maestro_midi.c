#include "maestro_midi.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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

static int cmp_event_tick(const void *a, const void *b) {
  const midi_event_t *ea = (const midi_event_t *)a;
  const midi_event_t *eb = (const midi_event_t *)b;
  if (ea->tick < eb->tick) return -1;
  if (ea->tick > eb->tick) return 1;
  return (int)ea->track - (int)eb->track;
}

int maestro_midi_load(const char *path, midi_song_t *out_song) {
  memset(out_song, 0, sizeof(*out_song));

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
        off += meta_len;
        (void)meta_type;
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
}
