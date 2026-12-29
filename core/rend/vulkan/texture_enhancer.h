/*
	PSFlyCast - larger versions of the game's textures, drawn by the graphics chip.

	Copyright 2026 Press5elect and the PSFlyCast contributors
	SPDX-License-Identifier: GPL-3.0-or-later

	RTE (Runtime Texture Enhancement, RTE by Press5elect) redraws a texture four times larger with
	compute shaders, once it has kept the same picture for a moment, and polygons then read that image
	instead of the texture. rend.TextureUpscaleGpu chooses the filter:

	 - 1, edge-keeping: edge-directed Lanczos, cheap;
	 - 2, Real-ESRGAN: a trained network that redraws the detail. A texture is shown with the
	   edge-keeping filter first, and the network's work is spread over the frames that follow.

	The image has the texture's own mipmaps below its larger levels, so that what is far away looks as
	it did. Not redrawn: textures of a texture pack, bump maps, rendered textures, and those whose
	picture keeps changing. Point-sampled ones are: games draw their photographic backgrounds that way.
	2D pictures are often put together from tiles that are not neighbours in the texture as they are on
	the screen. A filter mixes what is on both sides, which shows as thin lines between tiles: along such
	edges the upscaled image repeats the tile's own texels, and the network leaves such textures alone.

	The filters weigh colours by their alpha. Where nothing that reads a texture uses its alpha, as in
	light that is added to the picture, they are given the texture without it.

	Everything here is called by the thread that renders.
*/
#pragma once
#include "types.h"
#include "hw/pvr/ta_ctx.h"
#include "cfg/option.h"

#ifdef USE_RTE
#include "vulkan.h"

#include <memory>

class Texture;
class TextureCache;

class TextureEnhancer
{
public:
	static constexpr u32 None = ~0u;

	TextureEnhancer();
	~TextureEnhancer();

	// The renderer's, or null
	static TextureEnhancer *Instance() { return instance; }
	static bool enabled() { return config::TextureUpscaleGpu != 0; }

	// Before a frame is parsed. True: the setting changed, and the textures have to be made again.
	bool settingChanged() const;
	void update(FlightManager *flightManager);
	// The device must be idle.
	void term();

	// A texture has a new picture. data: its texels as uploaded
	void defined(Texture *texture, u32 width, u32 height, u32 levels, vk::Format format, const void *data, size_t size);
	void forget(Texture *texture);
	// A polygon of this frame reads it
	void used(const Texture *texture, TSP tsp);
	// What a polygon reads in the texture's place, or null
	vk::ImageView view(const Texture *texture) const;

	// Once per picture, outside of any render pass, in the command buffer of the texture uploads
	void record(vk::CommandBuffer commandBuffer, TextureCache& textureCache, const rend_context& context);

private:
	struct Impl;
	std::unique_ptr<Impl> impl;
	static TextureEnhancer *instance;
};
#endif
