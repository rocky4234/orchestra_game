#include "maestro_audio.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#if !defined(MAESTRO_NO_FLUIDSYNTH)
#include <fluidsynth.h>
#endif

struct maestro_audio {
#if !defined(MAESTRO_NO_FLUIDSYNTH)
  fluid_settings_t *settings;
  fluid_synth_t *synth;
  fluid_audio_driver_t *adriver;
#else
  int dummy;
#endif
  unsigned seeded;
};

static void seed_once(maestro_audio_t *a) {
  if (a->seeded) return;
  a->seeded = 1;
  srand((unsigned)time(NULL));
}

int maestro_audio_init(maestro_audio_t **out_audio) {
  if (!out_audio) return -1;
  *out_audio = NULL;

  maestro_audio_t *a = (maestro_audio_t *)calloc(1, sizeof(*a));
  if (!a) return -1;

#if !defined(MAESTRO_NO_FLUIDSYNTH)
  a->settings = new_fluid_settings();
  if (!a->settings) { free(a); return -1; }

  fluid_settings_setnum(a->settings, "synth.gain", 0.4);
  fluid_settings_setint(a->settings, "synth.polyphony", 128);
  // WSL2/容器里通常没有 ALSA 设备；用 pulseaudio 更稳（若用户环境不同，可自行改）
  fluid_settings_setstr(a->settings, "audio.driver", "pulseaudio");
  fluid_settings_setnum(a->settings, "synth.sample-rate", 48000.0);

  a->synth = new_fluid_synth(a->settings);
  if (!a->synth) { maestro_audio_shutdown(a); return -1; }

  a->adriver = new_fluid_audio_driver(a->settings, a->synth);
  if (!a->adriver) { maestro_audio_shutdown(a); return -1; }
#endif

  *out_audio = a;
  return 0;
}

void maestro_audio_shutdown(maestro_audio_t *a) {
  if (!a) return;
#if !defined(MAESTRO_NO_FLUIDSYNTH)
  if (a->adriver) delete_fluid_audio_driver(a->adriver);
  if (a->synth) delete_fluid_synth(a->synth);
  if (a->settings) delete_fluid_settings(a->settings);
#endif
  free(a);
}

int maestro_audio_load_soundfont(maestro_audio_t *a, const char *sf2_path) {
  if (!a || !sf2_path) return -1;
#if !defined(MAESTRO_NO_FLUIDSYNTH)
  return (fluid_synth_sfload(a->synth, sf2_path, 1) == FLUID_FAILED) ? -1 : 0;
#else
  (void)sf2_path;
  fprintf(stderr, "[maestro] MAESTRO_NO_FLUIDSYNTH=1: soundfont ignored\n");
  return 0;
#endif
}

void maestro_audio_noteon(maestro_audio_t *a, int ch, int key, int vel) {
  if (!a) return;
#if !defined(MAESTRO_NO_FLUIDSYNTH)
  fluid_synth_noteon(a->synth, ch, key, vel);
#else
  (void)ch; (void)key; (void)vel;
#endif
}

void maestro_audio_noteoff(maestro_audio_t *a, int ch, int key) {
  if (!a) return;
#if !defined(MAESTRO_NO_FLUIDSYNTH)
  fluid_synth_noteoff(a->synth, ch, key);
#else
  (void)ch; (void)key;
#endif
}

void maestro_audio_program_change(maestro_audio_t *a, int ch, int program) {
  if (!a) return;
#if !defined(MAESTRO_NO_FLUIDSYNTH)
  fluid_synth_program_change(a->synth, ch, program);
#else
  (void)ch; (void)program;
#endif
}

void maestro_audio_cc(maestro_audio_t *a, int ch, int ctrl, int val) {
  if (!a) return;
#if !defined(MAESTRO_NO_FLUIDSYNTH)
  fluid_synth_cc(a->synth, ch, ctrl, val);
#else
  (void)ch; (void)ctrl; (void)val;
#endif
}

void maestro_audio_all_notes_off(maestro_audio_t *a, int ch) {
  if (!a) return;
#if !defined(MAESTRO_NO_FLUIDSYNTH)
  fluid_synth_all_notes_off(a->synth, ch);
#else
  (void)ch;
#endif
}

void maestro_audio_play_miss(maestro_audio_t *a) {
  if (!a) return;
  seed_once(a);
#if !defined(MAESTRO_NO_FLUIDSYNTH)
  // 用两个半音冲突的短音做“刺耳提示”
  int ch = 9; // 常见打击乐通道，不影响主旋律（但各 soundfont 可能不同）
  int base = 60 + (rand() % 12);
  maestro_audio_noteon(a, ch, base, 110);
  maestro_audio_noteon(a, ch, base + 1, 110);
  // 立即松开，由主循环继续；这里简单做快速 noteoff
  maestro_audio_noteoff(a, ch, base);
  maestro_audio_noteoff(a, ch, base + 1);
#else
  fprintf(stderr, "\n[maestro] MISS!\n");
#endif
}

