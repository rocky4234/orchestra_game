#include "maestro_midi.h"
#include "maestro_config.h"
#include "maestro_audio.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <termios.h>
#include <unistd.h>
#include <sys/time.h>
#include <sys/select.h>
#include <signal.h>

static struct termios g_oldt;
static volatile int g_running = 1;

typedef struct {
  double bpm;
  double last_real_tap_ms;
  double beat_anchor_ms;
  double intervals[MAESTRO_TAP_WINDOW];
  int count;
  int idx;
} tap_state_t;

static double now_ms() {
  struct timeval tv;
  gettimeofday(&tv, NULL);
  return tv.tv_sec * 1000.0 + tv.tv_usec / 1000.0;
}

static void clamp_bpm(tap_state_t *ts) {
  if (ts->bpm < MAESTRO_BPM_MIN) ts->bpm = MAESTRO_BPM_MIN;
  if (ts->bpm > MAESTRO_BPM_MAX) ts->bpm = MAESTRO_BPM_MAX;
}

static void update_bpm_from_tap(tap_state_t *ts, double now) {
  if (ts->last_real_tap_ms > 0) {
    double interval = now - ts->last_real_tap_ms;
    if (interval > 50 && interval < 2000) {
      ts->intervals[ts->idx] = interval;
      ts->idx = (ts->idx + 1) % MAESTRO_TAP_WINDOW;
      if (ts->count < MAESTRO_TAP_WINDOW) ts->count++;

      double sum = 0.0;
      for (int i = 0; i < ts->count; i++) sum += ts->intervals[i];
      double avg = sum / ts->count;
      ts->bpm = 60000.0 / avg;
      clamp_bpm(ts);
    }
  }
  ts->last_real_tap_ms = now;
}

static int stdin_has_data() {
  fd_set set;
  struct timeval tv;
  FD_ZERO(&set);
  FD_SET(STDIN_FILENO, &set);
  tv.tv_sec = 0;
  tv.tv_usec = 0;
  return select(STDIN_FILENO + 1, &set, NULL, NULL, &tv) > 0;
}

static void restore_terminal() {
  tcsetattr(STDIN_FILENO, TCSANOW, &g_oldt);
}

static void handle_sigint(int signo) {
  (void)signo;
  g_running = 0;
}

static void apply_event(maestro_audio_t *audio, const midi_event_t *ev, double vel_scale) {
  switch (ev->type) {
    case MIDI_EV_NOTE_ON: {
      if (vel_scale < 0.1) vel_scale = 0.1;
      if (vel_scale > 2.0) vel_scale = 2.0;
      int vel = (int)lround(ev->data2 * vel_scale);
      if (vel > 127) vel = 127;
      if (vel < 1) vel = 1;
      maestro_audio_noteon(audio, ev->channel, ev->data1, vel);
      break;
    }
    case MIDI_EV_NOTE_OFF:
      maestro_audio_noteoff(audio, ev->channel, ev->data1);
      break;
    case MIDI_EV_PROG_CHANGE:
      maestro_audio_program_change(audio, ev->channel, ev->data1);
      break;
    case MIDI_EV_CTRL_CHANGE:
      maestro_audio_cc(audio, ev->channel, ev->data1, ev->data2);
      break;
    default:
      break;
  }
}

static const char *judge_tap(tap_state_t *ts, double now, double *err_ms) {
  if (ts->bpm <= 0.0) {
    ts->beat_anchor_ms = now;
    if (err_ms) *err_ms = 0.0;
    return "Init";
  }
  double beat_ms = 60000.0 / ts->bpm;
  if (ts->beat_anchor_ms <= 0.0) ts->beat_anchor_ms = now;
  double elapsed = now - ts->beat_anchor_ms;
  double beats = elapsed / beat_ms;
  double nearest = floor(beats + 0.5);
  double target = ts->beat_anchor_ms + nearest * beat_ms;
  double err = now - target;
  if (err_ms) *err_ms = err;

  double abs_err = fabs(err);
  if (abs_err <= MAESTRO_PERFECT_MS) return "Perfect";
  if (abs_err <= MAESTRO_GREAT_MS) return "Great";

  // 误差过大时重置节拍基准
  ts->beat_anchor_ms = now;
  return "Miss";
}

static int update_bar(int bar, const char *judge) {
  if (strcmp(judge, "Perfect") == 0) bar += MAESTRO_BAR_GAIN_PERF;
  else if (strcmp(judge, "Great") == 0) bar += MAESTRO_BAR_GAIN_GREAT;
  else if (strcmp(judge, "Miss") == 0) bar -= MAESTRO_BAR_LOSS_MISS;
  if (bar < 0) bar = 0;
  if (bar > MAESTRO_BAR_MAX) bar = MAESTRO_BAR_MAX;
  return bar;
}

