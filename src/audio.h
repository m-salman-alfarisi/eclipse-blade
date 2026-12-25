#pragma once
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmsystem.h>
#include <atomic>
#include <thread>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <algorithm>
#include "math_util.h"

enum SoundID : uint8_t {
    SFX_SLASH_LIGHT = 0,
    SFX_SLASH_HEAVY,
    SFX_JUDGMENT_CUT,
    SFX_HIT_LIGHT,
    SFX_HIT_CRIT,
    SFX_HIT_ARMOR,
    SFX_GUARD_BREAK,
    SFX_PARRY,
    SFX_DASH,
    SFX_PERFECT_DODGE,
    SFX_PLAYER_HURT,
    SFX_ENEMY_DEATH,
    SFX_ENEMY_TELEGRAPH,
    SFX_OVERDRIVE,
    SFX_BOSS_ROAR,
    SFX_BOSS_SLAM,
    SFX_WAVE_CLEAR,
    SFX_LIGHTNING,
    SFX_ORB_PICKUP,
    SFX_UI_HOVER,
    SFX_UI_CLICK,
    SFX_BOON_PICK,
    SFX_COUNT
};

struct SoundCmd {
    SoundID id;
    float pitch;
    float volume;
    float pan; // -1 left .. +1 right
};

class AudioEngine {
public:
    static constexpr int SAMPLE_RATE = 44100;
    static constexpr int BUFFER_SAMPLES = 1024;
    static constexpr int NUM_BUFFERS = 4;
    static constexpr int MAX_VOICES = 32;
    static constexpr int QUEUE_SIZE = 128;

    std::atomic<bool> muted{false};
    std::atomic<float> masterVolume{0.72f};
    std::atomic<float> bgmVolume{0.42f};
    std::atomic<float> bgmIntensity{0.0f}; // 0=menu, 0.25=combat, 0.6=high style, 1.0=boss/overdrive
    std::atomic<float> timeScale{1.0f};    // <1 muffles BGM during slow-mo!

    bool init() {
        WAVEFORMATEX wfx{};
        wfx.wFormatTag = WAVE_FORMAT_PCM;
        wfx.nChannels = 2;
        wfx.nSamplesPerSec = SAMPLE_RATE;
        wfx.wBitsPerSample = 16;
        wfx.nBlockAlign = 4;
        wfx.nAvgBytesPerSec = SAMPLE_RATE * 4;

        doneEvent = CreateEventA(nullptr, FALSE, FALSE, nullptr);
        MMRESULT res = waveOutOpen(&hWaveOut, WAVE_MAPPER, &wfx, (DWORD_PTR)doneEvent, 0, CALLBACK_EVENT);
        if (res != MMSYSERR_NOERROR) {
            if (doneEvent) CloseHandle(doneEvent);
            doneEvent = nullptr;
            hWaveOut = nullptr;
            return false;
        }

        for (int i = 0; i < NUM_BUFFERS; ++i) {
            std::memset(&headers[i], 0, sizeof(WAVEHDR));
            headers[i].lpData = (LPSTR)buffers[i];
            headers[i].dwBufferLength = BUFFER_SAMPLES * 2 * sizeof(int16_t);
            waveOutPrepareHeader(hWaveOut, &headers[i], sizeof(WAVEHDR));
            std::memset(buffers[i], 0, headers[i].dwBufferLength);
            waveOutWrite(hWaveOut, &headers[i], sizeof(WAVEHDR));
        }

        running.store(true);
        audioThread = std::thread([this]() { threadLoop(); });
        return true;
    }

    void shutdown() {
        running.store(false);
        if (doneEvent) SetEvent(doneEvent);
        if (audioThread.joinable()) audioThread.join();
        if (hWaveOut) {
            waveOutReset(hWaveOut);
            for (int i = 0; i < NUM_BUFFERS; ++i) {
                waveOutUnprepareHeader(hWaveOut, &headers[i], sizeof(WAVEHDR));
            }
            waveOutClose(hWaveOut);
            hWaveOut = nullptr;
        }
        if (doneEvent) {
            CloseHandle(doneEvent);
            doneEvent = nullptr;
        }
    }

