#define SDL_MAIN_HANDLED
#include <SDL2/SDL.h>
#include <stdio.h>
#include <math.h>
#include <lua.h>
#include <lualib.h>
#include <lauxlib.h>
#include <stdlib.h>

#define PI 3.14159265358979323846
#define SAMPLE_RATE 44100
#define CHANNELS 2
#define MAX_VOICES 32
#define MASTER_AMPLITUDE 0.1f
#define MAX_DELAY_SAMPLES (SAMPLE_RATE * 2) // 2 seconds max delay

// Reverb constants
#define NUM_COMBS 8
#define NUM_ALLPASSES 4
#define STEREO_SPREAD 23

// Structure to hold our synthesis state
typedef struct {
    int active;
    double phase;
    double frequency;
    double vibrato_phase;
    double vibrato_depth;
    double vibrato_speed;
    float cutoff;
    float prev_out;
    float amplitude;
    float pan; // 0.0 (Left) to 1.0 (Right)
} StringVoice;

typedef struct {
    float *buffer;
    int write_pos;
    int size;
    float feedback;
    float mix;
} DelayEffect;

typedef struct {
    float *buffer;
    int size;
    int pos;
    float feedback;
    float filter_store;
    float damp;
} CombFilter;

typedef struct {
    float *buffer;
    int size;
    int pos;
    float feedback;
} AllPassFilter;

typedef struct {
    CombFilter combs[NUM_COMBS][2];
    AllPassFilter allpasses[NUM_ALLPASSES][2];
    float mix;
    float room_size;
    float damp;
    int initialized;
} ReverbEffect;

static StringVoice voices[MAX_VOICES] = {0};
static DelayEffect delay = {0};
static ReverbEffect reverb = {0};
static SDL_AudioDeviceID audio_device = 0;
static int initialized = 0;

// Low-pass filter to soften the sawtooth
float low_pass(float input, float *prev_out, float cutoff) {
    float output = *prev_out + cutoff * (input - *prev_out);
    *prev_out = output;
    return output;
}

static float process_comb(CombFilter *f, float input) {
    float output = f->buffer[f->pos];
    f->filter_store = (output * (1.0f - f->damp)) + (f->filter_store * f->damp);
    f->buffer[f->pos] = input + (f->filter_store * f->feedback);
    if (++f->pos >= f->size) f->pos = 0;
    return output;
}

static float process_allpass(AllPassFilter *f, float input) {
    float buf_out = f->buffer[f->pos];
    float output = -input + buf_out;
    f->buffer[f->pos] = input + (buf_out * f->feedback);
    if (++f->pos >= f->size) f->pos = 0;
    return output;
}

// The SDL Audio Callback function
void audio_callback(void *userdata, Uint8 *stream, int len) {
    (void)userdata;
    float *buffer = (float *)stream;
    int sample_count = len / sizeof(float);

    for (int i = 0; i < sample_count; i++) buffer[i] = 0.0f;

    for (int v_idx = 0; v_idx < MAX_VOICES; v_idx++) {
        StringVoice *v = &voices[v_idx];
        if (!v->active) continue;

        for (int i = 0; i < sample_count; i += 2) {
            double vibrato = sin(v->vibrato_phase) * v->vibrato_depth;
            v->vibrato_phase += (2.0 * PI * v->vibrato_speed) / SAMPLE_RATE;
            if (v->vibrato_phase > 2.0 * PI) v->vibrato_phase -= 2.0 * PI;

            float raw_saw = (float)(2.0 * (v->phase / (2.0 * PI)) - 1.0);
            double current_freq = v->frequency + vibrato;
            v->phase += (2.0 * PI * current_freq) / SAMPLE_RATE;
            if (v->phase > 2.0 * PI) v->phase -= 2.0 * PI;

            float filtered = low_pass(raw_saw, &v->prev_out, v->cutoff);
            float mono_sample = filtered * v->amplitude * MASTER_AMPLITUDE;

            buffer[i]     += mono_sample * (1.0f - v->pan);
            buffer[i + 1] += mono_sample * v->pan;
        }
    }

    if (delay.buffer && delay.mix > 0.0f) {
        for (int i = 0; i < sample_count; i += 2) {
            int read_pos = (delay.write_pos - delay.size + MAX_DELAY_SAMPLES) % MAX_DELAY_SAMPLES;
            float delay_l = delay.buffer[read_pos * 2];
            float dry_l = buffer[i];
            buffer[i] = dry_l + delay_l * delay.mix;
            delay.buffer[delay.write_pos * 2] = dry_l + delay_l * delay.feedback;

            float delay_r = delay.buffer[read_pos * 2 + 1];
            float dry_r = buffer[i + 1];
            buffer[i + 1] = dry_r + delay_r * delay.mix;
            delay.buffer[delay.write_pos * 2 + 1] = dry_r + delay_r * delay.feedback;

            delay.write_pos = (delay.write_pos + 1) % MAX_DELAY_SAMPLES;
        }
    }

    if (reverb.initialized && reverb.mix > 0.0f) {
        for (int i = 0; i < sample_count; i += 2) {
            float in_l = buffer[i];
            float in_r = buffer[i+1];
            float out_l = 0, out_r = 0;
            float mono_in = (in_l + in_r) * 0.5f;

            for (int j = 0; j < NUM_COMBS; j++) {
                out_l += process_comb(&reverb.combs[j][0], mono_in);
                out_r += process_comb(&reverb.combs[j][1], mono_in);
            }
            for (int j = 0; j < NUM_ALLPASSES; j++) {
                out_l = process_allpass(&reverb.allpasses[j][0], out_l);
                out_r = process_allpass(&reverb.allpasses[j][1], out_r);
            }
            
            buffer[i] = in_l + out_l * reverb.mix;
            buffer[i+1] = in_r + out_r * reverb.mix;
        }
    }
}

