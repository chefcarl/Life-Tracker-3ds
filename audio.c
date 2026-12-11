/*
 * audio.c - synthesized dice "thocks" plus the winner sounds.
 *
 * Winner sounds: romfs:/win1.wav .. win3.wav (built in). If sdmc:/3ds/LifeTracker3DS/win.wav
 * exists it is used instead. WAV files must be 16-bit PCM (mono or stereo).
 */
#include <3ds.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "audio.h"

#define SR          32000
#define THOCK_VARS  4
#define THOCK_CH0   0      /* channels 0..5 for thocks */
#define THOCK_CHN   6
#define WIN_CH      7
#define MAX_WINS    4

typedef struct { s16 *data; u32 n; float rate; } Sound;

static bool  s_ok = false, s_on = true;
static Sound s_thock[THOCK_VARS];
static Sound s_win[MAX_WINS];
static int   s_nwin = 0;
static ndspWaveBuf s_wb[8];
static int   s_next = 0;

static float frand(void) { return (float)rand() / (float)RAND_MAX; }

static s16 *alloc_pcm(u32 n) { return (s16 *)linearAlloc(n * sizeof(s16)); }

static void make_thock(Sound *s)
{
    const float dur = 0.13f;
    u32 n = (u32)(SR * dur);
    s16 *d = alloc_pcm(n);
    if (!d) return;
    float f0 = 150 + frand() * 70, ph = 0, lp = 0;
    const float alpha = 0.128f;                  /* ~700 Hz one-pole low-pass */
    for (u32 i = 0; i < n; i++) {
        float t = (float)i / SR;
        float f = f0 * (1.0f + 0.6f * expf(-t / 0.01f));
        ph += 2.0f * 3.14159265f * f / SR;
        float env = t < 0.004f ? t / 0.004f : expf(-(t - 0.004f) / 0.025f);
        float v = sinf(ph) * env * 0.55f;
        float noise = frand() * 2 - 1;
        lp += alpha * (noise - lp);
        if (t < 0.05f) { float e = 1 - t / 0.05f; e = e * e * e * e * e * e; v += lp * e * 1.1f; }
        if (v > 1) v = 1; if (v < -1) v = -1;
        d[i] = (s16)(v * 32000);
    }
    DSP_FlushDataCache(d, n * sizeof(s16));
    s->data = d; s->n = n; s->rate = SR;
}

/* minimal RIFF/WAVE reader: 16-bit PCM, mixes stereo down to mono */
static bool load_wav(const char *path, Sound *out)
{
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (size < 44 || size > 8 * 1024 * 1024) { fclose(f); return false; }
    u8 *buf = (u8 *)malloc(size);
    if (!buf) { fclose(f); return false; }
    bool ok = fread(buf, 1, size, f) == (size_t)size;
    fclose(f);
    if (!ok || memcmp(buf, "RIFF", 4) || memcmp(buf + 8, "WAVE", 4)) { free(buf); return false; }

    int channels = 0, bits = 0; u32 rate = 0; u8 *pcm = NULL; u32 pcmBytes = 0;
    long p = 12;
    while (p + 8 <= size) {
        u32 len = buf[p + 4] | (buf[p + 5] << 8) | (buf[p + 6] << 16) | ((u32)buf[p + 7] << 24);
        if (!memcmp(buf + p, "fmt ", 4) && len >= 16) {
            int fmt  = buf[p + 8] | (buf[p + 9] << 8);
            channels = buf[p + 10] | (buf[p + 11] << 8);
            rate     = buf[p + 12] | (buf[p + 13] << 8) | (buf[p + 14] << 16) | ((u32)buf[p + 15] << 24);
            bits     = buf[p + 22] | (buf[p + 23] << 8);
            if (fmt != 1) { free(buf); return false; }
        } else if (!memcmp(buf + p, "data", 4)) {
            pcm = buf + p + 8;
            pcmBytes = len;
            if (p + 8 + (long)pcmBytes > size) pcmBytes = size - (p + 8);
        }
        p += 8 + len + (len & 1);
    }
    if (!pcm || bits != 16 || channels < 1 || channels > 2 || rate == 0) { free(buf); return false; }

    u32 frames = pcmBytes / (2 * channels);
    s16 *d = alloc_pcm(frames);
    if (!d) { free(buf); return false; }
    const s16 *src = (const s16 *)pcm;
    for (u32 i = 0; i < frames; i++)
        d[i] = channels == 2 ? (s16)(((int)src[i * 2] + (int)src[i * 2 + 1]) / 2) : src[i];
    free(buf);
    DSP_FlushDataCache(d, frames * sizeof(s16));
    out->data = d; out->n = frames; out->rate = (float)rate;
    return true;
}

bool audio_init(void)
{
    if (R_FAILED(ndspInit())) return false;
    s_ok = true;
    ndspSetOutputMode(NDSP_OUTPUT_STEREO);
    for (int ch = 0; ch < 8; ch++) {
        ndspChnReset(ch);
        ndspChnSetInterp(ch, NDSP_INTERP_LINEAR);
        ndspChnSetFormat(ch, NDSP_FORMAT_MONO_PCM16);
    }
    memset(s_wb, 0, sizeof s_wb);
    for (int i = 0; i < THOCK_VARS; i++) make_thock(&s_thock[i]);

    Sound s;
    if (load_wav("sdmc:/3ds/LifeTracker3DS/win.wav", &s)) {
        s_win[s_nwin++] = s;
    } else {
        const char *files[] = { "romfs:/win1.wav", "romfs:/win2.wav", "romfs:/win3.wav" };
        for (int i = 0; i < 3 && s_nwin < MAX_WINS; i++)
            if (load_wav(files[i], &s)) s_win[s_nwin++] = s;
    }
    return true;
}

void audio_exit(void)
{
    if (!s_ok) return;
    for (int ch = 0; ch < 8; ch++) ndspChnWaveBufClear(ch);
    ndspExit();
    for (int i = 0; i < THOCK_VARS; i++) if (s_thock[i].data) linearFree(s_thock[i].data);
    for (int i = 0; i < s_nwin; i++) if (s_win[i].data) linearFree(s_win[i].data);
    s_ok = false;
}

void audio_set_enabled(bool on) { s_on = on; }

static void play(int ch, const Sound *s, float vol)
{
    if (!s->data) return;
    ndspChnWaveBufClear(ch);
    ndspChnSetRate(ch, s->rate);
    float mix[12] = {0};
    mix[0] = mix[1] = vol;
    ndspChnSetMix(ch, mix);
    memset(&s_wb[ch], 0, sizeof s_wb[ch]);
    s_wb[ch].data_vaddr = s->data;
    s_wb[ch].nsamples   = s->n;
    s_wb[ch].looping    = false;
    ndspChnWaveBufAdd(ch, &s_wb[ch]);
}

void audio_thock(float volume)
{
    if (!s_ok || !s_on) return;
    if (volume > 1) volume = 1;
    int ch = THOCK_CH0 + s_next;
    s_next = (s_next + 1) % THOCK_CHN;
    play(ch, &s_thock[rand() % THOCK_VARS], 0.25f + 0.75f * volume);
}

void audio_win(void)
{
    if (!s_ok || !s_on || s_nwin == 0) return;
    play(WIN_CH, &s_win[rand() % s_nwin], 0.9f);
}
