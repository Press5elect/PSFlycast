/*
	PSFlyCast - larger versions of the game's textures, drawn by the graphics chip.

	Copyright 2026 Press5elect and the PSFlyCast contributors
	SPDX-License-Identifier: GPL-3.0-or-later

	See texture_enhancer.h. RTE decides which texture is redrawn when, and records it; this gives it
	Flycast's textures, and the time it may take.
*/
#ifdef USE_RTE
#include "texture_enhancer.h"
#include "texture.h"
#include "gpu_time.h"
#include "log/Log.h"
#ifdef USE_PS5
#include "ps5_diag.h"
#endif

#include "rte/classifier.h"
#include "rte/identity.h"
#include "rte/reference.h"
#include "rte/scheduler.h"
#include "rte/vk.h"

#include <xxhash.h>

#include <algorithm>
#include <chrono>
#include <cstdarg>
#include <cmath>
#include <cstring>
#include <unordered_map>
#include <unordered_set>

TextureEnhancer *TextureEnhancer::instance;

namespace
{
// Textures known at once: more than a game keeps
constexpr u32 Objects = 4096;
constexpr u32 Factor = 4;
// The images' memory. The least recently drawn go first.
constexpr u64 Budget = 2048ull << 20;
// A picture is redrawn once it has been the same for this many frames: what is animated isn't.
constexpr u32 StableFrames = 15;
// The network's share of a frame, ms: half of what the graphics chip has left, between these. The
// least is what OGBox gives it, which held 60 frames a second on the console.
constexpr double LeastMs = 2, MostMs = 8;
constexpr u32 MeasureFrames = 30;
constexpr u32 LogFrames = 600;

void say(const char *format, ...)
{
	char line[512];
	va_list args;
	va_start(args, format);
	vsnprintf(line, sizeof(line), format, args);
	va_end(args);
#ifdef USE_PS5
	ps5::diag::mark("textures: %s", line);
#else
	NOTICE_LOG(RENDERER, "textures: %s", line);
#endif
}

// What RTE is done with, kept until the frames that use it are over
class Retired : public Deletable
{
public:
	explicit Retired(const rte::vk::Retired& handles) : handles(handles) {}
	~Retired() override { destroy(handles); }

	static void destroy(const rte::vk::Retired& handles)
	{
		const vk::Device device = VulkanContext::Instance()->GetDevice();
		device.destroyImageView(handles.view);
		device.destroyImage(handles.image);
		device.destroyBuffer(handles.buffer);
		device.freeMemory(handles.memory);
		device.destroyDescriptorPool(handles.pool);
	}

private:
	const rte::vk::Retired handles;
};
}

struct TextureEnhancer::Impl
{
	struct Picture
	{
		rte::Key key = 0;
		rte::TextureDesc desc;
		bool opaque = false;	// what RTE was told: nothing uses its alpha
		bool drawn = false;		// in this picture of the game
		bool alpha = false;		// something used its alpha, once
	};
	// The flat tiles a texture is read by, and which of their sides nothing continues
	struct Tile
	{
		enum { Left = 1, Top = 2, Right = 4, Bottom = 8 };
		u16 u0, v0, u1, v1;
		u8 sides;
	};
	struct Tiles
	{
		std::unordered_set<u64> known;
		std::vector<Tile> open;		// those with such sides
		// The image they were closed in, and how many of them
		u32 entry = None, generation = 0;
		size_t closed = 0;
		// One of those sides meets another tile on the screen
		bool joined = false;
	};

	int setting = 0;
	bool pictureAlpha = false;	// the game blends by the alpha of what is drawn already
	bool failed = false;		// this device can't: not tried again
	FlightManager *flightManager = nullptr;
	std::unique_ptr<rte::vk::Backend> backend;
	std::unique_ptr<rte::TextureScheduler> scheduler;
	std::vector<Texture *> textures;	// by RTE's object
	std::vector<Picture> pictures;	// too
	std::vector<u32> drawn;			// the pictures of this frame
	std::unordered_map<u32, Tiles> tiles;	// by RTE's object
	std::vector<u32> freeIds;
	TextureCache *textureCache = nullptr;