static void init_reverb() {
    int comb_sizes[] = {1116, 1188, 1277, 1356, 1422, 1491, 1557, 1617};
    int allpass_sizes[] = {556, 441, 341, 225};
    
    for (int i = 0; i < NUM_COMBS; i++) {
        for (int c = 0; c < 2; c++) {
            int size = comb_sizes[i] + (c * STEREO_SPREAD);
            reverb.combs[i][c].size = size;
            reverb.combs[i][c].buffer = (float *)calloc(size, sizeof(float));
            reverb.combs[i][c].feedback = 0.84f;
            reverb.combs[i][c].damp = 0.2f;
        }
    }
    for (int i = 0; i < NUM_ALLPASSES; i++) {
        for (int c = 0; c < 2; c++) {
            int size = allpass_sizes[i] + (c * STEREO_SPREAD);
            reverb.allpasses[i][c].size = size;
            reverb.allpasses[i][c].buffer = (float *)calloc(size, sizeof(float));
            reverb.allpasses[i][c].feedback = 0.5f;
        }
    }
    reverb.mix = 0.0f;
    reverb.initialized = 1;
}

static int l_init(lua_State *L) {
    if (initialized) return 0;
    if (SDL_Init(SDL_INIT_AUDIO) < 0) return luaL_error(L, "SDL: %s", SDL_GetError());

    SDL_AudioSpec want, have;
    SDL_zero(want);
    want.freq = SAMPLE_RATE;
    want.format = AUDIO_F32;
    want.channels = CHANNELS;
    want.samples = 4096;
    want.callback = audio_callback;

    audio_device = SDL_OpenAudioDevice(NULL, 0, &want, &have, 0);
    if (audio_device == 0) return luaL_error(L, "Audio: %s", SDL_GetError());

    delay.buffer = (float *)calloc(MAX_DELAY_SAMPLES * CHANNELS, sizeof(float));
    delay.size = SAMPLE_RATE * 0.5;
    delay.feedback = 0.5f;
    delay.mix = 0.0f;

    init_reverb();
    SDL_PauseAudioDevice(audio_device, 0);
    initialized = 1;
    return 0;
}

static int l_set_delay(lua_State *L) {
    float time = (float)luaL_optnumber(L, 1, 0.5);
    float feedback = (float)luaL_optnumber(L, 2, 0.5);
    float mix = (float)luaL_optnumber(L, 3, 0.3);
    SDL_LockAudioDevice(audio_device);
    delay.size = (int)(time * SAMPLE_RATE);
    if (delay.size >= MAX_DELAY_SAMPLES) delay.size = MAX_DELAY_SAMPLES - 1;
    delay.feedback = feedback;
    delay.mix = mix;
    SDL_UnlockAudioDevice(audio_device);
    return 0;
}

static int l_set_reverb(lua_State *L) {
    float room_size = (float)luaL_optnumber(L, 1, 0.5);
    float damp = (float)luaL_optnumber(L, 2, 0.2);
    float mix = (float)luaL_optnumber(L, 3, 0.3);
    SDL_LockAudioDevice(audio_device);
    reverb.room_size = room_size;
    reverb.damp = damp;
    reverb.mix = mix;
    for (int i = 0; i < NUM_COMBS; i++) {
        for (int c = 0; c < 2; c++) {
            reverb.combs[i][c].feedback = room_size * 0.28f + 0.7f;
            reverb.combs[i][c].damp = damp;
        }
    }
    SDL_UnlockAudioDevice(audio_device);
    return 0;
}

