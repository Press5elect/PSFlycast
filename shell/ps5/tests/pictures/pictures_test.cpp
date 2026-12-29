/*
	PSFlyCast - the interface's picture files (ps5_pictures.cpp) on a PC, with a driver that only
	copies the pixels: a scroll through a library, the order, the limits, files that change or
	cannot be read. The pictures are made here.

	Copyright 2026 Press5elect and the PSFlyCast contributors
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#include "ps5_pictures.h"
#include "ui/imgui_driver.h"

#define STB_IMAGE_IMPLEMENTATION
#include <stb_image.h>
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <stb_image_write.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <map>
#include <string>
#include <thread>
#include <vector>

#include <unistd.h>

std::unique_ptr<ImGuiDriver> imguiDriver;
void gui_updateStyle() {}

// All of ImGui that is needed here: the number of the frame.
static int frameNumber;
int ImGui::GetFrameCount() { return frameNumber; }

namespace
{
int checks = 0, failures = 0;

void expect(bool ok, const char *what)
{
	checks++;
	if (!ok)
	{
		failures++;
		std::printf("FAIL: %s\n", what);
	}
}

struct FakeDriver final : ImGuiDriver
{
	struct Texture { ImTextureID id; int w, h; std::vector<u8> data; };
	std::map<std::string, Texture> textures;
	ImTextureID next = 1;
	int uploads = 0, deletes = 0;
	bool refuse = false, broken = false;

	void newFrame() override {}
	void renderDrawData(ImDrawData *, bool) override {}
	void present() override {}
	ImTextureID getTexture(const std::string& name) override
	{
		const auto it = textures.find(name);
		return it == textures.end() ? ImTextureID() : it->second.id;
	}
	ImTextureID updateTexture(const std::string& name, const u8 *data, int w, int h, bool) override
	{
		if (broken)
			throw 1;
		if (refuse)
			return {};
		uploads++;
		textures[name] = { next, w, h, std::vector<u8>(data, data + (size_t)w * h * 4) };
		return next++;
	}
	void deleteTexture(const std::string& name) override { deletes += (int)textures.erase(name); }
};

FakeDriver& driver() { return *(FakeDriver *)imguiDriver.get(); }

void frame()
{
	frameNumber++;
}

double ms(std::chrono::steady_clock::time_point from)
{
	return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - from).count();
}

void write(const std::string& path, int w, int h, unsigned seed, u8 red = 0)
{
	std::vector<u8> p((size_t)w * h * 4);
	for (int y = 0; y < h; y++)
		for (int x = 0; x < w; x++)
		{
			seed = seed * 1664525 + 1013904223;
			u8 *c = &p[((size_t)y * w + x) * 4];
			c[0] = red ? red : (u8)(128 + 90 * std::sin(x * 0.02 + y * 0.01) + (seed >> 28));
			c[1] = red ? 0 : (u8)(128 + 90 * std::sin(y * 0.03) + (seed >> 27 & 15));
			c[2] = red ? 0 : (u8)(128 + 90 * std::cos(x * 0.015) + (seed >> 26 & 15));
			c[3] = 255;
		}
	stbi_write_png(path.c_str(), w, h, 4, p.data(), w * 4);
}

// Asked for each frame until it is there; the frames it took, or -1.
int until(const std::string& path, int frames = 2000)
{
	for (int i = 0; i < frames; i++)
	{
		frame();
		if (ps5::pictures::get(path) != ImTextureID())
			return i;
		std::this_thread::sleep_for(std::chrono::milliseconds(1));
	}
	return -1;
}
} // namespace

int main(int argc, char **argv)
{
	const std::string dir = std::string(argc > 1 ? argv[1] : ".") + "/";
	const bool timed = argc > 2;
	imguiDriver = std::make_unique<FakeDriver>();

	stbi_write_png_compression_level = 1;
	const int Games = 240, Columns = 8, Rows = 4;
	std::vector<std::string> covers;
	for (int i = 0; i < Games; i++)
	{
		covers.push_back(dir + "cover" + std::to_string(i) + ".png");
		// (Small under the sanitizers, whose decoding takes many times as long.)
		write(covers.back(), timed ? 512 : 96, timed ? 512 : 96, i + 1);
	}

	// A scroll through the whole library, a row every 100 ms, as a held direction does it.
	const auto scroll = [&](auto&& picture, bool ahead, double& worst, int& blank, int& most) {
		worst = 0;
		blank = most = 0;
		const int rows = Games / Columns;
		for (int f = 0; f < (rows - Rows) * 6; f++)
		{
			frame();
			const int top = f / 6, before = driver().uploads;
			const auto start = std::chrono::steady_clock::now();
			for (int i = top * Columns; i < (top + Rows) * Columns; i++)
				if (picture(covers[(size_t)i], false) == ImTextureID() && f >= 60)
					blank++;
			if (ahead)
				for (int i = (top + Rows) * Columns; i < std::min((top + Rows + 4) * Columns, Games); i++)
					picture(covers[(size_t)i], true);
			const double took = ms(start);
			worst = std::max(worst, took);
			most = std::max(most, driver().uploads - before);
			if (took < 16.6)
				std::this_thread::sleep_for(std::chrono::duration<double, std::milli>(16.6 - took));
		}
	};
	double worst;
	int blank, most;
	if (timed)
	{
		// As it was: read, decoded and uploaded where it is drawn, up to ten a frame.
		int loads = 0, at = -1;
		scroll([&](const std::string& path, bool) {
			if (const ImTextureID id = imguiDriver->getTexture(path); id != ImTextureID())
				return id;
			if (at != ImGui::GetFrameCount())
				at = ImGui::GetFrameCount(), loads = 0;
			if (loads++ >= 10)
				return ImTextureID();
			int w, h, c;
			u8 *p = stbi_load(path.c_str(), &w, &h, &c, 4);
			const ImTextureID id = imguiDriver->updateTextureAndAspectRatio(path, p, w, h, false);
			free(p);
			return id;
		}, false, worst, blank, most);
		std::printf("before: longest frame %.1f ms, most uploads in one %d, covers missing after the first second %d\n", worst, most, blank);
		imguiDriver = std::make_unique<FakeDriver>();
	}
	scroll([](const std::string& path, bool ahead) { return ps5::pictures::get(path, false, ahead); }, true, worst, blank, most);
	std::printf("now: longest frame %.1f ms, most uploads in one %d, covers missing after the first second %d\n", worst, most, blank);
	expect(most <= ps5::pictures::MaxUploads, "no more uploads in a frame than allowed");
	if (timed)
		expect(worst < 8, "no frame waits for a file or a decoder");

	// The pixels are the file's.
	{
		int w, h, c;
		u8 *p = stbi_load(covers[0].c_str(), &w, &h, &c, 4);
		expect(until(covers[0]) >= 0, "a cover arrives");
		const auto& t = driver().textures[covers[0]];
		expect(t.w == w && t.h == h && std::equal(t.data.begin(), t.data.end(), p), "its pixels are the file's");
		free(p);
	}
	// A large one is made smaller, its shape and colour kept.
	{
		const std::string large = dir + "large.png";
		write(large, 3000, 1500, 1, 200);
		expect(until(large) >= 0, "a large picture arrives");
		const auto& t = driver().textures[large];
		expect(t.w == 1024 && t.h == 512, "it is made smaller, in its shape");
		expect(t.data[0] == 200 && t.data[1] == 0 && t.data[3] == 255, "its colour is kept");
		expect(std::fabs(imguiDriver->getAspectRatio(t.id) - 2.f) < 0.01f, "and its aspect known");
	}
	// Changed on the disc.
	{
		const std::string file = dir + "changes.png";
		write(file, 64, 64, 1, 50);
		until(file);
		write(file, 64, 64, 1, 250);
		ps5::pictures::forget(file);
		expect(driver().getTexture(file) == ImTextureID(), "a forgotten picture's texture is gone");
		expect(until(file) >= 0 && driver().textures[file].data[0] == 250, "it is read again");
		// Forgotten while it is being read: what was read before never shows.
		for (int i = 0; i < 20; i++)
		{
			const u8 red = (u8)(60 + i);
			ps5::pictures::forget(file);
			frame();
			ps5::pictures::get(file);
			std::this_thread::sleep_for(std::chrono::microseconds(i * 20));
			const std::string other = file + ".new";
			write(other, 64, 64, 1, red);
			rename(other.c_str(), file.c_str());
			ps5::pictures::forget(file);
			if (until(file) < 0 || driver().textures[file].data[0] != red)
				expect(false, "a picture forgotten while it is read shows the new file");
		}
	}
	// Not a picture, and no file: none, without a wait, and nothing left to wait for.
	{
		const std::string bad = dir + "bad.png";
		if (FILE *f = fopen(bad.c_str(), "wb"))
		{
			fputs("not a picture", f);
			fclose(f);
		}
		expect(until(bad, 50) < 0 && until(dir + "none.png", 50) < 0, "what cannot be read is none");
		expect(ps5::pictures::waiting() == 0, "and is not waited for");
	}
	// The driver has no time, or fails, while the picture is ready: it comes later.
	{
		const std::string late = dir + "late.png";
		write(late, 32, 32, 1);
		driver().refuse = true;
		expect(until(late, 40) < 0, "refused: none");
		driver().refuse = false;
		driver().broken = true;
		expect(until(late, 5) < 0, "thrown: none");
		driver().broken = false;
		expect(until(late, 3) >= 0, "then at once, with no second read");
	}
	// The driver is made again: so are its pictures.
	imguiDriver = std::make_unique<FakeDriver>();
	expect(until(covers[5]) >= 0, "a new driver gets the pictures again");

	// More than are kept: the ones not drawn for longest go, never one on screen.
	{
		const int side = ps5::pictures::MaxSide, many = (int)(ps5::pictures::MaxBytes / ((size_t)side * side * 4)) + 12;
		const std::string big = dir + "big.png";
		write(big, side, side, 1, 90);
		std::vector<std::string> names;
		for (int i = 0; i < many; i++)
		{
			names.push_back(dir + "big" + std::to_string(i) + ".png");
			if (symlink("big.png", names.back().c_str()) != 0 && errno != EEXIST)
				expect(false, "a link is made");
		}
		bool held = true;
		for (const std::string& name : names)
		{
			until(name);
			for (int i = 0; i < 3; i++)
			{
				frame();
				held = held && ps5::pictures::get(names[0]) != ImTextureID();
			}
		}
		for (int i = 0; i < 200; i++)
		{
			frame();
			held = held && ps5::pictures::get(names[0]) != ImTextureID();
		}
		expect(ps5::pictures::bytes() <= ps5::pictures::MaxBytes, "no more kept than allowed");
		expect(driver().deletes > 0, "some were let go of");
		expect(held, "the one on screen was not");
	}
	// Scrolled past before it was read: not read.
	{
		for (int i = 0; i < 100; i++)
			ps5::pictures::forget(covers[(size_t)i]);
		frame();
		for (int i = 0; i < 100; i++)
			ps5::pictures::get(covers[(size_t)i]);
		for (int i = 0; i < 40; i++)
			frame();
		const int before = driver().uploads;
		expect(until(covers[200]) >= 0, "what is on screen now arrives");
		expect(driver().uploads == before + 1 && ps5::pictures::waiting() < 100, "without what was scrolled past");
	}
	std::printf("pictures: %d checks, %d failures\n", checks, failures);
	std::fflush(stdout);
	_Exit(failures == 0 ? 0 : 1);		// (the reading threads outlive main, as in the title)
}
