// Audio engine implementation (M0.26).
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <mmsystem.h>

#include "core/audio.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace r4 {

static std::wstring utf8ToWide(const std::string &s) {
    if (s.empty()) return std::wstring();
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
    if (n <= 1) return std::wstring();
    std::wstring w((size_t)(n - 1), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, &w[0], n - 1);
    return w;
}

Audio::Audio() = default;
Audio::~Audio() { shutdown(); }

bool Audio::init(const MkfArchive *effectArchive, const MkfArchive *speakingArchive, const std::string &gameDir) {
    shutdown();
    m_effectArchive = effectArchive;
    m_speakingArchive = speakingArchive;
    m_gameDir = gameDir;
    m_musicTried = true;

    if (SDL_InitSubSystem(SDL_INIT_AUDIO) == 0) {
        SDL_AudioSpec want{};
        want.freq = 44100;
        want.format = AUDIO_S16SYS;
        want.channels = 2;
        want.samples = 1024;
        want.callback = &Audio::mixCallback;
        want.userdata = this;
        SDL_AudioSpec have{};
        SDL_AudioDeviceID dev = SDL_OpenAudioDevice(nullptr, 0, &want, &have,
                                                    SDL_AUDIO_ALLOW_FREQUENCY_CHANGE |
                                                        SDL_AUDIO_ALLOW_CHANNELS_CHANGE |
                                                        SDL_AUDIO_ALLOW_SAMPLES_CHANGE);
        if (dev != 0) {
            m_audioDevice = dev;
            m_outRate = have.freq > 0 ? have.freq : 44100;
            m_outChannels = have.channels > 0 ? std::min<int>((int)have.channels, 2) : 2;
            SDL_PauseAudioDevice(dev, 0);
        } else {
            SDL_QuitSubSystem(SDL_INIT_AUDIO);
        }
    }
    return true;
}

void Audio::shutdown() {
    {
        std::lock_guard<std::mutex> lk(m_mutex);
        m_voices.clear();
    }
    if (m_audioDevice != 0) {
        SDL_PauseAudioDevice(m_audioDevice, 1);
        SDL_CloseAudioDevice(m_audioDevice);
        m_audioDevice = 0;
        SDL_QuitSubSystem(SDL_INIT_AUDIO);
    }
    stopMusicFile();
    m_effectWaves.clear();
    m_voiceWaves.clear();
    m_bgWanted = false;
    m_bgIndex = 0;
    m_theme = 0;
    m_effectArchive = nullptr;
    m_speakingArchive = nullptr;
}