    void play(SoundID id, float volume = 1.0f, float pitch = 1.0f, float pan = 0.0f) {
        if (!hWaveOut) return;
        uint32_t w = qWrite.load(std::memory_order_relaxed);
        uint32_t next = (w + 1) & (QUEUE_SIZE - 1);
        if (next == qRead.load(std::memory_order_acquire)) return; // full
        queue[w] = {id, clampf(pitch, 0.4f, 2.5f), clampf(volume, 0.0f, 2.0f), clampf(pan, -1.0f, 1.0f)};
        qWrite.store(next, std::memory_order_release);
    }

    void toggleMute() { muted.store(!muted.load()); }

private:
    struct Voice {
        bool active = false;
        SoundID id = SFX_SLASH_LIGHT;
        float t = 0.0f;
        float dur = 0.2f;
        float pitch = 1.0f;
        float vol = 1.0f;
        float panL = 0.7f, panR = 0.7f;
        float phase1 = 0.0f, phase2 = 0.0f, phase3 = 0.0f;
        float lp = 0.0f, bp = 0.0f;
        uint32_t rng = 1234567u;
    };

    HWAVEOUT hWaveOut = nullptr;
    HANDLE doneEvent = nullptr;
    WAVEHDR headers[NUM_BUFFERS]{};
    int16_t buffers[NUM_BUFFERS][BUFFER_SAMPLES * 2]{};
    std::thread audioThread;
    std::atomic<bool> running{false};

    SoundCmd queue[QUEUE_SIZE]{};
    std::atomic<uint32_t> qRead{0};
    std::atomic<uint32_t> qWrite{0};

    Voice voices[MAX_VOICES]{};
    uint32_t audioSeed = 0x5EED1234u;

    // BGM synth state
    double bgmTime = 0.0;
    double stepAccum = 0.0;
    int bgmStep = 0;
    float bgmSmoothInt = 0.0f;
    float bgmSmoothMuffle = 1.0f;
    float bgmLP_L = 0.0f, bgmLP_R = 0.0f;
    float kickEnv = 0.0f, kickPhase = 0.0f;
    float snareEnv = 0.0f, hatEnv = 0.0f;
    float bassPhase = 0.0f, bassEnv = 0.0f, bassFreq = 73.42f;
    float arpPhase = 0.0f, arpEnv = 0.0f, arpFreq = 293.66f;
    float leadPhase = 0.0f, leadEnv = 0.0f, leadFreq = 587.33f;
    float padP1 = 0.0f, padP2 = 0.0f, padP3 = 0.0f;

    inline float fastNoise(uint32_t& s) {
        s ^= s << 13; s ^= s >> 17; s ^= s << 5;
        return ((int32_t)s) * (1.0f / 2147483648.0f);
    }

