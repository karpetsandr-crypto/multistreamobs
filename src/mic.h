// Сторож микрофона: во время эфира замечает выключенный или долго молчащий микрофон.
// Следит за микрофонами из настроек звука OBS (каналы 3-6).
#pragma once
#include <obs.h>
#include <util/platform.h>
#include <atomic>

class MicGuard {
public:
	enum State { Ok, Muted, Silent };

	// Вызывается раз в секунду из потока интерфейса.
	State check(bool live, bool watchSilence)
	{
		bool any = false, on = false;
		for (int i = 0; i < 4; i++) {
			obs_source_t *source = obs_get_output_source(3 + i);
			attach(mics[i], source);
			if (source) {
				any = true;
				on = on || !obs_source_muted(source);
			}
			obs_source_release(source);
		}
		const uint64_t now = os_gettime_ns();
		if (!live || !any) {
			mutedSince = 0;
			lastSound = now;
			return Ok;
		}
		if (!on) {
			if (!mutedSince)
				mutedSince = now;
			lastSound = now; // после включения тишину считаем заново
			return now - mutedSince >= MutedAfter ? Muted : Ok;
		}
		mutedSince = 0;
		return watchSilence && now - lastSound.load() >= SilentAfter ? Silent : Ok;
	}

	void release()
	{
		for (Slot &slot : mics)
			attach(slot, nullptr);
	}

private:
	static constexpr uint64_t MutedAfter = 10ULL * 1000000000ULL;
	static constexpr uint64_t SilentAfter = 300ULL * 1000000000ULL;
	static constexpr float SoundDb = -50.0f;

	struct Slot {
		obs_volmeter_t *meter = nullptr;
		obs_weak_source_t *source = nullptr;
	} mics[4];
	std::atomic<uint64_t> lastSound{0};
	uint64_t mutedSince = 0;

	// Приходит из звукового потока.
	static void onLevels(void *param, const float[MAX_AUDIO_CHANNELS], const float peak[MAX_AUDIO_CHANNELS],
			     const float[MAX_AUDIO_CHANNELS])
	{
		for (int i = 0; i < MAX_AUDIO_CHANNELS; i++) {
			if (peak[i] > SoundDb) {
				static_cast<MicGuard *>(param)->lastSound = os_gettime_ns();
				return;
			}
		}
	}

	void attach(Slot &slot, obs_source_t *source)
	{
		if (slot.source && source && obs_weak_source_references_source(slot.source, source))
			return;
		if (slot.meter) {
			obs_volmeter_remove_callback(slot.meter, onLevels, this);
			obs_volmeter_destroy(slot.meter);
			slot.meter = nullptr;
		}
		obs_weak_source_release(slot.source);
		slot.source = nullptr;
		if (!source)
			return;
		slot.source = obs_source_get_weak_source(source);
		slot.meter = obs_volmeter_create(OBS_FADER_LOG);
		obs_volmeter_add_callback(slot.meter, onLevels, this);
		obs_volmeter_attach_source(slot.meter, source);
		lastSound = os_gettime_ns();
	}
};