std::shared_ptr<const Audio::Wave>
Audio::loadWave(const MkfArchive *archive, int id, std::map<int, std::shared_ptr<const Wave>> &cache) {
    if (!archive || id < 0 || id >= archive->resourceCount()) return nullptr;
    auto it = cache.find(id);
    if (it != cache.end()) return it->second;
    std::vector<uint8_t> bytes;
    std::shared_ptr<Wave> wave;
    if (archive->readResource(id, bytes) && bytes.size() >= 44 && std::memcmp(bytes.data(), "RIFF", 4) == 0 &&
        std::memcmp(bytes.data() + 8, "WAVE", 4) == 0) {
        size_t pos = 12;
        int fmtTag = 0, channels = 0, bits = 0, rate = 0;
        const uint8_t *data = nullptr;
        size_t dataSize = 0;
        while (pos + 8 <= bytes.size()) {
            uint32_t sz = 0;
            std::memcpy(&sz, bytes.data() + pos + 4, 4);
            const uint8_t *chunk = bytes.data() + pos + 8;
            size_t avail = bytes.size() - (pos + 8);
            if (std::memcmp(bytes.data() + pos, "fmt ", 4) == 0 && sz >= 16 && avail >= 16) {
                uint16_t tag = 0, ch = 0, ba = 0, bp = 0;
                uint32_t sr = 0;
                std::memcpy(&tag, chunk + 0, 2);
                std::memcpy(&ch, chunk + 2, 2);
                std::memcpy(&sr, chunk + 4, 4);
                std::memcpy(&ba, chunk + 12, 2);
                std::memcpy(&bp, chunk + 14, 2);
                (void)ba;
                fmtTag = tag;
                channels = ch;
                rate = (int)sr;
                bits = bp;
            } else if (std::memcmp(bytes.data() + pos, "data", 4) == 0) {
                data = chunk;
                dataSize = std::min<size_t>(sz, avail);
            }
            pos += 8 + (size_t)sz + ((size_t)sz & 1u);
        }
        if (data && fmtTag == 1 && channels >= 1 && channels <= 2 && (bits == 8 || bits == 16) && dataSize > 0) {
            wave = std::make_shared<Wave>();
            wave->rate = rate > 0 ? rate : 22050;
            int bps = bits / 8;
            size_t frameBytes = (size_t)(channels * bps);
            size_t frames = dataSize / frameBytes;
            wave->samples.reserve(frames);
            for (size_t f = 0; f < frames; ++f) {
                int sum = 0;
                for (int c = 0; c < channels; ++c) {
                    const uint8_t *p = data + f * frameBytes + (size_t)(c * bps);
                    if (bits == 8) {
                        sum += ((int)p[0] - 128) << 8;
                    } else {
                        int16_t v = 0;
                        std::memcpy(&v, p, 2);
                        sum += v;
                    }
                }
                wave->samples.push_back((int16_t)(sum / channels));
            }
        }
    }
    std::shared_ptr<const Wave> result = wave;
    cache[id] = result;
    return result;
}

void Audio::startVoice(int key, const std::shared_ptr<const Wave> &wave, bool loop, float gain) {
    if (!wave || wave->samples.empty()) return;
    std::lock_guard<std::mutex> lk(m_mutex);
    m_voices.erase(std::remove_if(m_voices.begin(), m_voices.end(), [key](const Voice &v) { return v.key == key; }),
                   m_voices.end());
    Voice v;
    v.key = key;
    v.wave = wave;
    v.pos = 0.0;
    v.loop = loop;
    v.gain = gain;
    m_voices.push_back(v);
}

void Audio::playSfx(int effectId) {
    if (m_audioDevice == 0 || !m_effectArchive) return;
    auto wave = loadWave(m_effectArchive, effectId, m_effectWaves);
    if (!wave) return;
    std::lock_guard<std::mutex> lk(m_mutex);
    // Restart a non-looping effect of the same id; keep any looping instance alone.
    m_voices.erase(std::remove_if(m_voices.begin(), m_voices.end(),
                                  [effectId](const Voice &v) { return v.key == effectId && !v.loop; }),
                   m_voices.end());
    Voice v;
    v.key = effectId;
    v.wave = wave;
    v.loop = false;
    v.gain = 0.7f;
    m_voices.push_back(v);
}

void Audio::setLoopSfx(int effectId, bool on) {
    if (!m_effectArchive || effectId < 0) return;
    if (!on) {
        std::lock_guard<std::mutex> lk(m_mutex);
        m_voices.erase(std::remove_if(m_voices.begin(), m_voices.end(),
                                      [effectId](const Voice &v) { return v.key == effectId && v.loop; }),
                       m_voices.end());
        return;
    }
    if (m_audioDevice == 0) return;
    auto wave = loadWave(m_effectArchive, effectId, m_effectWaves);
    if (!wave) return;
    std::lock_guard<std::mutex> lk(m_mutex);
    for (const auto &v : m_voices)
        if (v.key == effectId && v.loop) return;
    Voice v;
    v.key = effectId;
    v.wave = wave;
    v.loop = true;
    v.gain = 0.6f;
    m_voices.push_back(v);
}