	double allowedMs = LeastMs;
	std::chrono::steady_clock::time_point measureBegan;
	u64 busyBegan = 0;
	double ownMs = 0;
	u32 measured = 0;
	u32 frames = 0;
	u32 kept = 0;		// textures of joined tiles, which Real-ESRGAN doesn't redraw

	static void retire(void *user, const rte::vk::Retired *retired)
	{
		FlightManager *manager = static_cast<Impl *>(user)->flightManager;
		if (manager != nullptr)
			manager->addToFlight(new Retired(*retired));
		else
			Retired::destroy(*retired);
	}

	static bool source(void *user, u32 id, rte::vk::Source *out)
	{
		Impl *self = static_cast<Impl *>(user);
		Texture *texture = id < self->textures.size() ? self->textures[id] : nullptr;
		if (texture == nullptr || !texture->enhancerSource(*out))
			return false;
		self->textureCache->SetInFlight(texture);
		if (self->pictures[id].opaque)
		{
			const vk::Device device = VulkanContext::Instance()->GetDevice();
			const vk::ComponentMapping noAlpha(vk::ComponentSwizzle::eIdentity, vk::ComponentSwizzle::eIdentity,
					vk::ComponentSwizzle::eIdentity, vk::ComponentSwizzle::eOne);
			rte::vk::Retired view{};
			view.view = device.createImageView(vk::ImageViewCreateInfo({}, out->image, vk::ImageViewType::e2D, (vk::Format)out->format,
					noAlpha, vk::ImageSubresourceRange(vk::ImageAspectFlagBits::eColor, 0, out->levels, 0, 1)));
			out->view = view.view;
			// (Until this frame is over)
			self->flightManager->addToFlight(new Retired(view));
		}
		return true;
	}

	void measure()
	{
		const auto now = std::chrono::steady_clock::now();
		const u64 busy = gputime::busyNs.load(std::memory_order_relaxed);
		ownMs += std::max(backend->gpuMs(), 0.0);
		if (measured++ < MeasureFrames)
			return;
		const double span = std::chrono::duration<double, std::milli>(now - measureBegan).count() / measured;
		const double used = (busy - busyBegan) / 1e6 / measured;
		// Nothing measured, or a pause within: the least
		if (busy == busyBegan || span > 100)
			allowedMs = LeastMs;
		else
			allowedMs = std::clamp((span - std::max(used - ownMs / measured, 0.0)) / 2, LeastMs, MostMs);
		measureBegan = now;
		busyBegan = busy;
		ownMs = 0;
		measured = 0;
	}

	static rte::Key keyOf(const Picture& picture) {
		return picture.opaque ? rte::key_nonzero(~picture.key) : picture.key;
	}

	static bool usesAlpha(int list, TSP tsp)
	{
		if (tsp.IgnoreTexA)
			return false;
		// Decal alpha; punch-through; source alpha, or its inverse
		return tsp.ShadInstr == 2 || list == ListType_Punch_Through
				|| (list == ListType_Translucent && (tsp.SrcInstr / 2 == 2 || tsp.DstInstr / 2 == 2));
	}

	void findAlpha(const rend_context& context)
	{
		const auto look = [this](int list, const BaseTextureCacheData *texture, TSP tsp) {
			const u32 id = texture == nullptr ? None : static_cast<const Texture *>(texture)->enhancerId;
			if (id == None)
				return;
			Picture& picture = pictures[id];
			if (!picture.drawn)
			{
				picture.drawn = true;
				drawn.push_back(id);
			}
			picture.alpha = picture.alpha || usesAlpha(list, tsp);
		};
		const std::pair<int, const std::vector<PolyParam>&> lists[] {
			{ ListType_Opaque, context.global_param_op },
			{ ListType_Punch_Through, context.global_param_pt },
			{ ListType_Translucent, context.global_param_tr },
		};
		for (const auto& [list, polys] : lists)
			for (const PolyParam& poly : polys)
			{
				if (poly.pcw.Texture)
				{
					look(list, poly.texture, poly.tsp);
					look(list, poly.texture1, poly.tsp1);
				}
				// The alpha that others left in the picture: any texture's counts
				if (list == ListType_Translucent && (poly.tsp.SrcInstr >= 6 || poly.tsp.DstInstr >= 6))
					pictureAlpha = true;
			}
		for (u32 id : drawn)
		{
			Picture& picture = pictures[id];
			picture.drawn = false;
			const bool opaque = !picture.alpha && !pictureAlpha;
			if (opaque != picture.opaque)
			{
				picture.opaque = opaque;
				scheduler->defined(id, keyOf(picture), picture.desc);
			}
		}
		drawn.clear();
	}

