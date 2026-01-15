#include "maestro_midi.h"
#include "maestro_config.h"

#include <fluidsynth.h>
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
  double last_tap_ms;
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
  if (ts->last_tap_ms > 0) {
    double interval = now - ts->last_tap_ms;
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
  ts->last_tap_ms = now;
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

static void apply_event(fluid_synth_t *synth, const midi_event_t *ev) {
  switch (ev->type) {
    case MIDI_EV_NOTE_ON:
      fluid_synth_noteon(synth, ev->channel, ev->data1, ev->data2);
      break;
    case MIDI_EV_NOTE_OFF:
      fluid_synth_noteoff(synth, ev->channel, ev->data1);
      break;
    case MIDI_EV_PROG_CHANGE:
      fluid_synth_program_change(synth, ev->channel, ev->data1);
      break;
    case MIDI_EV_CTRL_CHANGE:
      fluid_synth_cc(synth, ev->channel, ev->data1, ev->data2);
      break;
    default:
      break;
  }
}

static void toggle_track(uint8_t *track_enabled,
                         uint16_t *track_channels,
                         uint16_t ntrks,
                         uint16_t track,
                         fluid_synth_t *synth) {
  if (track >= ntrks) return;
  track_enabled[track] = !track_enabled[track];
  if (!track_enabled[track]) {
    for (int ch = 0; ch < 16; ch++) {
      if (track_channels[track] & (1u << ch)) {
        fluid_synth_all_notes_off(synth, ch);
      }
    }
  }
  printf("\nTrack %u %s\n", track, track_enabled[track] ? "ON" : "OFF");
}

int main() {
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

  fluid_settings_t *settings = new_fluid_settings();
  fluid_settings_setnum(settings, "synth.gain", 0.4);
  fluid_settings_setint(settings, "synth.polyphony", 128);
  // WSL2 下推荐使用 PulseAudio，避免 ALSA 无设备导致启动失败
  fluid_settings_setstr(settings, "audio.driver", "pulseaudio");
  // 与 Windows/HDMI 常见采样率对齐，减少重采样失真
  fluid_settings_setnum(settings, "synth.sample-rate", 48000.0);
  fluid_synth_t *synth = new_fluid_synth(settings);
  if (!synth) {
    fprintf(stderr, "Failed to init FluidSynth\n");
    return 1;
  }
  if (fluid_synth_sfload(synth, MAESTRO_SF2_PATH, 1) == FLUID_FAILED) {
    fprintf(stderr, "Failed to load SF2: %s\n", MAESTRO_SF2_PATH);
    return 1;
  }
  fluid_audio_driver_t *adriver = new_fluid_audio_driver(settings, synth);
  if (!adriver) {
    fprintf(stderr, "Failed to init FluidSynth audio driver\n");
    return 1;
  }

  uint8_t *track_enabled = calloc(song.ntrks ? song.ntrks : 1, sizeof(uint8_t));
  uint16_t *track_channels = calloc(song.ntrks ? song.ntrks : 1, sizeof(uint16_t));
  for (uint16_t i = 0; i < song.ntrks; i++) track_enabled[i] = 1;
  for (size_t i = 0; i < song.count; i++) {
    track_channels[song.events[i].track] |= (uint16_t)(1u << song.events[i].channel);
  }

  tap_state_t tap = { .bpm = 80.0 };
  size_t next_ev = 0;
  uint32_t last_tick = song.count ? song.events[song.count - 1].tick : 0;
  double last_ms = now_ms();
  double tick_acc = 0.0;
  double last_print = 0.0;

  printf("Maestro (Practice Prototype)\n");
  printf("SPACE: tap BPM  1-4: toggle tracks 0-3  q: quit\n");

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
        apply_event(synth, ev);
      }
      next_ev++;
    }

    if (stdin_has_data()) {
      char c = (char)getchar();
      if (c == MAESTRO_KEY_TAP) {
        double before = tap.bpm;
        update_bpm_from_tap(&tap, t);
        if (tap.bpm > before) printf("\rBPM: %.1f [Great]   ", tap.bpm);
        else printf("\rBPM: %.1f [Perfect] ", tap.bpm);
        fflush(stdout);
      } else if (c == MAESTRO_KEY_TOGGLE_TRACK0) {
        toggle_track(track_enabled, track_channels, song.ntrks, 0, synth);
      } else if (c == MAESTRO_KEY_TOGGLE_TRACK1) {
        toggle_track(track_enabled, track_channels, song.ntrks, 1, synth);
      } else if (c == MAESTRO_KEY_TOGGLE_TRACK2) {
        toggle_track(track_enabled, track_channels, song.ntrks, 2, synth);
      } else if (c == MAESTRO_KEY_TOGGLE_TRACK3) {
        toggle_track(track_enabled, track_channels, song.ntrks, 3, synth);
      } else if (c == MAESTRO_KEY_QUIT) {
        g_running = 0;
      }
    }

    if (t - last_print >= MAESTRO_PRINT_INTERVAL_MS) {
      last_print = t;
      printf("\rBPM: %.1f  Tick: %u/%u  T0:%s T1:%s T2:%s T3:%s",
             tap.bpm, (tick_now > last_tick ? last_tick : tick_now), last_tick,
             (song.ntrks > 0 && track_enabled[0]) ? "ON " : "OFF",
             (song.ntrks > 1 && track_enabled[1]) ? "ON " : "OFF",
             (song.ntrks > 2 && track_enabled[2]) ? "ON " : "OFF",
             (song.ntrks > 3 && track_enabled[3]) ? "ON " : "OFF");
      fflush(stdout);
    }

    if (song.count && next_ev >= song.count && tick_now >= last_tick + song.ppqn) {
      g_running = 0;
    }

    usleep(1000);
  }

  printf("\nExiting...\n");
  free(track_enabled);
  free(track_channels);
  maestro_midi_free(&song);
  delete_fluid_audio_driver(adriver);
  delete_fluid_synth(synth);
  delete_fluid_settings(settings);
  return 0;
}