void Audio::stopAllSfx() {
    std::lock_guard<std::mutex> lk(m_mutex);
    m_voices.erase(std::remove_if(m_voices.begin(), m_voices.end(), [](const Voice &v) { return v.key >= 0; }),
                   m_voices.end());
}

void Audio::playVoice(int speakingId) {
    if (m_audioDevice == 0 || !m_speakingArchive) return;
    auto wave = loadWave(m_speakingArchive, speakingId, m_voiceWaves);
    if (!wave) return;
    startVoice(-1, wave, false, 0.8f);
}

void Audio::stopVoice() {
    std::lock_guard<std::mutex> lk(m_mutex);
    m_voices.erase(std::remove_if(m_voices.begin(), m_voices.end(), [](const Voice &v) { return v.key < 0; }),
                   m_voices.end());
}

bool Audio::voiceBusy() {
    std::lock_guard<std::mutex> lk(m_mutex);
    for (const auto &v : m_voices) {
        if (v.key < 0 && v.wave && v.pos < (double)v.wave->samples.size()) return true;
    }
    return false;
}

void Audio::mix(Uint8 *stream, int len) {
    SDL_memset(stream, 0, (size_t)len);
    if (len <= 0 || m_outChannels <= 0) return;
    int16_t *out = reinterpret_cast<int16_t *>(stream);
    int frames = len / (int)(sizeof(int16_t) * (size_t)m_outChannels);
    if (frames <= 0) return;
    std::lock_guard<std::mutex> lk(m_mutex);
    for (auto &v : m_voices) {
        if (!v.wave || v.wave->samples.empty()) continue;
        const std::vector<int16_t> &s = v.wave->samples;
        const double n = (double)s.size();
        const double step = (double)v.wave->rate / (double)m_outRate;
        double pos = v.pos;
        bool done = false;
        for (int i = 0; i < frames; ++i) {
            if (pos >= n) {
                if (v.loop) {
                    pos = std::fmod(pos, n);
                } else {
                    done = true;
                    break;
                }
            }
            size_t i0 = (size_t)pos;
            double frac = pos - (double)i0;
            size_t i1 = i0 + 1 < s.size() ? i0 + 1 : (v.loop ? 0 : i0);
            float smp = ((float)s[i0] * (float)(1.0 - frac) + (float)s[i1] * (float)frac) * v.gain * m_sfxGain;
            int base = i * m_outChannels;
            for (int c = 0; c < m_outChannels; ++c) {
                int val = (int)out[base + c] + (int)smp;
                if (val > 32767) val = 32767;
                if (val < -32768) val = -32768;
                out[base + c] = (int16_t)val;
            }
            pos += step;
        }
        v.pos = done ? n : pos;
    }
    m_voices.erase(std::remove_if(m_voices.begin(), m_voices.end(),
                                  [](const Voice &v) {
                                      return !v.wave || v.wave->samples.empty() ||
                                             (!v.loop && v.pos >= (double)v.wave->samples.size());
                                  }),
                   m_voices.end());
}

void SDLCALL Audio::mixCallback(void *userdata, Uint8 *stream, int len) {
    static_cast<Audio *>(userdata)->mix(stream, len);
}

// ---- music (MCI sequencer) ----

std::wstring Audio::backgroundFile(int index) const {
    static const wchar_t *legacy[9] = {L"",         L"Rich08.mid", L"Rich16.mid", L"Rich17.mid", L"Rich18.mid",
                                       L"Rich19.mid", L"Rich20.mid", L"Rich21.mid", L"Rich22.mid"};
    static const wchar_t *semantic[9] = {
        L"", L"bg_01_rich08.mid", L"bg_02_rich16.mid", L"bg_03_rich17.mid", L"bg_04_rich18.mid",
        L"bg_05_rich19.mid", L"bg_06_rich20.mid", L"bg_07_rich21.mid", L"bg_08_rich22.mid"};
    if (index < 1 || index > 8) index = 1;
    return musicDirectory() + L"\\" + musicName(semantic[index], legacy[index]);
}

