/* ff-bgm1x: GB/GBC 게임용 BGM 1배속 유지. (mGBA 판 GbDriverBgm 을 VBA-M 에 옮긴 것: 원본 코어는 GbMainCore 로 접근)
 * 원본 코어가 재생 중인 곡·효과음 번호를 읽어, 게임 사운드 엔진을 옮긴 자체 재생기(GscPlayer)로
 * 실시간 1배속으로 낸다. 원본 코어의 음악 채널은 하드웨어 채널 단위로 무음 처리한다.
 * 사운드 엔진마다 다른 정보(진입점, 곡 번호 위치, 채널 구조)는 엔진별 프로필로 ROM 에서 찾는다. */
#pragma once

#include <atomic>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "gb_driver_generic.h"
#include "gsc_player.h"
#ifdef FFBGM_SOUND_LAB
#include "sound_catalog.h"
#else
#include "sound_catalog_lite.h"  // ff-audio1x: 기본 코어에는 소리 분류가 없다
#endif

namespace QGBA {

// 원본(게임이 돌고 있는) 코어 접근: 메모리 읽기와, 하드웨어 채널 무음 처리
struct GbMainCore {
	virtual ~GbMainCore() = default;
	virtual uint8_t r8(uint16_t address) = 0;
	// WRAM 뱅크 1 기준으로 읽는다 (D000~DFFF 는 CGB 에서 뱅크가 바뀌므로)
	virtual uint8_t r8Bank1(uint16_t address) { return r8(address); }
	// 비트 i = 채널 i+1 을 출력에서 끈다 (게임 메모리·진행은 그대로)
	virtual void setChannelsDisabled(uint8_t mask) = 0;
	// 채널 ch(0~3) 의 볼륨 배율 (256 = 그대로). 소리 분류 창에서 원본 그대로 나오는 소리의 볼륨
	virtual void setChannelGain(int ch, int q8) { (void) ch; (void) q8; }
	// 엔진에 상관없는 방식(GbDriverGeneric)용: 지금 원본 상태. WRAM 32KB(뱅크 순서, DMG 는 앞 8KB)·HRAM·IE,
	// IO 레지스터 FF00~FF7F, 지금 롬 뱅크·WRAM 뱅크. 못 주는 코어는 false
	virtual bool readGenericState(GbRamImage& ram, std::array<uint8_t, 0x80>& io, int& romBank, int& wramBank) {
		(void) ram; (void) io; (void) romBank; (void) wramBank;
		return false;
	}
	// 상태 불러오기·되감기를 알아보는 프레임 번호 (모르면 0: 이어진 것으로 본다)
	virtual uint32_t frameCounter() { return 0; }
	// 이번 프레임에 원본 코어가 실제로 돈 길이 (4.19MHz 사이클). 화면을 끄고 켜는 장면 전환에서는 보통 프레임과 다르다
	virtual double frameCycles() { return 70224.0; }
};

struct GbDriverProfile {
	std::string engine;          // 감지된 엔진 이름
	uint16_t playMusic = 0;      // 곡 시작 루틴 (bank 0, DE = 곡 번호)
	uint16_t updateSound = 0;    // 프레임마다 부르는 갱신 루틴 (bank 0)
	uint16_t musicId = 0;        // 현재 곡 번호가 있는 RAM (16비트)
	uint16_t channelBase = 0;    // 채널 구조체 배열 시작 RAM
	uint16_t channelStride = 0;  // 채널 구조체 크기
	uint16_t flagsOffset = 0;    // 채널 구조체 안의 on/off 플래그 위치
	uint8_t onMask = 0;          // on 비트
	int sfxChannelStart = 4;     // 효과음 채널 번호 시작 (하드웨어 채널 i 는 sfxChannelStart + i)
	uint16_t driverRam = 0xDE00; // 숨겨진 코어에 넣는 호출 프로그램 위치 (게임 코드가 돌지 않으므로 비어 있음)
	uint16_t stackTop = 0xDFF0;
	// 효과음 (없으면 playSfx = 0: 효과음 1배속을 하지 않는다)
	uint16_t playSfx = 0;        // 효과음 시작 루틴 (오디오 bank, DE = 효과음 번호)
	uint8_t sfxBank = 0;         // 그 bank
	uint8_t hRomBank = 0;        // 현재 bank 를 기억하는 HRAM (FF00 + 이 값)
	uint16_t curSfx = 0;         // 현재 효과음 번호 RAM (우선순위 판단용, 시작 루틴 전에 써 둔다)
	uint8_t cryFlag = 0;         // 채널 플래그: 울음소리 (대체하지 않는다)
	uint8_t addressOffset = 0;   // 채널 구조체 안의 현재 읽는 위치 (16비트)
	uint16_t optionsAddr = 0;    // 게임 설정 바이트(wOptions). 드라이버가 여기서 스테레오 비트를 읽는다 (0 이면 없음)
	GscTables tables;            // 자체 재생기(GscPlayer)가 쓰는 엔진 표
};

// 알려진 엔진 프로필들을 차례로 시도한다. 찾으면 true.
bool detectGbDriver(const std::vector<uint8_t>& rom, GbDriverProfile& out);

class GbDriverBgm {
public:
	GbDriverBgm(const std::vector<uint8_t>& rom, const GbDriverProfile& profile);
	// 엔진에 상관없는 방식: 게임 드라이버 코드를 자체 CPU 로 1배속 실행 (gb_driver_generic.h).
	// 원본 CPU 의 명령·인터럽트·메모리 쓰기를 tracer() 에 넘겨야 한다 (연결부가 코어 갈고리에서)
	explicit GbDriverBgm(const std::vector<uint8_t>& rom);
	bool generic() const { return m_generic; }
	GbDriverTracer* tracer() { return m_tracer.get(); }
	GbDriverLink* link() { return m_link.get(); }
	~GbDriverBgm();