	static bool near(float a, float b) { return std::abs(a - b) < 1.f; }

	// The sides of a tile where the next texel of the texture is not the next one on the screen
	static u8 openSides(const TextureTile& tile, const std::vector<TextureTile>& all)
	{
		u8 sides = Tile::Left | Tile::Top | Tile::Right | Tile::Bottom;
		for (const TextureTile& other : all)
		{
			if (other.texture != tile.texture)
				continue;
			if (other.v0 == tile.v0 && other.v1 == tile.v1 && near(other.y0, tile.y0) && near(other.y1, tile.y1))
			{
				if (other.u1 == tile.u0 && near(other.x1, tile.x0))
					sides &= ~Tile::Left;
				if (other.u0 == tile.u1 && near(other.x0, tile.x1))
					sides &= ~Tile::Right;
			}
			if (other.u0 == tile.u0 && other.u1 == tile.u1 && near(other.x0, tile.x0) && near(other.x1, tile.x1))
			{
				if (other.v1 == tile.v0 && near(other.y1, tile.y0))
					sides &= ~Tile::Top;
				if (other.v0 == tile.v1 && near(other.y0, tile.y1))
					sides &= ~Tile::Bottom;
			}
		}
		return sides;
	}

	static bool meets(const TextureTile& tile, u8 sides, const std::vector<TextureTile>& all)
	{
		for (const TextureTile& other : all)
		{
			const bool besides = std::min(tile.y1, other.y1) - std::max(tile.y0, other.y0) > 1.f;
			const bool above = std::min(tile.x1, other.x1) - std::max(tile.x0, other.x0) > 1.f;
			if ((besides && (((sides & Tile::Left) && near(other.x1, tile.x0)) || ((sides & Tile::Right) && near(other.x0, tile.x1))))
				|| (above && (((sides & Tile::Top) && near(other.y1, tile.y0)) || ((sides & Tile::Bottom) && near(other.y0, tile.y1)))))
				return true;
		}
		return false;
	}

	bool joined(u32 id) const
	{
		const auto it = tiles.find(id);
		return it != tiles.end() && it->second.joined;
	}

	void addTiles(const std::vector<TextureTile>& all)
	{
		for (const TextureTile& tile : all)
		{
			const u32 id = static_cast<const Texture *>(tile.texture)->enhancerId;
			if (id == None)
				continue;
			Tiles& of = tiles[id];
			if (!of.known.insert(tile.u0 | (u64)tile.v0 << 16 | (u64)tile.u1 << 32 | (u64)tile.v1 << 48).second)
				continue;
			const u8 sides = openSides(tile, all);
			if (sides != 0)
			{
				of.open.push_back({ tile.u0, tile.v0, tile.u1, tile.v1, sides });
				of.joined = of.joined || meets(tile, sides, all);
			}
		}
	}

