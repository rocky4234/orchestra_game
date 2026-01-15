#ifndef MAESTRO_CONFIG_H
#define MAESTRO_CONFIG_H

#include <stdint.h>

// MIDI 与 SoundFont 路径
#define MAESTRO_MIDI_PATH   "/mnt/d/xiazai/女武神的骑行.mid"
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
  // 《女武神的骑行》当前 MIDI 只有 4 条乐器轨道（T1~T4），T0 为空
  { "Violin1", 'v', 1 },
  { "Violin2", 'b', 2 },
  { "Viola",   'n', 3 },
  { "Cello",   'm', 4 },
  // 其余占位，后续可扩展
  { "Bass",    '5', 5 },
  { "Flute",   '6', 6 },
  { "Oboe",    '7', 7 },
  { "Clarinet",'8', 8 },
  { "Bassoon", '9', 9 },
  { "Horn",    '0', 10 },
  { "Trumpet", 't', 11 },
  { "Trombone",'y', 12 },
  { "Tuba",    'u', 13 },
  { "Timpani", 'i', 14 },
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
