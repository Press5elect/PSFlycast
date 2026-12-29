/*
	PSFlyCast - the interface's picture files. See ps5_pictures.h.

	Copyright 2026 Press5elect and the PSFlyCast contributors
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#include "ps5_pictures.h"
#include "ps5_priority.h"
#include "ui/imgui_driver.h"

#include <stb_image.h>

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <mutex>
#include <thread>
#include <tuple>
#include <unordered_map>
#include <vector>

namespace ps5::pictures
{
namespace
{
using Clock = std::chrono::steady_clock;

constexpr int StaleFrames = 30;			// not asked for in so many frames: scrolled past, not read
constexpr int KeptFrames = 120;			// drawn within so many frames: never let go of

struct Free
{
	void operator()(unsigned char *p) const { free(p); }
};
using Pixels = std::unique_ptr<unsigned char, Free>;

// A picture on its way: asked for, being read, or read and not with the GPU yet.
struct Job
{
	enum State { Asked, Reading, Ready, Failed } state = Asked;
	int frame = 0;				// last asked for in
	unsigned order = 0;			// first asked for first
	unsigned serial = 0;		// told from an earlier job of the same file (forget())
	bool ahead = false;
	Pixels pixels;
	int width = 0, height = 0;
	Clock::time_point failedAt;
};

struct Shown
{
	size_t bytes = 0;
	int frame = 0;
};

// Never destroyed: the threads outlive main.
struct State
{
	std::mutex mutex;
	std::condition_variable wake;
	std::unordered_map<std::string, Job> jobs;
	int frame = 0;
	unsigned next = 0;
	bool started = false;
	// The drawing thread's own.
	std::unordered_map<std::string, Shown> shown;
	size_t bytes = 0;
	int uploads = 0;
};

State& state()
{
	static State *s = new State();
	return *s;
}

// Averaged down to `side` at the most, colours weighted by their alpha.
void fitInto(Pixels& pixels, int& width, int& height, int side)
{
	const int large = std::max(width, height);
	if (large <= side)
		return;
	const int w = std::max(1, (int)((long long)width * side / large)), h = std::max(1, (int)((long long)height * side / large));
	Pixels out((unsigned char *)malloc((size_t)w * h * 4));
	if (out == nullptr)
		return;
	for (int y = 0; y < h; y++)
	{
		const int y0 = (int)((long long)y * height / h), y1 = std::max(y0 + 1, (int)((long long)(y + 1) * height / h));
		for (int x = 0; x < w; x++)
		{
			const int x0 = (int)((long long)x * width / w), x1 = std::max(x0 + 1, (int)((long long)(x + 1) * width / w));
			unsigned long long c[3] = {}, a = 0;
			for (int sy = y0; sy < y1; sy++)
				for (int sx = x0; sx < x1; sx++)
				{
					const unsigned char *p = pixels.get() + ((size_t)sy * width + sx) * 4;
					for (int i = 0; i < 3; i++)
						c[i] += (unsigned long long)p[i] * p[3];
					a += p[3];
				}
			unsigned char *p = out.get() + ((size_t)y * w + x) * 4;
			for (int i = 0; i < 3; i++)
				p[i] = a == 0 ? 0 : (unsigned char)((c[i] + a / 2) / a);
			p[3] = (unsigned char)(a / ((unsigned)(x1 - x0) * (unsigned)(y1 - y0)));
		}
	}
	pixels = std::move(out);
	width = w;
	height = h;
}

void worker()
{
	PS5Priority::SetCurrentThread(PS5Priority::Role::Background);
	State& s = state();
	std::unique_lock<std::mutex> lock(s.mutex);
	for (;;)
	{
		// What was asked for last is what is on screen; what was scrolled past is dropped.
		auto best = s.jobs.end();
		for (auto it = s.jobs.begin(); it != s.jobs.end();)
		{
			Job& j = it->second;
			if (j.state == Job::Asked && s.frame - j.frame > StaleFrames)
			{
				it = s.jobs.erase(it);
				continue;
			}
			if (j.state == Job::Asked)
			{
				const auto rank = [](const Job& job) { return std::make_tuple(job.ahead, -job.frame, job.order); };
				if (best == s.jobs.end() || rank(j) < rank(best->second))
					best = it;
			}
			++it;
		}
		if (best == s.jobs.end())
		{
			s.wake.wait(lock);
			continue;
		}
		best->second.state = Job::Reading;
		const std::string path = best->first;
		const unsigned serial = best->second.serial;
		lock.unlock();

		int width = 0, height = 0, channels;
		Pixels pixels;
		if (FILE *file = fopen(path.c_str(), "rb"))
		{
			stbi_set_flip_vertically_on_load_thread(0);
			pixels.reset(stbi_load_from_file(file, &width, &height, &channels, STBI_rgb_alpha));
			fclose(file);
		}
		if (pixels != nullptr)
			fitInto(pixels, width, height, MaxSide);

		lock.lock();
		const auto it = s.jobs.find(path);
		if (it == s.jobs.end() || it->second.serial != serial)
			continue;
		Job& j = it->second;
		j.state = pixels != nullptr ? Job::Ready : Job::Failed;
		j.failedAt = Clock::now();
		j.pixels = std::move(pixels);
		j.width = width;
		j.height = height;
	}
}

// Once a frame: what was read and is no longer wanted goes, and the pictures not drawn for longest
// where there are too many.
void newFrame(State& s, int frame)
{
	s.uploads = 0;
	{
		std::lock_guard<std::mutex> lock(s.mutex);
		s.frame = frame;
		for (auto it = s.jobs.begin(); it != s.jobs.end();)
			if (it->second.state == Job::Ready && frame - it->second.frame > KeptFrames)
				it = s.jobs.erase(it);
			else
				++it;
	}
	while (s.bytes > MaxBytes)
	{
		auto oldest = s.shown.end();
		for (auto it = s.shown.begin(); it != s.shown.end(); ++it)
			if (oldest == s.shown.end() || it->second.frame < oldest->second.frame)
				oldest = it;
		if (oldest == s.shown.end() || frame - oldest->second.frame <= KeptFrames)
			break;
		imguiDriver->deleteTexture(oldest->first);
		s.bytes -= oldest->second.bytes;
		s.shown.erase(oldest);
	}
}
} // namespace

ImTextureID get(const std::string& path, bool nearest, bool ahead)
{
	if (path.empty() || imguiDriver == nullptr)
		return {};
	State& s = state();
	const int frame = ImGui::GetFrameCount();
	if (frame != s.frame)
		newFrame(s, frame);
	if (const ImTextureID id = imguiDriver->getTexture(path); id != ImTextureID())
	{
		if (const auto it = s.shown.find(path); it != s.shown.end())
			it->second.frame = frame;
		return id;
	}

	std::unique_lock<std::mutex> lock(s.mutex);
	auto [it, added] = s.jobs.try_emplace(path);
	Job& j = it->second;
	// A picture that could not be read (missing, cut short, not an image) is tried again after 5 s.
	if (j.state == Job::Failed && Clock::now() - j.failedAt > std::chrono::seconds(5))
	{
		j = Job();
		added = true;
	}
	if (added)
		j.order = j.serial = ++s.next;
	// (Both on screen and ahead in one frame: on screen.)
	j.ahead = ahead && (added || j.ahead || j.frame != frame);
	j.frame = frame;
	if (added)
	{
		if (!s.started)
		{
			s.started = true;
			for (int i = 0; i < 2; i++)
				std::thread(worker).detach();
		}
		lock.unlock();
		s.wake.notify_one();
		return {};
	}
	if (j.state != Job::Ready || s.uploads >= MaxUploads)
		return {};
	s.uploads++;
	Pixels pixels = std::move(j.pixels);
	const int width = j.width, height = j.height;
	lock.unlock();

	ImTextureID id{};
	try {
		id = imguiDriver->updateTextureAndAspectRatio(path, pixels.get(), width, height, nearest);
	} catch (...) {
		// Vulkan can throw while the screen's size changes: the same pixels, the next frame.
	}
	lock.lock();
	if (id == ImTextureID())
	{
		// (Only this thread takes a Ready job away.)
		s.jobs.at(path).pixels = std::move(pixels);
		return id;
	}
	s.jobs.erase(path);
	lock.unlock();
	// (Its entry can be there still: the driver was made again and its textures went with it.)
	Shown& shown = s.shown[path];
	s.bytes -= shown.bytes;
	shown = { (size_t)width * height * 4, frame };
	s.bytes += shown.bytes;
	return id;
}

void forget(const std::string& path)
{
	State& s = state();
	{
		std::lock_guard<std::mutex> lock(s.mutex);
		s.jobs.erase(path);
	}
	if (const auto it = s.shown.find(path); it != s.shown.end())
	{
		s.bytes -= it->second.bytes;
		s.shown.erase(it);
	}
	if (imguiDriver != nullptr)
		imguiDriver->deleteTexture(path);
}

size_t bytes()
{
	return state().bytes;
}

int waiting()
{
	State& s = state();
	std::lock_guard<std::mutex> lock(s.mutex);
	return (int)std::count_if(s.jobs.begin(), s.jobs.end(), [](const auto& j) { return j.second.state != Job::Failed; });
}
} // namespace ps5::pictures