	// In the upscaled images, the half texel along a tile's open sides becomes what is at the centre of
	// the tile's last texels
	void closeTiles(vk::CommandBuffer commandBuffer)
	{
		for (auto& [id, of] : tiles)
		{
			const rte::TextureState& state = scheduler->state(id);
			if (of.open.empty() || state.link == 0 || scheduler->cache().entry(state.link - 1).gen != state.linkGen)
				continue;
			const u32 entry = state.link - 1;
			if (of.entry != entry || of.generation != state.linkGen)
			{
				of.entry = entry;
				of.generation = state.linkGen;
				of.closed = 0;
			}
			const rte::vk::EntryImage *image = backend->entry(entry);
			if (of.closed == of.open.size() || image == nullptr)
				continue;
			std::vector<vk::ImageCopy> left, right, top, bottom;
			// (The level below the last larger one is the game's own.)
			for (u32 level = 0; level < image->shift; level++)
			{
				const int scale = image->factor >> level;
				const auto copy = [level](std::vector<vk::ImageCopy>& to, int fromX, int fromY, int toX, int toY, u32 width, u32 height) {
					const vk::ImageSubresourceLayers layers(vk::ImageAspectFlagBits::eColor, level, 0, 1);
					to.emplace_back(layers, vk::Offset3D(fromX, fromY, 0), layers, vk::Offset3D(toX, toY, 0), vk::Extent3D(width, height, 1));
				};
				for (size_t i = of.closed; i < of.open.size(); i++)
				{
					const Tile& tile = of.open[i];
					const int u0 = tile.u0 * scale, v0 = tile.v0 * scale;
					const int u1 = tile.u1 * scale, v1 = tile.v1 * scale;
					for (int n = 0; n < scale / 2; n++)
					{
						if (tile.sides & Tile::Left)
							copy(left, u0 + scale / 2, v0, u0 + n, v0, 1, v1 - v0);
						if (tile.sides & Tile::Right)
							copy(right, u1 - 1 - scale / 2, v0, u1 - 1 - n, v0, 1, v1 - v0);
						if (tile.sides & Tile::Top)
							copy(top, u0, v0 + scale / 2, u0, v0 + n, u1 - u0, 1);
						if (tile.sides & Tile::Bottom)
							copy(bottom, u0, v1 - 1 - scale / 2, u0, v1 - 1 - n, u1 - u0, 1);
					}
				}
			}
			of.closed = of.open.size();
			vk::ImageMemoryBarrier barrier(vk::AccessFlagBits::eShaderRead, vk::AccessFlagBits::eTransferRead | vk::AccessFlagBits::eTransferWrite,
					vk::ImageLayout::eShaderReadOnlyOptimal, vk::ImageLayout::eGeneral, vk::QueueFamilyIgnored, vk::QueueFamilyIgnored,
					image->image, vk::ImageSubresourceRange(vk::ImageAspectFlagBits::eColor, 0, image->shift, 0, 1));
			const auto shaders = vk::PipelineStageFlagBits::eFragmentShader | vk::PipelineStageFlagBits::eComputeShader;
			commandBuffer.pipelineBarrier(shaders, vk::PipelineStageFlagBits::eTransfer, {}, nullptr, nullptr, barrier);
			barrier.oldLayout = vk::ImageLayout::eGeneral;
			barrier.srcAccessMask = barrier.dstAccessMask;
			for (const auto *regions : { &left, &right, &top, &bottom })
			{
				if (regions->empty())
					continue;
				commandBuffer.copyImage(image->image, vk::ImageLayout::eGeneral, image->image, vk::ImageLayout::eGeneral, *regions);
				// (One side after the other: the rows take the corners along.)
				commandBuffer.pipelineBarrier(vk::PipelineStageFlagBits::eTransfer, vk::PipelineStageFlagBits::eTransfer, {}, nullptr, nullptr, barrier);
			}
			barrier.newLayout = vk::ImageLayout::eShaderReadOnlyOptimal;
			barrier.dstAccessMask = vk::AccessFlagBits::eShaderRead;
			commandBuffer.pipelineBarrier(vk::PipelineStageFlagBits::eTransfer, shaders, {}, nullptr, nullptr, barrier);
		}
	}

	class Executor final : public rte::vk::BackendExecutor
	{
	public:
		Executor(Impl& impl, VkCommandBuffer commandBuffer, const Hooks& hooks)
			: BackendExecutor(*impl.backend, commandBuffer, hooks), impl(impl), scale(MostMs / impl.allowedMs) {}
		// RTE's share of a frame is fixed: work that seems longer by as much as less time is allowed
		double nsPerPx(rte::Algo algo) override
		{
			const double ns = BackendExecutor::nsPerPx(algo);
			return (ns > 0 ? ns : 4) * scale;
		}
		double nsPerNetUnit() override
		{
			const double ns = BackendExecutor::nsPerNetUnit();
			return (ns > 0 ? ns : 25) * scale;
		}
		// The network looks far around each texel, past the tiles' borders: joined tiles would no longer
		// match each other. They keep the edge filter's image.
		u32 netBegin(const rte::Job& job) override
		{
			if (!impl.joined(job.id))
				return BackendExecutor::netBegin(job);
			impl.kept++;
			return 0;
		}
		bool make(const rte::Job& job) override
		{
			if (job.net == 0 || !impl.joined(job.id))
				return BackendExecutor::make(job);
			impl.kept++;
			return false;
		}