	const GbDriverProfile& profile() const { return m_profile; }

	void onFrame(GbMainCore& core, bool enabled, bool sfx1x);  // 에뮬레이션 스레드
	// 소리 분류 (연결부가 가진 목록). 이름표: gbsong:<번호>, gbsfx:<번호>, cry:all
	void setCatalog(SoundCatalog* catalog) { m_catalog = catalog; }
	// "RAM 곡 읽기": 켜져 있고 울음소리 전체를 1배속으로 정했으면, 원본 울음소리의 음높이·길이를 읽어 1배속으로 낸다
	void setRamSongs(bool on) { m_ramSongs = on; }
	// 효과음 볼륨 (1 = 그대로). 1배속으로 내는 효과음 채널에 곱한다
	void setSfxVolume(float gain) { m_sfxVolume = gain; }
	// 마지막으로 1배속으로 낸 울음소리 (미리 듣기용). 없으면 false
	bool lastCry(int& id, int& pitch, int& length) const {
		if (!m_crySeq) return false;
		id = m_cryId;
		pitch = m_cryPitch;
		length = m_cryLength;
		return true;
	}
	// 사용자가 연출로 정한 소리가 나오는 중 (배속을 멈춘다)
	bool cutscene() const { return m_cutscene; }
	const std::vector<uint8_t>& rom() const { return m_rom; }
	void onReset();
	void releaseMute(GbMainCore& core);

	void mixRealtime(int16_t* stereo, int frames, int sampleRate, int volume);  // 오디오 스레드

	void startRecording();
	void stopRecording();
	// 녹화용: 게임 시간 기준 소리를 frames 개 만들어 stereo 에 더한다 (에뮬레이션 스레드)
	void mixRecording(int16_t* stereo, int frames, int sampleRate, int volume);

private:
	std::vector<uint8_t> m_rom;
	GbDriverProfile m_profile;

	// ---- 엔진에 상관없는 방식 ----
	bool m_generic = false;
	std::shared_ptr<GbDriverLink> m_link;
	std::unique_ptr<GbDriverTracer> m_tracer;
	std::unique_ptr<GbDriverShadow> m_genLive;  // 오디오 스레드
	std::unique_ptr<GbDriverShadow> m_genRec;   // 녹화
	std::atomic<bool> m_genActive{false};
	uint32_t m_lastFrame = 0;
	void onFrameGeneric(GbMainCore& core, bool enabled);

	std::mutex m_liveMutex;
	std::unique_ptr<GscPlayer> m_live;   // 오디오 스레드에서 생성/사용
	std::atomic<int> m_liveSong{-1};
	std::atomic<uint8_t> m_sfxMask{0};
	std::atomic<int> m_outRegs{-1};
	std::atomic<int> m_options{-1};  // 원본의 게임 설정 바이트
	std::atomic<bool> m_danger{false};  // 원본의 낮은 체력 경고음 (wLowHealthAlarm 비트 7)
	std::atomic<bool> m_resetLive{false};
	int m_liveRequested = -1;  // 오디오 스레드 전용

	std::unique_ptr<GscPlayer> m_rec;    // 에뮬레이션 스레드
	std::atomic<bool> m_recording{false};

	int m_lastSong = -1;
	// 팡파레 (에뮬레이션 스레드): 원본에서 관찰한 곡, 그 앞 곡, 스스로 끝난 팡파레와 그 앞 곡
	int m_obsSong = 0, m_obsBefore = 0, m_heldSong = 0, m_beforeHeld = 0;
	std::atomic<int> m_deferSong{-1};  // 1배속 팡파레가 끝날 때까지 미룰 곡
	bool m_muting = false;

	// 효과음 1배속: 원본에서 새로 시작된 효과음 (번호, 순번). 오디오 스레드는 순번이 바뀌면 숨겨진 코어에 낸다
	std::atomic<int> m_sfxId{0};
	std::atomic<uint32_t> m_sfxSeq{0};
	std::atomic<float> m_songGain{1.0f};     // 소리 분류 창의 볼륨: 지금 곡
	std::atomic<float> m_sfxGainNext{1.0f};  // 마지막으로 1배속으로 낸 효과음
	std::atomic<float> m_sfxVolume{1.0f};    // 효과음 볼륨 설정
	uint32_t m_liveSfxSeq = 0;  // 오디오 스레드 전용
	struct SfxChannelState {
		bool on = false;
		uint16_t id = 0;
		uint16_t address = 0;
	};
	SfxChannelState m_sfxState[4];

	// ---- 소리 분류 ----
	void noteSounds(GbMainCore& core);
	void setNativeGains(GbMainCore& core, const int gains[4]);
	SoundCatalog* m_catalog = nullptr;
	std::atomic<bool> m_cutscene{false};
	std::atomic<bool> m_ramSongs{false};
	std::atomic<int> m_cryId{0}, m_cryPitch{0}, m_cryLength{0};
	std::atomic<int> m_cryTracks[4] = {{-1}, {-1}, {-1}, {-1}};
	std::atomic<uint32_t> m_crySeq{0};
	uint32_t m_liveCrySeq = 0;  // 오디오 스레드 전용
	void sendCry(GscPlayer& player);
	int m_cntSong = -1;
	struct CountState {
		bool on = false;
		bool cry = false;
		uint16_t id = 0;
		uint16_t address = 0;
	};
	CountState m_cnt[4];
	bool m_gainsSet = false;
};

}
