/*
	PSFlyCast - the interface's picture files (covers, badges, the player's own pictures), read and
	decoded away from the drawing thread.

	Copyright 2026 Press5elect and the PSFlyCast contributors
	SPDX-License-Identifier: GPL-2.0-or-later

	A cover was opened, decoded and sent to the GPU on the drawing thread the first time it was
	drawn, up to ten in one frame: the library stuttered at each new row. Two threads do the
	reading and decoding now, what is on screen first; a frame sends at most MaxUploads of them,
	and those not drawn for longest are let go of above MaxBytes.
*/
#pragma once

#include "imgui.h"

#include <cstddef>
#include <string>

namespace ps5::pictures
{
constexpr int MaxUploads = 3;				// a frame
constexpr int MaxSide = 1024;				// a larger picture is made smaller
constexpr size_t MaxBytes = 256 << 20;		// of pixels kept

/// The picture of a file, or none while it is on its way (ask again each frame that draws it).
/// `ahead`: it is not on screen yet, what is goes first. Drawing thread only.
ImTextureID get(const std::string& path, bool nearest = false, bool ahead = false);

/// The file has changed: it is read again when it is next asked for. Drawing thread only.
void forget(const std::string& path);

/// The pixels kept and the pictures waited for (the tests).
size_t bytes();
int waiting();
} // namespace ps5::pictures