std::wstring Audio::themeFile(int index) const {
    static const wchar_t *semantic[18] = {
        L"", L"theme_01_title.mid", L"theme_02_new_game_setup.mid", L"theme_03_bankrupt.mid",
        L"theme_04_unused.mid", L"theme_05_bank.mid", L"theme_06_auction.mid",
        L"theme_07_shop_lottery_end.mid", L"theme_08_magic_house.mid", L"theme_09_lottery_draw.mid",
        L"theme_10_monthly_interest.mid", L"theme_11_minigame_gift.mid",
        L"theme_12_minigame_balloon.mid", L"theme_13_minigame_penguin.mid",
        L"theme_14_christmas.mid", L"theme_15_new_year.mid", L"theme_16_prison_visit.mid",
        L"theme_17_hospital_visit.mid"};
    wchar_t legacy[32];
    if (index == 14) {
        wcscpy(legacy, L"midi14-1.mid");
    } else if (index == 15) {
        wcscpy(legacy, L"midi14-2.mid");
    } else if (index >= 16) {
        swprintf(legacy, 32, L"midi%02d.mid", index - 1);
    } else {
        swprintf(legacy, 32, L"midi%02d.mid", index);
    }
    const wchar_t *newName = (index >= 1 && index <= 17) ? semantic[index] : legacy;
    return musicDirectory() + L"\\" + musicName(newName, legacy);
}

std::wstring Audio::musicDirectory() const {
    const std::wstring root = utf8ToWide(m_gameDir);
    const std::wstring semanticDir = root + L"\\audio\\midi";
    const DWORD attr = GetFileAttributesW(semanticDir.c_str());
    if (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY)) return semanticDir;
    return root;
}

std::wstring Audio::musicName(const wchar_t *semantic, const wchar_t *legacy) const {
    const std::wstring root = utf8ToWide(m_gameDir);
    const std::wstring semanticPath = root + L"\\audio\\midi\\" + semantic;
    const DWORD attr = GetFileAttributesW(semanticPath.c_str());
    if (attr != INVALID_FILE_ATTRIBUTES) return semantic;
    return legacy;
}

void Audio::stopMusicFile() {
    if (m_musicOpen) {
        mciSendStringW(L"stop r4music", nullptr, 0, nullptr);
        mciSendStringW(L"close r4music", nullptr, 0, nullptr);
        m_musicOpen = false;
    }
}

void Audio::stopMusic() {
    m_bgWanted = false;
    m_bgIndex = 0;
    m_theme = 0;
    m_failSkip = 0;
    stopMusicFile();
}

bool Audio::startMusicFile(const std::wstring &path) {
    stopMusicFile();
    std::wstring cmd = L"open \"" + path + L"\" type sequencer alias r4music";
    if (mciSendStringW(cmd.c_str(), nullptr, 0, nullptr) != 0) return false;
    m_musicOpen = true;
    applyMusicVolume();
    if (mciSendStringW(L"play r4music", nullptr, 0, nullptr) != 0) {
        stopMusicFile();
        return false;
    }
    return true;
}

void Audio::applyMusicVolume() {
    if (!m_musicOpen) return;
    // 原版 fcn_004545ba / fcn_0045497b：MCI 的 setaudio 对 sequencer 并不可靠，
    // 在初始化时读取系统 MIDI 设备音量 V 并建立档位表，之后每次操作只写表值。
    // 档位 0..4 为 0、0.6V、0.8V、0.9V、1.0V（左右声道分别按原版整除计算）。
    MCIDEVICEID dev = mciGetDeviceIDW(L"r4music");
    HMIDIOUT h = (HMIDIOUT)(UINT_PTR)dev;
    DWORD cur = 0;
    if (!m_musicBaseKnown) {
        if (!h || midiOutGetVolume(h, &cur) != MMSYSERR_NOERROR) return;
        m_musicBaseVolume = cur;
        m_musicBaseKnown = true;
    }
    const DWORD vl = m_musicBaseVolume & 0xffffu, vr = (m_musicBaseVolume >> 16) & 0xffffu;
    static const unsigned int kNum[5] = {0, 6, 8, 9, 10};
    static const unsigned int kDen[5] = {1, 10, 10, 10, 10};
    const int level = std::clamp(m_musicVol, 0, 4);
    const DWORD nl = (vl / kDen[level]) * kNum[level];
    const DWORD nr = (vr / kDen[level]) * kNum[level];
    if (!h) return;
    midiOutSetVolume(h, (nl & 0xffffu) | ((nr & 0xffffu) << 16));
}

