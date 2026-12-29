/*
	PSFlyCast - anti-aliasing of the game's picture before it is scaled to the screen: SSAA's
	down-sampling and SMAA, as OGBox has them (OGBox by Press5elect) (ps5_aa.cpp).

	Copyright 2026 Press5elect and the PSFlyCast contributors
	SPDX-License-Identifier: GPL-3.0-or-later
	Additional terms (GPL-3.0 section 7(b)): keep the attribution "OGBox by Press5elect" (its
	ssaa.frag and SMAA passes are the shaders in ps5_aa.cpp).
*/
#pragma once
#include "rend/vulkan/vulkan.h"
#include "cfg/option.h"

namespace ps5::aa
{
// Settings > Video. Down-sampling, for a picture rendered larger than its place on the screen
// (Internal resolution above the screen's): 0 and 1 Soft (SSAA: every texel a screen pixel covers,
// averaged; 0, the default, leaves it to the quad's one tap where that is the same), 2 Lanczos
// (Lanczos 2), 3 Gaussian. Lanczos 3, a Kaiser sinc and Mitchell-Netravali were measured on seven
// games' 3D against ones drawn at 8640 lines and left out: they look nearly like Lanczos (or lie
// between it and the Gaussian) and are no closer. SMAA: SMAA 1x (High; Ultra was no closer either)
// over the picture at the size it is shown (after the down-sampling), or at its own size before FSR
// stretches it.
extern config::Option<int> Downsampling;
extern config::Option<bool> Smaa;

// Before the swapchain's render pass, with the picture to show (view, of extent pixels; fresh: a
// new one) and its place on the screen (region): the picture to show instead, extent changed to
// its size. view itself when nothing applies (both off, a rotated screen, or a failure).
vk::ImageView apply(vk::CommandBuffer cmd, bool fresh, vk::ImageView view, vk::Extent2D& extent, const vk::Rect2D& region);

// Everything is let go: the swapchain is made again, or the device goes.
void reset();
}