static int l_play_note(lua_State *L) {
    double freq;
    float amp, pan, cutoff, vib_speed, vib_depth;
    if (lua_istable(L, 1)) {
        lua_getfield(L, 1, "frequency"); freq = luaL_checknumber(L, -1); lua_pop(L, 1);
        lua_getfield(L, 1, "amplitude"); amp = (float)luaL_optnumber(L, -1, 0.5); lua_pop(L, 1);
        lua_getfield(L, 1, "pan"); pan = (float)luaL_optnumber(L, -1, 0.5); lua_pop(L, 1);
        lua_getfield(L, 1, "cutoff"); cutoff = (float)luaL_optnumber(L, -1, 0.15); lua_pop(L, 1);
        lua_getfield(L, 1, "vibrato_speed"); vib_speed = (float)luaL_optnumber(L, -1, 5.5); lua_pop(L, 1);
        lua_getfield(L, 1, "vibrato_depth"); vib_depth = (float)luaL_optnumber(L, -1, 2.0); lua_pop(L, 1);
    } else {
        freq = luaL_checknumber(L, 1);
        amp = (float)luaL_optnumber(L, 2, 0.5);
        pan = (float)luaL_optnumber(L, 3, 0.5);
        cutoff = (float)luaL_optnumber(L, 4, 0.15);
        vib_speed = 5.5f; vib_depth = 2.0f;
    }
    SDL_LockAudioDevice(audio_device);
    for (int i = 0; i < MAX_VOICES; i++) {
        if (!voices[i].active) {
            voices[i].frequency = freq; voices[i].amplitude = amp;
            voices[i].pan = pan; voices[i].cutoff = cutoff;
            voices[i].vibrato_speed = vib_speed; voices[i].vibrato_depth = vib_depth;
            voices[i].active = 1; voices[i].phase = 0;
            voices[i].vibrato_phase = 0; voices[i].prev_out = 0;
            break;
        }
    }
    SDL_UnlockAudioDevice(audio_device);
    return 0;
}

static int l_play_ensemble(lua_State *L) {
    double freq = luaL_checknumber(L, 1);
    int count = (int)luaL_optinteger(L, 2, 3);
    float detune_amount = (float)luaL_optnumber(L, 3, 1.5);
    SDL_LockAudioDevice(audio_device);
    int triggered = 0;
    for (int i = 0; i < MAX_VOICES && triggered < count; i++) {
        if (!voices[i].active) {
            voices[i].frequency = freq + ((float)rand()/RAND_MAX*2.0f-1.0f)*detune_amount;
            voices[i].amplitude = 0.4f / count;
            voices[i].pan = (float)rand()/RAND_MAX;
            voices[i].cutoff = 0.1f + ((float)rand()/RAND_MAX*0.1f);
            voices[i].vibrato_speed = 5.0 + ((float)rand()/RAND_MAX);
            voices[i].vibrato_depth = 1.0 + ((float)rand()/RAND_MAX);
            voices[i].active = 1; triggered++;
        }
    }
    SDL_UnlockAudioDevice(audio_device);
    return 0;
}

static int l_stop_all(lua_State *L) {
    (void)L;
    SDL_LockAudioDevice(audio_device);
    for (int i = 0; i < MAX_VOICES; i++) { voices[i].active = 0; voices[i].phase = 0; }
    SDL_UnlockAudioDevice(audio_device);
    return 0;
}

static int l_stop(lua_State *L) {
    (void)L;
    if (audio_device) { SDL_CloseAudioDevice(audio_device); audio_device = 0; }
    if (delay.buffer) { free(delay.buffer); delay.buffer = NULL; }
    for (int i = 0; i < NUM_COMBS; i++) {
        free(reverb.combs[i][0].buffer);
        free(reverb.combs[i][1].buffer);
    }
    for (int i = 0; i < NUM_ALLPASSES; i++) {
        free(reverb.allpasses[i][0].buffer);
        free(reverb.allpasses[i][1].buffer);
    }
    SDL_Quit(); initialized = 0;
    return 0;
}

static const struct luaL_Reg string_synth_lib[] = {
    {"init", l_init}, {"set_delay", l_set_delay}, {"set_reverb", l_set_reverb},
    {"play_note", l_play_note}, {"play_ensemble", l_play_ensemble},
    {"stop_all", l_stop_all}, {"stop", l_stop}, {NULL, NULL}
};

int luaopen_string_synth(lua_State *L) {
    luaL_newlib(L, string_synth_lib);
    return 1;
}