    void spawnVoice(const SoundCmd& cmd) {
        int slot = -1;
        float oldest = -1.0f;
        for (int i = 0; i < MAX_VOICES; ++i) {
            if (!voices[i].active) { slot = i; break; }
            if (voices[i].t / voices[i].dur > oldest) {
                oldest = voices[i].t / voices[i].dur;
                slot = i;
            }
        }
        if (slot < 0) return;

        Voice& v = voices[slot];
        v = Voice{};
        v.active = true;
        v.id = cmd.id;
        v.pitch = cmd.pitch;
        v.vol = cmd.volume;
        float angle = (cmd.pan + 1.0f) * 0.25f * PI;
        v.panL = std::cos(angle);
        v.panR = std::sin(angle);
        audioSeed = audioSeed * 1664525u + 1013904223u;
        v.rng = audioSeed;

        switch (cmd.id) {
            case SFX_SLASH_LIGHT:     v.dur = 0.16f; break;
            case SFX_SLASH_HEAVY:     v.dur = 0.34f; break;
            case SFX_JUDGMENT_CUT:    v.dur = 0.55f; break;
            case SFX_HIT_LIGHT:       v.dur = 0.14f; break;
            case SFX_HIT_CRIT:        v.dur = 0.28f; break;
            case SFX_HIT_ARMOR:       v.dur = 0.16f; break;
            case SFX_GUARD_BREAK:     v.dur = 0.42f; break;
            case SFX_PARRY:           v.dur = 0.65f; break;
            case SFX_DASH:            v.dur = 0.18f; break;
            case SFX_PERFECT_DODGE:   v.dur = 0.52f; break;
            case SFX_PLAYER_HURT:     v.dur = 0.32f; break;
            case SFX_ENEMY_DEATH:     v.dur = 0.32f; break;
            case SFX_ENEMY_TELEGRAPH: v.dur = 0.16f; break;
            case SFX_OVERDRIVE:       v.dur = 0.95f; break;
            case SFX_BOSS_ROAR:       v.dur = 0.90f; break;
            case SFX_BOSS_SLAM:       v.dur = 0.58f; break;
            case SFX_WAVE_CLEAR:      v.dur = 0.75f; break;
            case SFX_LIGHTNING:       v.dur = 0.24f; break;
            case SFX_ORB_PICKUP:      v.dur = 0.15f; break;
            case SFX_UI_HOVER:        v.dur = 0.055f; break;
            case SFX_UI_CLICK:        v.dur = 0.11f; break;
            case SFX_BOON_PICK:       v.dur = 0.48f; break;
            default:                  v.dur = 0.15f; break;
        }
    }

