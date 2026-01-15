#ifndef MAESTRO_CONFIG_H
#define MAESTRO_CONFIG_H

#include <stdint.h>

// MIDI 与 SoundFont 路径
#define MAESTRO_MIDI_PATH   "assets/demo.mid"
#define MAESTRO_SF2_PATH    "/usr/share/sounds/sf2/FluidR3_GM.sf2"

// 键位映射
#define MAESTRO_KEY_TAP     ' '
#define MAESTRO_KEY_QUIT    'q'
#define MAESTRO_KEY_LIST_TRACKS 'l'

// 多乐器映射（最多 14 个）
// 说明：track 需要与 MIDI 轨道索引一致；key 为切换键位
#define MAESTRO_MAX_INSTRUMENTS 14
typedef struct {
  const char *name;
  char key;
  uint16_t track;
} maestro_instrument_t;

static const maestro_instrument_t MAESTRO_INSTRUMENTS[MAESTRO_MAX_INSTRUMENTS] = {
  { "Violin1", '1', 0 },
  { "Violin2", '2', 1 },
  { "Viola",   '3', 2 },
  { "Cello",   '4', 3 },
  { "Bass",    '5', 4 },
  { "Flute",   '6', 5 },
  { "Oboe",    '7', 6 },
  { "Clarinet",'8', 7 },
  { "Bassoon", '9', 8 },
  { "Horn",    '0', 9 },
  { "Trumpet", 't', 10 },
  { "Trombone",'y', 11 },
  { "Tuba",    'u', 12 },
  { "Timpani", 'i', 13 },
};

// BPM 估计参数
#define MAESTRO_TAP_WINDOW 4
#define MAESTRO_BPM_MIN    40.0
#define MAESTRO_BPM_MAX    220.0

// 终端节奏反馈
#define MAESTRO_PRINT_INTERVAL_MS 200

// 判定阈值（毫秒）
#define MAESTRO_PERFECT_MS 40.0
#define MAESTRO_GREAT_MS   80.0

// 表现力条
#define MAESTRO_BAR_MAX        100
#define MAESTRO_BAR_GAIN_PERF  8
#define MAESTRO_BAR_GAIN_GREAT 5
#define MAESTRO_BAR_LOSS_MISS  10

// 华彩触发与持续时间
#define MAESTRO_CRESCENDO_MS 2000.0

#endif
