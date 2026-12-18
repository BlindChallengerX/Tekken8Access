/* TekkenA11y helper: speech (Prism) and cue audio for the Tekken 8 UE4SS mod.
 * The Lua mod sends one command per line through \\.\pipe\TekkenA11y. */
#pragma once
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>

extern wchar_t g_mod_dir[MAX_PATH];     /* folder of the exe, ends with a backslash */
extern volatile DWORD g_game_pid;       /* the game's process id, from the pipe connection (0 before) */
void log_line(const char *fmt, ...);
char *to_utf8(const wchar_t *w);
wchar_t *from_utf8(const char *s);

/* speech.c */
void speech_init(void);
void speak(const wchar_t *text, int interrupt);
void speak_utf8(const char *text, int interrupt);
void speech_stop(void);

/* audio.c */
enum { W_SINE, W_SQUARE, W_TRI, W_SAW, W_NOISE, W_WIND, W_REED, W_SOFT, W_SWISH };
void audio_init(void);
void tone(float f0, float f1, float seconds, float gain, float pan, int wave);
void tone_at(float delay, float f0, float f1, float seconds, float gain, float pan, int wave);
void hum_set(int slot, float freq, float gain, float pan, int wave);
void hum_all_off(void);
void hum_trem(int slot, float rate);
void audio_stat(void);
extern volatile float g_master;

/* beacon.c */
void beacon_frame(const float *v, int n);
void beacon_off(void);
void beacon_tick(void);
void beacon_config(const char *key, float value);
void ball_frame(const float *v, int n);
void ball_off(void);
float beacon_pan(void);              /* opponent's side of the screen, -0.85..0.85 (0 if unknown) */

/* attack.c */
void attack_init(void);
void attack_watch(int me, int mode); /* me = player's PlayerNumber; mode 1 opponent, 2 own, 3 both, 0 off */
void attack_demo(void);
void attack_sound(int code, float pan, float vol);

/* walls.c */
void walls_set(const float *v, int n);
void walls_frame(float mx, float my, float ox, float oy, float cx, float cy);
void walls_off(void);
void walls_tick(void);
void walls_config(const char *key, float value);
void walls_say(void);