    float renderVoice(Voice& v, float dt) {
        v.t += dt;
        if (v.t >= v.dur) { v.active = false; return 0.0f; }
        float u = v.t / v.dur;
        float n = fastNoise(v.rng);
        float out = 0.0f;

        switch (v.id) {
            case SFX_SLASH_LIGHT: {
                // Crisp metallic blade whoosh
                float env = std::sin(u * PI) * std::exp(-u * 2.8f);
                float cutoff = clampf((0.08f + 0.35f * (1.0f - u)) * v.pitch, 0.02f, 0.85f);
                v.lp += cutoff * (n - v.lp);
                float hp = n - v.lp;
                v.bp += clampf(0.28f * v.pitch, 0.05f, 0.8f) * (hp - v.bp);
                float freq = (1400.0f - 850.0f * u) * v.pitch;
                v.phase1 += freq * dt * TWO_PI;
                float steel = std::sin(v.phase1) * std::exp(-u * 9.0f) * 0.22f;
                out = (v.bp * 1.45f + steel) * env * 0.75f;
                break;
            }
            case SFX_SLASH_HEAVY: {
                float env = std::pow(std::sin(clampf(u * 1.15f, 0.0f, 1.0f) * PI), 0.65f) * (1.0f - u);
                float cutoff = clampf((0.06f + 0.28f * (1.0f - u)) * v.pitch, 0.02f, 0.75f);
                v.lp += cutoff * (n - v.lp);
                float subF = (160.0f - 115.0f * u) * v.pitch;
                v.phase1 += subF * dt * TWO_PI;
                v.phase2 += (780.0f - 520.0f * u) * v.pitch * dt * TWO_PI;
                out = (v.lp * 1.3f + std::sin(v.phase1) * 0.65f + std::sin(v.phase2) * 0.25f * std::exp(-u * 4.5f)) * env * 0.85f;
                break;
            }
            case SFX_JUDGMENT_CUT: {
                // Iconic anime Iaijutsu metallic tear + shimmer
                float env = std::exp(-u * 3.8f);
                float f1 = (2800.0f * std::exp(-u * 2.5f) + 420.0f) * v.pitch;
                float f2 = f1 * 1.498f;
                v.phase1 += f1 * dt * TWO_PI;
                v.phase2 += f2 * dt * TWO_PI;
                v.phase3 += (130.0f - 85.0f * u) * dt * TWO_PI;
                float ring = (std::sin(v.phase1 + std::sin(v.phase2) * 1.6f)) * 0.45f;
                float sub = std::sin(v.phase3) * 0.75f * std::exp(-u * 4.5f);
                v.lp += 0.25f * (n - v.lp);
                out = (ring + sub + (n - v.lp) * 0.55f * std::exp(-u * 6.0f)) * env * 0.9f;
                break;
            }
            case SFX_HIT_LIGHT: {
                float env = std::exp(-u * 11.0f);
                float f = (190.0f * std::exp(-u * 8.0f) + 42.0f) * v.pitch;
                v.phase1 += f * dt * TWO_PI;
                float snap = n * std::exp(-u * 24.0f) * 0.85f;
                out = (std::sin(v.phase1) * 0.85f + snap) * env * 0.9f;
                break;
            }
            case SFX_HIT_CRIT: {
                float env = std::exp(-u * 6.5f);
                float fSub = (240.0f * std::exp(-u * 9.0f) + 48.0f) * v.pitch;
                v.phase1 += fSub * dt * TWO_PI;
                v.phase2 += 1760.0f * v.pitch * dt * TWO_PI;
                v.phase3 += 2637.0f * v.pitch * dt * TWO_PI;
                float chime = (std::sin(v.phase2) * 0.4f + std::sin(v.phase3) * 0.3f) * std::exp(-u * 5.0f);
                float punch = std::sin(v.phase1) * 0.9f * std::exp(-u * 9.0f) + n * std::exp(-u * 22.0f) * 0.7f;
                out = (punch + chime) * env * 0.95f;
                break;
            }
            case SFX_HIT_ARMOR: {
                float env = std::exp(-u * 14.0f);
                v.phase1 += 620.0f * v.pitch * dt * TWO_PI;
                v.phase2 += 945.0f * v.pitch * dt * TWO_PI;
                out = (std::sin(v.phase1 + std::sin(v.phase2) * 2.2f) * 0.65f + n * std::exp(-u * 28.0f) * 0.5f) * env * 0.8f;
                break;
            }
            case SFX_GUARD_BREAK: {
                float env = std::exp(-u * 4.5f);
                v.phase1 += (160.0f * std::exp(-u * 5.0f) + 38.0f) * dt * TWO_PI;
                v.phase2 += 1240.0f * dt * TWO_PI;
                v.phase3 += 1890.0f * dt * TWO_PI;
                float shatter = (std::sin(v.phase2) * std::sin(v.phase3) + n * 0.8f) * std::exp(-u * 7.0f);
                out = (std::sin(v.phase1) * 0.95f + shatter * 0.65f) * env;
                break;
            }
            case SFX_PARRY: {
                // Iconic resonant steel clang (Sekiro-inspired multi-partial bell)
                float envRing = std::exp(-u * 4.2f);
                float envSnap = std::exp(-u * 28.0f);
                float p = v.pitch;
                v.phase1 += 1175.0f * p * dt * TWO_PI;
                v.phase2 += 1782.0f * p * dt * TWO_PI;
                v.phase3 += 3120.0f * p * dt * TWO_PI;
                float bell = std::sin(v.phase1 + std::sin(v.phase2) * 1.15f * std::exp(-u * 6.0f)) * 0.55f
                           + std::sin(v.phase2) * 0.35f
                           + std::sin(v.phase3) * 0.25f * std::exp(-u * 7.0f);
                float sub = std::sin(v.t * (140.0f - 80.0f * u) * TWO_PI) * std::exp(-u * 10.0f) * 0.65f;
                out = (bell * envRing + sub + n * envSnap * 0.8f) * 0.95f;
                break;
            }
            case SFX_DASH: {
                float env = std::sin(u * PI) * (1.0f - u * 0.5f);
                v.lp += 0.14f * (n - v.lp);
                float hp = n - v.lp;
                v.phase1 += (520.0f - 320.0f * u) * v.pitch * dt * TWO_PI;
                out = (hp * 0.55f + std::sin(v.phase1) * 0.18f) * env * 0.7f;
                break;
            }
            case SFX_PERFECT_DODGE: {
                // Witch-time warp down + crystalline shimmer
                float env = std::exp(-u * 3.2f);
                float f = (620.0f * std::exp(-u * 3.4f) + 75.0f);
                v.phase1 += f * dt * TWO_PI;
                v.phase2 += 1568.0f * dt * TWO_PI;
                v.phase3 += 2349.0f * dt * TWO_PI;
                float shimmer = (std::sin(v.phase2) + std::sin(v.phase3) * 0.6f) * std::sin(u * PI) * 0.32f;
                out = (std::sin(v.phase1) * 0.72f + shimmer) * env * 0.92f;
                break;
            }
            case SFX_PLAYER_HURT: {
                float env = std::exp(-u * 6.0f);
                v.phase1 += (135.0f * std::exp(-u * 4.0f) + 40.0f) * dt * TWO_PI;
                v.phase2 += 196.0f * dt * TWO_PI;
                float grit = std::tanh((std::sin(v.phase1) + std::sin(v.phase2) * 0.5f + n * 0.6f * std::exp(-u * 12.0f)) * 2.2f);
                out = grit * env * 0.85f;
                break;
            }
            case SFX_ENEMY_DEATH: {
                float env = std::exp(-u * 5.5f);
                v.phase1 += (220.0f * std::exp(-u * 4.5f) + 55.0f) * v.pitch * dt * TWO_PI;
                v.phase2 += (587.33f + 293.66f * u) * v.pitch * dt * TWO_PI;
                v.lp += 0.22f * (n - v.lp);
                out = (std::sin(v.phase1) * 0.55f + std::sin(v.phase2) * 0.22f * (1.0f - u) + v.lp * 0.65f) * env * 0.75f;
                break;
            }
            case SFX_ENEMY_TELEGRAPH: {
                float env = std::sin(u * PI) * std::exp(-u * 2.2f);
                v.phase1 += (1850.0f + 500.0f * u) * v.pitch * dt * TWO_PI;
                v.phase2 += (2775.0f + 700.0f * u) * v.pitch * dt * TWO_PI;
                out = (std::sin(v.phase1) * 0.45f + std::sin(v.phase2) * 0.25f) * env * 0.55f;
                break;
            }
            case SFX_OVERDRIVE: {
                // Epic power chord + thunder sub
                float env = smoothstep(0.0f, 0.08f, u) * std::exp(-u * 2.2f);
                v.phase1 += (110.0f * std::exp(-u * 2.0f) + 55.0f) * dt * TWO_PI;
                v.phase2 += 293.66f * dt * TWO_PI; // D4
                v.phase3 += 440.00f * dt * TWO_PI; // A4
                float saw = std::tanh((std::sin(v.phase2) + std::sin(v.phase3) + std::sin(v.phase2 * 2.0f) * 0.5f) * 1.8f);
                v.lp += 0.15f * (n - v.lp);
                out = (std::sin(v.phase1) * 0.75f + saw * 0.48f + v.lp * 0.55f * std::exp(-u * 3.0f)) * env * 0.95f;
                break;
            }
            case SFX_BOSS_ROAR: {
                float env = smoothstep(0.0f, 0.12f, u) * (1.0f - u);
                float f = 92.0f - 36.0f * u + std::sin(v.t * 38.0f) * 6.0f;
                v.phase1 += f * dt * TWO_PI;
                v.phase2 += (f * 1.49f) * dt * TWO_PI;
                v.lp += 0.09f * (n - v.lp);
                float brass = std::tanh((std::sin(v.phase1) + std::sin(v.phase2) * 0.7f) * 2.6f);
                out = (brass * 0.65f + v.lp * 0.9f) * env * 0.9f;
                break;
            }
            case SFX_BOSS_SLAM: {
                float env = std::exp(-u * 4.0f);
                v.phase1 += (145.0f * std::exp(-u * 5.5f) + 32.0f) * dt * TWO_PI;
                v.lp += 0.12f * (n - v.lp);
                out = (std::sin(v.phase1) * 0.95f + v.lp * 0.9f * std::exp(-u * 3.5f)) * env * 0.95f;
                break;
            }
            case SFX_WAVE_CLEAR: {
                float env = smoothstep(0.0f, 0.04f, u) * std::exp(-u * 2.6f);
                float fA = (u < 0.25f) ? 293.66f : (u < 0.5f ? 440.0f : 587.33f);
                v.phase1 += fA * dt * TWO_PI;
                v.phase2 += (fA * 1.5f) * dt * TWO_PI;
                out = (std::sin(v.phase1) * 0.5f + std::sin(v.phase2) * 0.28f) * env * 0.7f;
                break;
            }
            case SFX_LIGHTNING: {
                float env = std::exp(-u * 7.5f);
                float crack = (fastNoise(v.rng) > 0.3f ? n : n * 0.2f);
                v.phase1 += (900.0f - 700.0f * u) * v.pitch * dt * TWO_PI;
                out = (crack * 0.75f + std::sin(v.phase1) * 0.35f) * env * 0.75f;
                break;
            }
            case SFX_ORB_PICKUP: {
                float env = std::exp(-u * 8.0f);
                v.phase1 += (740.0f + 420.0f * u) * v.pitch * dt * TWO_PI;
                out = std::sin(v.phase1) * env * 0.42f;
                break;
            }
            case SFX_UI_HOVER: {
                float env = std::exp(-u * 18.0f);
                v.phase1 += 1046.5f * v.pitch * dt * TWO_PI;
                out = std::sin(v.phase1) * env * 0.25f;
                break;
            }
            case SFX_UI_CLICK: {
                float env = std::exp(-u * 14.0f);
                v.phase1 += (660.0f + 440.0f * (1.0f - u)) * dt * TWO_PI;
                out = (std::sin(v.phase1) * 0.45f + n * std::exp(-u * 35.0f) * 0.2f) * env * 0.5f;
                break;
            }
            case SFX_BOON_PICK: {
                float env = smoothstep(0.0f, 0.05f, u) * std::exp(-u * 3.0f);
                v.phase1 += 440.0f * dt * TWO_PI;
                v.phase2 += 587.33f * dt * TWO_PI;
                v.phase3 += 880.0f * dt * TWO_PI;
                out = (std::sin(v.phase1) * 0.35f + std::sin(v.phase2) * 0.35f + std::sin(v.phase3) * 0.3f) * env * 0.75f;
                break;
            }
            default: break;
        }
        return out * v.vol;
    }

