#ifndef MAESTRO_CONFIG_H
#define MAESTRO_CONFIG_H

// MIDI 与 SoundFont 路径
#define MAESTRO_MIDI_PATH   "assets/demo.mid"
#define MAESTRO_SF2_PATH    "/usr/share/sounds/sf2/FluidR3_GM.sf2"

// 键位映射
#define MAESTRO_KEY_TAP     ' '
#define MAESTRO_KEY_QUIT    'q'
#define MAESTRO_KEY_LIST_TRACKS 'l'

// 轨道选择/切换（A 侧联调工具）
#define MAESTRO_KEY_PREV_TRACK '['
#define MAESTRO_KEY_NEXT_TRACK ']'
#define MAESTRO_KEY_TOGGLE_SELECTED 't'

// BPM 估计参数
#define MAESTRO_TAP_WINDOW 4
#define MAESTRO_BPM_MIN    40.0
#define MAESTRO_BPM_MAX    220.0

// 终端节奏反馈
#define MAESTRO_PRINT_INTERVAL_MS 200

#endif
