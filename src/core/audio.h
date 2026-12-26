#pragma once
// Audio engine (M0.26): WAV sound effects / voices through SDL2 mixing,
// MIDI music through Windows MCI (sequencer), matching the original game:
//  - Effect.mkf  : 8-bit mono 22050 Hz WAV effects
//  - Speaking.mkf: 8-bit mono WAV voice lines (mostly 22050 Hz)
//  - Music       : Rich08/Rich16..22.mid background rotation, midi01..16 themes
#include <SDL.h>

#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "mkf.h"

namespace r4 {

class Audio {
public:
    Audio();
    ~Audio();

    // effectArchive may be nullptr (sfx disabled). `gameDir` is used for MIDI files.
    bool init(const MkfArchive *effectArchive, const MkfArchive *speakingArchive, const std::string &gameDir);
    void shutdown();

    // Call once per frame (polls MCI music status and advances tracks).
    void pump();

    // ---- sound effects (Effect.mkf index) ----
    void playSfx(int effectId);
    void setLoopSfx(int effectId, bool on);
    void stopAllSfx();
    bool sfxReady() const { return m_audioDevice != 0; }

    // ---- voice lines (Speaking.mkf index) ----
    void playVoice(int speakingId);
    void stopVoice();
    bool voiceBusy();

    // ---- music ----
    // Background rotation: index 1..8 -> Rich08.mid, Rich16..Rich22.mid. 0 = keep current.
    void playBackground(int index);
    // Theme 0 = none (resume background); 1..16 -> midi01..13, midi14-1, midi15, midi16 (looping).
    void setTheme(int themeId);
    // Stop both the current MIDI theme/background and any queued background.
    void stopMusic();
    int backgroundIndex() const { return m_bgIndex; }
    int theme() const { return m_theme; }
    // -- M0.36 選項音量（0..4，對應原版 RICH4.CFG 欄位 +2/+3） --
    void setMusicVolume(int level);
    void setSfxVolume(int level);
    int musicVolume() const { return m_musicVol; }
    int sfxVolume() const { return m_sfxVol; }
    bool musicEnabled() const { return m_musicTried; }
    // Test hooks: 1 if the WAV decodes.
    int probeEffect(int id);
    int probeVoice(int id);

private:
    struct Wave {
        std::vector<int16_t> samples; // mono
        int rate = 22050;
    };
    struct Voice {
        int key = 0; // >0: effect id, -1: voice line
        std::shared_ptr<const Wave> wave;
        double pos = 0.0;
        bool loop = false;
        float gain = 1.0f;
    };

    static void SDLCALL mixCallback(void *userdata, Uint8 *stream, int len);
    void mix(Uint8 *stream, int len);

    std::shared_ptr<const Wave> loadWave(const MkfArchive *archive, int id,
                                         std::map<int, std::shared_ptr<const Wave>> &cache);
    void startVoice(int key, const std::shared_ptr<const Wave> &wave, bool loop, float gain);
    bool startMusicFile(const std::wstring &path);
    void stopMusicFile();
    void applyMusicVolume();
    bool startCurrentMusic();
    std::wstring backgroundFile(int index) const;
    std::wstring themeFile(int index) const;
    std::wstring musicDirectory() const;
    std::wstring musicName(const wchar_t *semantic, const wchar_t *legacy) const;

    const MkfArchive *m_effectArchive = nullptr;
    const MkfArchive *m_speakingArchive = nullptr;
    std::string m_gameDir;

    std::map<int, std::shared_ptr<const Wave>> m_effectWaves;
    std::map<int, std::shared_ptr<const Wave>> m_voiceWaves;

    std::mutex m_mutex;
    std::vector<Voice> m_voices;

    SDL_AudioDeviceID m_audioDevice = 0;
    int m_outRate = 44100;
    int m_outChannels = 2;

    // MCI state.
    bool m_musicTried = false;
    bool m_musicOpen = false;
    bool m_bgWanted = false;
    int m_bgIndex = 0;
    int m_theme = 0;
    int m_failSkip = 0;
    int m_musicVol = 4;
    int m_sfxVol = 4;
    float m_sfxGain = 1.0f;
    bool m_musicBaseKnown = false;
    DWORD m_musicBaseVolume = 0;
};

} // namespace r4