    void renderBGM(float dt, float& outL, float& outR) {
        // 132 BPM, 16th-note step sequencer in D Phrygian Dominant (dark cyber-samurai vibe)
        constexpr double STEP_DUR = 60.0 / 132.0 / 4.0;
        float targetInt = bgmIntensity.load(std::memory_order_relaxed);
        bgmSmoothInt += (targetInt - bgmSmoothInt) * dt * 2.5f;

        float ts = clampf(timeScale.load(std::memory_order_relaxed), 0.25f, 1.0f);
        bgmSmoothMuffle += (ts - bgmSmoothMuffle) * dt * 8.0f;

        bgmTime += dt;
        stepAccum += dt * (0.65 + 0.35 * (double)bgmSmoothMuffle);

        // D Phrygian Dominant notes (Hz)
        // D2=73.42, Eb2=77.78, F#2=92.50, G2=98.00, A2=110.00, Bb2=116.54, C3=130.81
        static constexpr float bassNotes[16] = {
            73.42f, 73.42f, 77.78f, 73.42f,
            73.42f, 92.50f, 98.00f, 77.78f,
            73.42f, 73.42f, 110.0f, 98.00f,
            92.50f, 77.78f, 73.42f, 65.41f
        };
        static constexpr float arpNotes[16] = {
            293.66f, 311.13f, 369.99f, 440.00f,
            587.33f, 440.00f, 369.99f, 311.13f,
            293.66f, 369.99f, 440.00f, 466.16f,
            587.33f, 466.16f, 440.00f, 369.99f
        };
        static constexpr float leadNotes[32] = {
            587.33f, 0, 0, 622.25f, 587.33f, 0, 440.0f, 0,
            466.16f, 0, 440.0f, 369.99f, 440.0f, 0, 0, 0,
            587.33f, 0, 739.99f, 0, 880.0f, 0, 739.99f, 622.25f,
            587.33f, 0, 466.16f, 440.0f, 369.99f, 0, 293.66f, 0
        };

        if (stepAccum >= STEP_DUR) {
            stepAccum -= STEP_DUR;
            int s16 = bgmStep & 15;
            int s32 = bgmStep & 31;

            // Combat kick
            if (bgmSmoothInt > 0.12f) {
                if (s16 == 0 || s16 == 4 || s16 == 8 || s16 == 12 || (bgmSmoothInt > 0.55f && s16 == 14)) {
                    kickEnv = 1.0f;
                    kickPhase = 0.0f;
                }
                bassFreq = bassNotes[s16];
                bassEnv = (s16 % 2 == 0) ? 1.0f : 0.65f;
            }
            // Snare & Hats at mid+ intensity
            if (bgmSmoothInt > 0.30f) {
                if (s16 == 4 || s16 == 12) snareEnv = 1.0f;
                hatEnv = (s16 % 2 == 1) ? 0.85f : 0.35f;
            }
            // Driving dark arp at high intensity / Style A+
            if (bgmSmoothInt > 0.52f) {
                arpFreq = arpNotes[s16];
                arpEnv = 1.0f;
            }
            // Epic lead at SSS / Boss / Overdrive
            if (bgmSmoothInt > 0.76f && leadNotes[s32] > 0.0f) {
                leadFreq = leadNotes[s32];
                leadEnv = 1.0f;
            }
            bgmStep = (bgmStep + 1) & 63;
        }

        // Layer 0: Atmospheric dark drone pad (D2 + A2 + F#3 subtle detune)
        padP1 += 73.42f * dt * TWO_PI;
        padP2 += 110.25f * dt * TWO_PI;
        padP3 += 184.70f * dt * TWO_PI;
        float padMod = 0.55f + 0.45f * std::sin((float)bgmTime * 0.45f);
        float padL = (std::sin(padP1) * 0.42f + std::sin(padP2) * 0.25f + std::sin(padP3) * 0.14f * padMod) * 0.24f;
        float padR = (std::sin(padP1 + 0.4f) * 0.42f + std::sin(padP2 + 1.1f) * 0.25f + std::sin(padP3 + 0.7f) * 0.14f * padMod) * 0.24f;

        // Kick
        float kick = 0.0f;
        if (kickEnv > 0.001f) {
            float kf = 42.0f + 125.0f * kickEnv * kickEnv;
            kickPhase += kf * dt * TWO_PI;
            kick = std::sin(kickPhase) * kickEnv * 0.42f * clampf(bgmSmoothInt * 2.5f, 0.0f, 1.0f);
            kickEnv *= std::exp(-dt * 16.0f);
        }

        // Bass (gritty dark saw-square blend)
        float bass = 0.0f;
        if (bassEnv > 0.001f && bgmSmoothInt > 0.10f) {
            bassPhase += bassFreq * dt;
            if (bassPhase > 1.0f) bassPhase -= 1.0f;
            float saw = (bassPhase * 2.0f - 1.0f);
            float sub = std::sin(bassPhase * TWO_PI);
            bass = std::tanh((saw * 0.55f + sub * 0.75f) * 1.4f) * bassEnv * 0.28f * clampf((bgmSmoothInt - 0.1f) * 2.0f, 0.0f, 1.0f);
            bassEnv *= std::exp(-dt * 11.0f);
        }

        // Snare & Hat
        float perc = 0.0f;
        float n = fastNoise(audioSeed);
        if (snareEnv > 0.001f) {
            float sGain = clampf((bgmSmoothInt - 0.25f) * 2.5f, 0.0f, 1.0f);
            perc += (n * 0.55f + std::sin((float)bgmTime * 190.0f * TWO_PI) * 0.3f) * snareEnv * 0.24f * sGain;
            snareEnv *= std::exp(-dt * 22.0f);
        }
        if (hatEnv > 0.001f) {
            float hGain = clampf((bgmSmoothInt - 0.30f) * 2.5f, 0.0f, 1.0f);
            perc += n * hatEnv * 0.08f * hGain;
            hatEnv *= std::exp(-dt * 55.0f);
        }

        // Arpeggiator
        float arpL = 0.0f, arpR = 0.0f;
        if (arpEnv > 0.001f && bgmSmoothInt > 0.50f) {
            arpPhase += arpFreq * dt;
            if (arpPhase > 1.0f) arpPhase -= 1.0f;
            float aWave = (arpPhase < 0.35f ? 0.8f : -0.8f) * 0.5f + std::sin(arpPhase * TWO_PI) * 0.5f;
            float aGain = clampf((bgmSmoothInt - 0.50f) * 3.0f, 0.0f, 1.0f) * arpEnv * 0.16f;
            float pan = 0.5f + 0.35f * std::sin((float)bgmTime * 3.0f);
            arpL = aWave * aGain * (1.0f - pan);
            arpR = aWave * aGain * pan;
            arpEnv *= std::exp(-dt * 14.0f);
        }

        // Lead
        float lead = 0.0f;
        if (leadEnv > 0.001f && bgmSmoothInt > 0.72f) {
            leadPhase += leadFreq * dt;
            if (leadPhase > 1.0f) leadPhase -= 1.0f;
            float lWave = std::tanh((leadPhase * 2.0f - 1.0f) * 1.9f);
            float lGain = clampf((bgmSmoothInt - 0.72f) * 3.5f, 0.0f, 1.0f) * leadEnv * 0.15f;
            lead = lWave * lGain;
            leadEnv *= std::exp(-dt * 6.0f);
        }

        float rawL = padL + kick + bass + perc * 0.9f + arpL + lead * 0.85f;
        float rawR = padR + kick + bass + perc * 1.1f + arpR + lead * 1.0f;

        // Low-pass filter during slow-motion
        float cut = lerpf(0.06f, 0.95f, bgmSmoothMuffle * bgmSmoothMuffle);
        bgmLP_L += cut * (rawL - bgmLP_L);
        bgmLP_R += cut * (rawR - bgmLP_R);

        float bv = bgmVolume.load(std::memory_order_relaxed);
        outL = bgmLP_L * bv;
        outR = bgmLP_R * bv;
    }

