// ff-audio1x: 소리 분류가 없는 기본판에서 SoundCatalog 대신 쓰는 최소 구현 (빌드 옵션 FFBGM_SOUND_LAB 이 꺼졌을 때).
// 사용자 분류·볼륨·나온 소리 목록·분류 파일은 없다. 분류 상수와 볼륨 배율 식만 1배속 코드와 함께 쓴다.
// Active() 가 항상 false 라 1배속 코드는 늘 자동 판단을 쓴다.
#pragma once

#include <cmath>
#include <cstdint>
#include <string>

class SoundCatalog {
public:
    enum Kind {
        Kind_Unknown = -2,
        Kind_Auto = -1,
        Kind_None = 0,
        Kind_Bgm = 1,
        Kind_Jingle = 2,
        Kind_Cutscene = 3,
        Kind_Sfx = 4,
    };
    enum Type {
        Type_Song = 0,
        Type_Cry = 1,
        Type_Other = 2,
        Type_Sfx = 3,
    };
    static constexpr int kMaxVolume = 200;
    // 사람이 듣는 크기에 맞춘 배율 (SoundCatalog 와 같은 식, 효과음 볼륨에도 쓴다)
    static float PerceivedGain(float percent) {
        return percent <= 0.0f ? 0.0f : std::pow(percent / 100.0f, 1.661f);
    }
    static std::string DefaultStorageDir() { return std::string(); }
    void SetStorageDir(const std::string&) {}
    void SetGame(const std::string&, const std::string&) {}
    bool Active() const { return false; }
    uint32_t UserVersion() const { return 0; }
    void NoteSeen(const std::string&, int, const std::string&, int, int* kind, int* volume) {
        if (kind) *kind = Kind_Auto;
        if (volume) *volume = 100;
    }
    void Lookup(const std::string&, int* kind, int* volume) const {
        if (kind) *kind = Kind_Auto;
        if (volume) *volume = 100;
    }
    bool Collecting() const { return false; }
};