static void render_bar(int bar, char *out, size_t out_sz) {
  int total = 10;
  int filled = (bar * total) / MAESTRO_BAR_MAX;
  if (filled < 0) filled = 0;
  if (filled > total) filled = total;
  size_t idx = 0;
  out[idx++] = '[';
  for (int i = 0; i < total; i++) out[idx++] = (i < filled) ? '#' : '-';
  out[idx++] = ']';
  out[idx] = '\0';
  (void)out_sz;
}

static void toggle_track(uint8_t *track_enabled,
                         uint16_t *track_channels,
                         uint16_t ntrks,
                         uint16_t track,
                         const char *name,
                         maestro_audio_t *audio) {
  if (track >= ntrks) return;
  if (!track_channels) return;
  track_enabled[track] = !track_enabled[track];
  if (!track_enabled[track]) {
    for (int ch = 0; ch < 16; ch++) {
      if (track_channels[track] & (uint16_t)(1u << ch)) {
        maestro_audio_all_notes_off(audio, ch);
      }
    }
  }
  printf("\n%s (track %u) %s\n", name, track, track_enabled[track] ? "ON" : "OFF");
}

static int handle_instrument_key(char c,
                                 uint8_t *track_enabled,
                                 uint16_t *track_channels,
                                 uint16_t ntrks,
                                 maestro_audio_t *audio) {
  for (int i = 0; i < MAESTRO_MAX_INSTRUMENTS; i++) {
    if (MAESTRO_INSTRUMENTS[i].key == c) {
      toggle_track(track_enabled,
                   track_channels,
                   ntrks,
                   MAESTRO_INSTRUMENTS[i].track,
                   MAESTRO_INSTRUMENTS[i].name,
                   audio);
      return 1;
    }
  }
  return 0;
}

static void render_instruments(uint8_t *track_enabled,
                               uint16_t ntrks,
                               char *out,
                               size_t out_sz) {
  size_t used = 0;
  for (int i = 0; i < MAESTRO_MAX_INSTRUMENTS; i++) {
    uint16_t tr = MAESTRO_INSTRUMENTS[i].track;
    const char *name = MAESTRO_INSTRUMENTS[i].name;
    const char *state = (tr < ntrks && track_enabled[tr]) ? "ON" : "OFF";
    int n = snprintf(out + used, out_sz - used, "%s:%s ", name, state);
    if (n < 0 || (size_t)n >= out_sz - used) break;
    used += (size_t)n;
  }
}

static void print_tracks(const midi_song_t *song, const uint8_t *track_enabled) {
  if (!song) return;
  printf("\n== Tracks ==\n");
  for (uint16_t t = 0; t < song->ntrks; t++) {
    const char *name = maestro_midi_track_name(song, t);
    const char *inst = maestro_midi_track_instrument(song, t);
    uint16_t ch = song->track_channels ? song->track_channels[t] : 0;
    uint8_t prog = song->track_first_program ? song->track_first_program[t] : 255;
    printf("T%u  %s  name=%s  inst=%s  channels=0x%04x",
           t,
           (track_enabled && track_enabled[t]) ? "ON " : "OFF",
           name ? name : "-",
           inst ? inst : "-",
           ch);
    if (prog != 255) printf("  first_program=%u", prog);
    printf("\n");
  }
  if (song->marker_count) {
    printf("== Markers ==\n");
    for (size_t i = 0; i < song->marker_count; i++) {
      printf("@%u  %s\n", song->markers[i].tick, song->markers[i].text ? song->markers[i].text : "");
    }
  }
  printf("\n");
}

