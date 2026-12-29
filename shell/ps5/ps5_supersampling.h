/*
	PSFlyCast - Settings > Video > Anti-aliasing's SSAA: the size each preset draws at, from the screen's.

	Copyright 2026 Press5elect and the PSFlyCast contributors
	SPDX-License-Identifier: GPL-3.0-or-later

	A preset is so many times the lines of the screen PSFlyCast draws for (Output resolution),
	so that it means the same on a 1080p, a 1440p and a 4K one: the smallest Internal resolution
	that has them. Measured on four games' 3D against 8640 lines, each size brought down to each
	screen: with Lanczos every size is closer than the one below it, up to the largest, and most
	of the way is made by twice the screen's lines. No dependencies: checked as it is compiled.
*/
#pragma once
#include <utility>

namespace ps5::supersampling
{
// The Internal resolutions, in lines (480: Native).
inline constexpr int Sizes[] = { 480, 960, 1080, 1440, 1920, 2160, 2400, 2880, 3360, 3840, 4320, 4800 };
inline constexpr int Largest = 4800;

enum Preset { Ultra, Quality, Balanced, Smooth, Performance, Count };

constexpr int linesFor(Preset preset, int screen)
{
	// In sixths of the screen's lines.
	const int sixths = preset == Balanced ? 9 : preset == Performance ? 8 : 12;
	if (preset != Ultra)
		for (int size : Sizes)
			if (size * 6 >= screen * sixths)
				return size;
	return Largest;
}

// Down-sampling's value (ps5_aa.h): 2 Lanczos, 3 Gaussian.
constexpr int filterFor(Preset preset)
{
	return preset == Smooth ? 3 : 2;
}

// A size and filter chosen as a preset for one screen, as the same preset for another; any other
// pair as it is.
constexpr std::pair<int, int> forScreen(std::pair<int, int> now, int from, int to)
{
	for (int p = 0; p < Count; p++)
		if (now.first == linesFor((Preset)p, from) && now.second == filterFor((Preset)p))
			return { linesFor((Preset)p, to), now.second };
	return now;
}

static_assert(linesFor(Quality, 1080) == 2160 && linesFor(Quality, 1440) == 2880 && linesFor(Quality, 2160) == 4320);
static_assert(linesFor(Balanced, 1080) == 1920 && linesFor(Balanced, 1440) == 2160 && linesFor(Balanced, 2160) == 3360);
static_assert(linesFor(Performance, 1080) == 1440 && linesFor(Performance, 1440) == 1920 && linesFor(Performance, 2160) == 2880);
static_assert(linesFor(Ultra, 1080) == 4800 && linesFor(Smooth, 2160) == 4320);
static_assert(forScreen({ 4320, 2 }, 2160, 1080) == std::pair(2160, 2) && forScreen({ 2160, 3 }, 1080, 2160) == std::pair(4320, 3));
static_assert(forScreen({ 1440, 0 }, 2160, 1080) == std::pair(1440, 0) && forScreen({ 4800, 2 }, 2160, 1080) == std::pair(4800, 2));
}
