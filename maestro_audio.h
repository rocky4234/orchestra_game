#ifndef MAESTRO_AUDIO_H
#define MAESTRO_AUDIO_H

#include <stdint.h>

typedef struct maestro_audio maestro_audio_t;

// 返回 0 表示成功
int maestro_audio_init(maestro_audio_t **out_audio);
void maestro_audio_shutdown(maestro_audio_t *a);

// 返回 0 表示成功
int maestro_audio_load_soundfont(maestro_audio_t *a, const char *sf2_path);

void maestro_audio_noteon(maestro_audio_t *a, int ch, int key, int vel);
void maestro_audio_noteoff(maestro_audio_t *a, int ch, int key);
void maestro_audio_program_change(maestro_audio_t *a, int ch, int program);
void maestro_audio_cc(maestro_audio_t *a, int ch, int ctrl, int val);

void maestro_audio_all_notes_off(maestro_audio_t *a, int ch);

// Miss 的提示音（不和谐/刺耳一点即可）
void maestro_audio_play_miss(maestro_audio_t *a);

#endif

