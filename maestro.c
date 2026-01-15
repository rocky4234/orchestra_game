#include "maestro_midi.h"
#include "maestro_config.h"
#include "maestro_audio.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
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

static void apply_event(maestro_audio_t *audio, const midi_event_t *ev) {
  switch (ev->type) {
    case MIDI_EV_NOTE_ON:
      maestro_audio_noteon(audio, ev->channel, ev->data1, ev->data2);
      break;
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

static void toggle_track(uint8_t *track_enabled,
                         uint16_t *track_channels,
                         uint16_t ntrks,
                         uint16_t track,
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
  printf("\nTrack %u %s\n", track, track_enabled[track] ? "ON" : "OFF");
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
  uint16_t selected_track = 0;

  printf("Maestro (A-side Practice Player)\n");
  printf("MIDI: %s  PPQN:%u  TimeSig:%u/%u  Tracks:%u\n",
         MAESTRO_MIDI_PATH, song.ppqn, song.ts_num, song.ts_den, song.ntrks);
  printf("SPACE: tap BPM   [ / ]: select track   t: toggle selected   l: list tracks   q: quit\n");
  print_tracks(&song, track_enabled);

  while (g_running) {
    double t = now_ms();
    double delta = t - last_ms;
    last_ms = t;

    double tick_ms = 60000.0 / (tap.bpm * song.ppqn);
    tick_acc += delta / tick_ms;
    uint32_t tick_now = (uint32_t)tick_acc;

    while (next_ev < song.count && song.events[next_ev].tick <= tick_now) {
      const midi_event_t *ev = &song.events[next_ev];
      if (track_enabled[ev->track]) {
        apply_event(audio, ev);
      }
      next_ev++;
    }

    if (stdin_has_data()) {
      char c = (char)getchar();
      if (c == MAESTRO_KEY_TAP) {
        update_bpm_from_tap(&tap, t);
        printf("\rBPM: %.1f  Sel:T%u    ", tap.bpm, selected_track);
        fflush(stdout);
      } else if (c == MAESTRO_KEY_PREV_TRACK) {
        if (song.ntrks) selected_track = (uint16_t)((selected_track + song.ntrks - 1) % song.ntrks);
        printf("\nSelected track: T%u\n", selected_track);
      } else if (c == MAESTRO_KEY_NEXT_TRACK) {
        if (song.ntrks) selected_track = (uint16_t)((selected_track + 1) % song.ntrks);
        printf("\nSelected track: T%u\n", selected_track);
      } else if (c == MAESTRO_KEY_TOGGLE_SELECTED) {
        toggle_track(track_enabled, track_channels, song.ntrks, selected_track, audio);
      } else if (c == MAESTRO_KEY_LIST_TRACKS) {
        print_tracks(&song, track_enabled);
      } else if (c == MAESTRO_KEY_QUIT) {
        g_running = 0;
      }
    }

    if (t - last_print >= MAESTRO_PRINT_INTERVAL_MS) {
      last_print = t;
      printf("\rBPM: %.1f  Tick:%u/%u  Sel:T%u    ",
             tap.bpm,
             (tick_now > last_tick ? last_tick : tick_now),
             last_tick,
             selected_track);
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