void Audio::setMusicVolume(int level) {
    m_musicVol = std::clamp(level, 0, 4);
    applyMusicVolume();
}

void Audio::setSfxVolume(int level) {
    m_sfxVol = std::clamp(level, 0, 4);
    // 原版 DirectSound 音量表（-10000/-2000/-1000/-500/0，单位 1/100 dB）。
    static const float kGain[5] = {0.0f, 0.1f, 0.31623f, 0.56234f, 1.0f};
    m_sfxGain = kGain[m_sfxVol];
}

bool Audio::startCurrentMusic() {
    if (m_failSkip > 0) return false;
    if (m_theme > 0) {
        if (!startMusicFile(themeFile(m_theme))) {
            m_failSkip = 120;
            return false;
        }
        return true;
    }
    if (m_bgWanted && m_bgIndex >= 1) {
        if (!startMusicFile(backgroundFile(m_bgIndex))) {
            m_failSkip = 120;
            return false;
        }
        return true;
    }
    stopMusicFile();
    return false;
}

void Audio::playBackground(int index) {
    if (index <= 0) index = m_bgIndex > 0 ? m_bgIndex : 1;
    if (index > 8) index = 8;
    if (m_bgWanted && m_bgIndex == index && m_theme == 0 && m_musicOpen) return;
    m_failSkip = 0;
    m_bgWanted = true;
    m_bgIndex = index;
    if (m_theme == 0) startCurrentMusic();
}

void Audio::setTheme(int themeId) {
    if (themeId < 0) themeId = 0;
    if (themeId > 17) themeId = 0;
    if (m_theme == themeId && (m_musicOpen || m_failSkip > 0)) {
        if (m_theme == 0 && !m_bgWanted) stopMusicFile();
        return;
    }
    m_failSkip = 0;
    m_theme = themeId;
    if (m_theme == 0 && !m_bgWanted) {
        stopMusicFile();
        return;
    }
    startCurrentMusic();
}

int Audio::probeEffect(int id) {
    auto w = loadWave(m_effectArchive, id, m_effectWaves);
    return (w && !w->samples.empty()) ? 1 : 0;
}

int Audio::probeVoice(int id) {
    auto w = loadWave(m_speakingArchive, id, m_voiceWaves);
    return (w && !w->samples.empty()) ? 1 : 0;
}

void Audio::pump() {
    if (!m_musicTried) return;
    if (m_failSkip > 0) {
        --m_failSkip;
        return;
    }
    if (m_musicOpen) {
        wchar_t buf[32] = {};
        MCIERROR e = mciSendStringW(L"status r4music mode", buf, 32, nullptr);
        if (e != 0) {
            m_musicOpen = false;
            startCurrentMusic();
            return;
        }
        if (wcscmp(buf, L"playing") == 0) return;
        if (wcscmp(buf, L"paused") == 0) {
            mciSendStringW(L"resume r4music", nullptr, 0, nullptr);
            return;
        }
        // stopped: loop themes, rotate background tracks
        if (m_theme == 0) m_bgIndex = (m_bgIndex >= 1 && m_bgIndex < 8) ? m_bgIndex + 1 : 1;
        startCurrentMusic();
    } else if (m_theme > 0 || m_bgWanted) {
        startCurrentMusic();
    }
}

} // namespace r4