	private:
		Impl& impl;
		const double scale;
	};
};

TextureEnhancer::TextureEnhancer() : impl(std::make_unique<Impl>())
{
	instance = this;
}

TextureEnhancer::~TextureEnhancer()
{
	term();
	if (instance == this)
		instance = nullptr;
}

bool TextureEnhancer::settingChanged() const
{
	return impl->setting != config::TextureUpscaleGpu;
}

void TextureEnhancer::term()
{
	for (Texture *texture : impl->textures)
		if (texture != nullptr)
			texture->enhancerId = None;
	impl->textures.clear();
	impl->tiles.clear();
	impl->pictures.clear();
	impl->pictureAlpha = false;
	impl->freeIds.clear();
	impl->scheduler.reset();
	impl->flightManager = nullptr;
	impl->backend.reset();
	impl->setting = 0;
	gputime::wantedToo.store(false, std::memory_order_relaxed);
}

void TextureEnhancer::update(FlightManager *flightManager)
{
	if (!settingChanged())
		return;
	term();
	impl->setting = config::TextureUpscaleGpu;
	if (impl->setting == 0 || impl->failed)
		return;

	const auto began = std::chrono::steady_clock::now();
	VulkanContext *context = VulkanContext::Instance();
	rte::vk::Host host;
	host.getInstanceProcAddr = VULKAN_HPP_DEFAULT_DISPATCHER.vkGetInstanceProcAddr;
	host.instance = context->GetInstance();
	host.physicalDevice = context->GetPhysicalDevice();
	host.device = context->GetDevice();
	host.queueFamily = context->GetGraphicsQueueFamilyIndex();
	host.pipelineCache = context->GetPipelineCache();
	host.retire = Impl::retire;
	host.log = [](void *, const char *line) { say("%s", line); };
	host.user = impl.get();

	rte::Config config;
	config.factor = Factor;
	config.algo = impl->setting == 2 ? rte::Algo::Esr : rte::Algo::EdgeLanczos2;
	config.minSide = 8;
	config.stableFrames = StableFrames;
	config.budget = Budget;
	config.spread = impl->setting == 2;
	config.spreadMs = MostMs;

	std::string why;
	impl->backend = rte::vk::Backend::create(host, config.entries, config.sharpnessStops, &why);
	if (impl->backend == nullptr || (config.spread && !impl->backend->caps().esr))
	{
		say("they can't be upscaled by this graphics driver (%s)", why.empty() ? "Real-ESRGAN" : why.c_str());
		impl->backend.reset();
		impl->failed = true;
		return;
	}
	if (config.spread)
		rte::esr_words();	// the network's weights, unpacked now: 20 ms and more that a picture would wait for
	impl->flightManager = flightManager;
	impl->backend->logCaps();
	impl->scheduler = std::make_unique<rte::TextureScheduler>(config, Objects);
	impl->textures.assign(Objects, nullptr);
	impl->pictures.assign(Objects, {});
	for (u32 id = Objects; id-- > 0; )
		impl->freeIds.push_back(id);
	impl->allowedMs = LeastMs;
	impl->measured = impl->frames = impl->kept = 0;
	impl->ownMs = 0;
	impl->measureBegan = std::chrono::steady_clock::now();
	impl->busyBegan = gputime::busyNs.load(std::memory_order_relaxed);
	gputime::wantedToo.store(config.spread, std::memory_order_relaxed);
	say("upscaled %u times by the graphics chip (RTE by Press5elect), %s, %u MiB at most, ready in %.0f ms", Factor,
			config.spread ? "Real-ESRGAN" : "edge-keeping", (u32)(Budget >> 20),
			std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - began).count());
}