int main(int argc, char **argv) {
  signal(SIGINT, handle_sigint);

  struct termios newt;
  tcgetattr(STDIN_FILENO, &g_oldt);
  newt = g_oldt;
  newt.c_lflag &= ~(ICANON | ECHO);
  tcsetattr(STDIN_FILENO, TCSANOW, &newt);
  atexit(restore_terminal);

  midi_song_t song;
  if (maestro_midi_load(MAESTRO_MIDI_PATH, &song) != 0) {
    fprintf(stderr, "Failed to load MIDI: %s\n", MAESTRO_MIDI_PATH);
    return 1;
  }

  if (argc >= 2 && strcmp(argv[1], "--list-tracks") == 0) {
    maestro_midi_debug_dump(&song);
    maestro_midi_free(&song);
    return 0;
  }

  maestro_audio_t *audio = NULL;
  if (maestro_audio_init(&audio) != 0) {
    fprintf(stderr, "Failed to init audio backend\n");
    return 1;
  }
  if (maestro_audio_load_soundfont(audio, MAESTRO_SF2_PATH) != 0) {
    fprintf(stderr, "Failed to load SF2 (or ignored in NO_FLUID mode): %s\n", MAESTRO_SF2_PATH);
    return 1;
  }

  uint8_t *track_enabled = calloc(song.ntrks ? song.ntrks : 1, sizeof(uint8_t));
  for (uint16_t i = 0; i < song.ntrks; i++) track_enabled[i] = 1;
  uint16_t *track_channels = song.track_channels;

  tap_state_t tap = { .bpm = 80.0 };
  size_t next_ev = 0;
  uint32_t last_tick = song.count ? song.events[song.count - 1].tick : 0;
  double last_ms = now_ms();
  double tick_acc = 0.0;
  double last_print = 0.0;
  int bar = 0;
  double crescendo_until_ms = 0.0;
  const char *last_judge = "Init";
  char bar_buf[16];

  printf("Maestro (Practice Prototype)\n");
  printf("MIDI: %s  PPQN:%u  TimeSig:%u/%u  Tracks:%u\n",
         MAESTRO_MIDI_PATH, song.ppqn, song.ts_num, song.ts_den, song.ntrks);
  printf("SPACE: tap BPM  l: list tracks  q: quit\n");
  printf("Instrument keys:\n");
  for (int i = 0; i < MAESTRO_MAX_INSTRUMENTS; i++) {
    printf("  %c -> %s (track %u)\n",
           MAESTRO_INSTRUMENTS[i].key,
           MAESTRO_INSTRUMENTS[i].name,
           MAESTRO_INSTRUMENTS[i].track);
  }

  while (g_running) {
    double t = now_ms();
    double delta = t - last_ms;
    last_ms = t;

    double tick_ms = 60000.0 / (tap.bpm * song.ppqn);
    tick_acc += delta / tick_ms;
    uint32_t tick_now = (uint32_t)tick_acc;
    double vel_scale = (t <= crescendo_until_ms) ? 1.4 : 1.0;

    while (next_ev < song.count && song.events[next_ev].tick <= tick_now) {
      const midi_event_t *ev = &song.events[next_ev];
      if (track_enabled[ev->track]) {
        apply_event(audio, ev, vel_scale);
      }
      next_ev++;
    }

    if (stdin_has_data()) {
      char c = (char)getchar();
      if (c == MAESTRO_KEY_TAP) {
        double before = tap.bpm;
        double err_ms = 0.0;
        last_judge = judge_tap(&tap, t, &err_ms);
        update_bpm_from_tap(&tap, t);
        bar = update_bar(bar, last_judge);
        if (strcmp(last_judge, "Miss") == 0) {
          maestro_audio_play_miss(audio);
        }
        if (bar >= MAESTRO_BAR_MAX) {
          // 触发华彩：下一段时间提升力度
          crescendo_until_ms = t + MAESTRO_CRESCENDO_MS;
          bar = 0;
          printf("\n[CRESCENDO]\n");
        }
        if (tap.bpm > before) printf("\rBPM: %.1f [%s]   ", tap.bpm, last_judge);
        else printf("\rBPM: %.1f [%s] ", tap.bpm, last_judge);
        fflush(stdout);
      } else if (handle_instrument_key(c, track_enabled, track_channels, song.ntrks, audio)) {
        // handled
      } else if (c == MAESTRO_KEY_LIST_TRACKS) {
        print_tracks(&song, track_enabled);
      } else if (c == MAESTRO_KEY_QUIT) {
        g_running = 0;
      }
    }

    if (t - last_print >= MAESTRO_PRINT_INTERVAL_MS) {
      last_print = t;
      render_bar(bar, bar_buf, sizeof(bar_buf));
      char inst_buf[256];
      render_instruments(track_enabled, song.ntrks, inst_buf, sizeof(inst_buf));
      printf("\rBPM: %.1f  Tick: %u/%u  Bar:%s  %s",
             tap.bpm, (tick_now > last_tick ? last_tick : tick_now), last_tick,
             bar_buf, inst_buf);
      fflush(stdout);
    }

    if (song.count && next_ev >= song.count && tick_now >= last_tick + song.ppqn) {
      g_running = 0;
    }

    usleep(1000);
  }

  printf("\nExiting...\n");
  free(track_enabled);
  maestro_midi_free(&song);
  maestro_audio_shutdown(audio);
  return 0;
}
