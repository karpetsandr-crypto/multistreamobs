// Сторож картинки: во время эфира замечает чёрный или зависший кадр.
// Раз в секунду получает уменьшенную копию того, что уходит в эфир.
#pragma once
#include <obs.h>
#include <obs-frontend-api.h>
#include <util/platform.h>
#include <atomic>
#include <cstring>
#include <initializer_list>

class PictureGuard {
public:
	enum State { Ok, Black, Frozen };

	// Вызывается раз в секунду из потока интерфейса.
	State check(bool live)
	{
		if (!live) {
			release();
			return Ok;
		}
		attach();
		const uint64_t now = os_gettime_ns();
		const uint64_t black = blackSince, same = sameSince;
		if (black && now - black >= BlackAfter)
			return Black;
		// Заставка «перерыв» неподвижна и это нормально: зависание ищем только там, где захват.
		if (same && now - same >= FrozenAfter && sceneHasCapture())
			return Frozen;
		return Ok;
	}

	void release()
	{
		if (!attached)
			return;
		obs_remove_raw_video_callback(onFrame, this);
		attached = false;
		blackSince = sameSince = 0;
	}

private:
	static constexpr uint64_t BlackAfter = 10ULL * 1000000000ULL;
	static constexpr uint64_t FrozenAfter = 60ULL * 1000000000ULL;
	static constexpr uint32_t Width = 64, Height = 36;

	bool attached = false;
	std::atomic<uint64_t> blackSince{0}, sameSince{0};
	uint8_t last[Width * Height * 4] = {}; // только поток видео

	void attach()
	{
		if (attached)
			return;
		obs_video_info info = {};
		if (!obs_get_video_info(&info) || !info.fps_den)
			return;
		const uint32_t fps = info.fps_num / info.fps_den;
		video_scale_info small = {};
		small.format = VIDEO_FORMAT_BGRA;
		small.width = Width;
		small.height = Height;
		obs_add_raw_video_callback2(&small, fps ? fps : 30, onFrame, this);
		attached = true;
	}

	static void onFrame(void *param, struct video_data *frame)
	{
		auto *self = static_cast<PictureGuard *>(param);
		uint32_t bright = 0;
		bool same = true;
		for (uint32_t y = 0; y < Height; y++) {
			const uint8_t *row = frame->data[0] + (size_t)y * frame->linesize[0];
			for (uint32_t x = 0; x < Width; x++)
				if (row[x * 4] > 24 || row[x * 4 + 1] > 24 || row[x * 4 + 2] > 24)
					bright++;
			uint8_t *old = self->last + (size_t)y * Width * 4;
			same = same && std::memcmp(old, row, Width * 4) == 0;
			std::memcpy(old, row, Width * 4);
		}
		const uint64_t now = os_gettime_ns();
		// Почти весь кадр тёмный (меньше полупроцента светлых точек).
		if (bright * 200 >= Width * Height)
			self->blackSince = 0;
		else if (!self->blackSince)
			self->blackSince = now;
		if (!same)
			self->sameSince = 0;
		else if (!self->sameSince)
			self->sameSince = now;
	}

	static bool findCapture(obs_scene_t *, obs_sceneitem_t *item, void *param)
	{
		if (!obs_sceneitem_visible(item))
			return true;
		bool *found = static_cast<bool *>(param);
		obs_source_t *source = obs_sceneitem_get_source(item);
		const char *id = obs_source_get_unversioned_id(source);
		for (const char *capture : {"game_capture", "monitor_capture", "window_capture", "dshow_input"})
			*found = *found || (id && std::strcmp(id, capture) == 0);
		if (obs_sceneitem_is_group(item))
			obs_sceneitem_group_enum_items(item, findCapture, param);
		else if (obs_scene_t *nested = obs_scene_from_source(source))
			obs_scene_enum_items(nested, findCapture, param);
		return !*found;
	}

	static bool sceneHasCapture()
	{
		bool found = false;
		obs_source_t *source = obs_frontend_get_current_scene();
		if (obs_scene_t *scene = obs_scene_from_source(source))
			obs_scene_enum_items(scene, findCapture, &found);
		obs_source_release(source);
		return found;
	}
};
