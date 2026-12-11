// AmpLab audio engine - C API (usable from C, C++, Objective-C and Swift)
#ifndef AMPLAB_ENGINE_H
#define AMPLAB_ENGINE_H

#ifdef __cplusplus
extern "C" {
#endif

typedef struct AmpEngine AmpEngine;

// Module types (keep in sync with Catalog.swift)
enum {
    AMP_MOD_GATE = 0,
    AMP_MOD_COMP = 1,
    AMP_MOD_OVERDRIVE = 2,
    AMP_MOD_DISTORTION = 3,
    AMP_MOD_FUZZ = 4,
    AMP_MOD_BOOST = 5,
    AMP_MOD_AMP = 6,
    AMP_MOD_POWER = 7,
    AMP_MOD_CAB = 8,
    AMP_MOD_EQ = 9,
    AMP_MOD_CHORUS = 10,
    AMP_MOD_DELAY = 11,
    AMP_MOD_REVERB = 12,
    AMP_MOD_TREMOLO = 13
};

// Looper
enum { AMP_LOOP_EMPTY = 0, AMP_LOOP_RECORDING = 1, AMP_LOOP_PLAYING = 2, AMP_LOOP_OVERDUBBING = 3, AMP_LOOP_STOPPED = 4 };
enum { AMP_LOOPCMD_REC = 0, AMP_LOOPCMD_PLAY = 1, AMP_LOOPCMD_CLEAR = 2 };

AmpEngine *amp_create(double sampleRate, int maxFrames);
void amp_destroy(AmpEngine *e);
void amp_set_sample_rate(AmpEngine *e, double sampleRate);   // call while audio is stopped
double amp_get_sample_rate(AmpEngine *e);

// Real-time processing: mono in -> mono out (in and out may be the same buffer)
void amp_process(AmpEngine *e, const float *in, float *out, int frames);

// Signal chain (call from the UI thread only)
int amp_add_module(AmpEngine *e, int type);          // returns module id (>0) or 0 on failure
void amp_remove_module(AmpEngine *e, int moduleId);
void amp_move_module(AmpEngine *e, int moduleId, int newIndex);
void amp_clear_chain(AmpEngine *e);
void amp_set_param(AmpEngine *e, int moduleId, int param, float value01);
void amp_set_bypass(AmpEngine *e, int moduleId, int bypass);
int amp_load_ir(AmpEngine *e, int moduleId, const float *samples, int length, double irSampleRate);
int amp_cab_has_ir(AmpEngine *e, int moduleId);

// Levels
void amp_set_input_gain(AmpEngine *e, float linear);
void amp_set_output_gain(AmpEngine *e, float linear);
float amp_take_input_peak(AmpEngine *e);   // returns peak since last call
float amp_take_output_peak(AmpEngine *e);

// Looper
void amp_looper_command(AmpEngine *e, int cmd);
int amp_looper_state(AmpEngine *e);
float amp_looper_position(AmpEngine *e);   // 0..1
float amp_looper_length(AmpEngine *e);     // seconds
void amp_looper_set_level(AmpEngine *e, float linear);

// Tuner (call from any non-audio thread, ~10x per second)
float amp_tuner_detect(AmpEngine *e);      // Hz, 0 if no stable pitch
void amp_set_output_mute(AmpEngine *e, int mute);

#ifdef __cplusplus
}
#endif

#endif