    void fillBuffer(int16_t* dst) {
        // Drain sound command queue
        uint32_t r = qRead.load(std::memory_order_relaxed);
        uint32_t w = qWrite.load(std::memory_order_acquire);
        while (r != w) {
            spawnVoice(queue[r]);
            r = (r + 1) & (QUEUE_SIZE - 1);
        }
        qRead.store(r, std::memory_order_release);

        bool isMuted = muted.load(std::memory_order_relaxed);
        float mVol = isMuted ? 0.0f : masterVolume.load(std::memory_order_relaxed);
        constexpr float dt = 1.0f / (float)SAMPLE_RATE;

        for (int i = 0; i < BUFFER_SAMPLES; ++i) {
            float L = 0.0f, R = 0.0f;
            renderBGM(dt, L, R);

            for (int v = 0; v < MAX_VOICES; ++v) {
                if (!voices[v].active) continue;
                float s = renderVoice(voices[v], dt);
                L += s * voices[v].panL;
                R += s * voices[v].panR;
            }

            // Soft limiter (prevents harsh digital clipping)
            L = std::tanh(L * mVol) * 32000.0f;
            R = std::tanh(R * mVol) * 32000.0f;
            dst[i * 2 + 0] = (int16_t)clampf(L, -32767.0f, 32767.0f);
            dst[i * 2 + 1] = (int16_t)clampf(R, -32767.0f, 32767.0f);
        }
    }

    void threadLoop() {
        while (running.load()) {
            bool wroteAny = false;
            for (int i = 0; i < NUM_BUFFERS; ++i) {
                if (headers[i].dwFlags & WHDR_DONE) {
                    fillBuffer(buffers[i]);
                    waveOutWrite(hWaveOut, &headers[i], sizeof(WAVEHDR));
                    wroteAny = true;
                }
            }
            if (!wroteAny) {
                WaitForSingleObject(doneEvent, 15);
            }
        }
    }
};