void TextureEnhancer::defined(Texture *texture, u32 width, u32 height, u32 levels, vk::Format format, const void *data, size_t size)
{
	if (impl->scheduler == nullptr)
		return;
	rte::TextureDesc desc;
	desc.w = width;
	desc.h = height;
	desc.levels = levels;
	if (!rte::size_ok(width, height, impl->scheduler->config()) || texture->tcw.PixelFmt == PixelBumpMap
			|| format == vk::Format::eR8Unorm)
	{
		forget(texture);
		return;
	}
	if (texture->enhancerId == None)
	{
		if (impl->freeIds.empty())
			return;
		texture->enhancerId = impl->freeIds.back();
		impl->freeIds.pop_back();
		impl->textures[texture->enhancerId] = texture;
	}
	const u64 seed = width | (u64)height << 16 | (u64)levels << 32 | (u64)format << 40;
	const rte::Key key = rte::key_nonzero(XXH3_64bits_withSeed(data, size, seed));
	Impl::Picture& picture = impl->pictures[texture->enhancerId];
	if (picture.key != key)
	{
		impl->tiles.erase(texture->enhancerId);
		// (Another picture of the same texture is most likely used the same way.)
		picture.alpha = false;
		picture.key = key;
	}
	picture.desc = desc;
	impl->scheduler->defined(texture->enhancerId, Impl::keyOf(picture), desc);
}

void TextureEnhancer::forget(Texture *texture)
{
	const u32 id = texture->enhancerId;
	if (id == None)
		return;
	texture->enhancerId = None;
	if (impl->scheduler == nullptr)
		return;
	impl->scheduler->released(id);
	impl->tiles.erase(id);
	impl->textures[id] = nullptr;
	impl->pictures[id] = {};
	impl->freeIds.push_back(id);
}

void TextureEnhancer::used(const Texture *texture, TSP tsp)
{
	if (texture->enhancerId == None || impl->scheduler == nullptr)
		return;
	// A mirrored texture continues with the texel at its edge, as a clamped one
	const u8 clamp = (u8)((tsp.ClampU | tsp.FlipU) | (tsp.ClampV | tsp.FlipV) << 1);
	impl->scheduler->touched(texture->enhancerId, clamp);
}

vk::ImageView TextureEnhancer::view(const Texture *texture) const
{
	if (texture->enhancerId == None || impl->scheduler == nullptr)
		return {};
	const rte::TextureState& state = impl->scheduler->state(texture->enhancerId);
	if (state.link == 0 || impl->scheduler->cache().entry(state.link - 1).gen != state.linkGen)
		return {};
	const rte::vk::EntryImage *image = impl->backend->entry(state.link - 1);
	return image == nullptr ? vk::ImageView() : vk::ImageView(image->view);
}

void TextureEnhancer::record(vk::CommandBuffer commandBuffer, TextureCache& textureCache, const rend_context& context)
{
	if (impl->scheduler == nullptr)
		return;
	impl->measure();
	impl->textureCache = &textureCache;
	rte::vk::BackendExecutor::Hooks hooks;
	hooks.source = Impl::source;
	hooks.user = impl.get();
	Impl::Executor executor(*impl, commandBuffer, hooks);
	impl->addTiles(context.textureTiles);
	impl->findAlpha(context);
	impl->scheduler->frameEnd(executor);
	impl->closeTiles(commandBuffer);
	impl->backend->finishFrame(commandBuffer);

	if (++impl->frames % LogFrames == 0)
	{
		const rte::Stats& stats = impl->scheduler->stats();
		const rte::vk::Backend::GpuStats gpu = impl->backend->gpuStats(true);
		if (stats.made != 0 || stats.upgraded != 0 || stats.failed != 0 || stats.evicted != 0)
			say("%u upscaled, %u redrawn by Real-ESRGAN, %u of tiles not redrawn, %u had their image already, %u let go, %u failed; %u MiB; "
					"%.2f ms of the graphics chip a frame (%.2f at most, %.1f allowed), %.1f ns a layer and texel",
					stats.made, stats.upgraded, impl->kept, stats.reused, stats.evicted, stats.failed + stats.upFailed - impl->kept,
					(u32)(impl->backend->bytesHeld() >> 20), gpu.frames ? gpu.msSum / gpu.frames : 0.0, gpu.msMax,
					impl->allowedMs, gpu.nsPerNetUnit);
		impl->scheduler->resetStats();
		impl->kept = 0;
	}
}
#endif
