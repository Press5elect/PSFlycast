/*
	Copyright 2026 Press5elect and the PSFlyCast contributors

	This file is part of Flycast.

    Flycast is free software: you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation, either version 2 of the License, or
    (at your option) any later version.

    Flycast is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with Flycast.  If not, see <https://www.gnu.org/licenses/>.
 */
#include "gtest/gtest.h"
#include "types.h"
#include "emulator.h"
#include "hw/mem/addrspace.h"
#include "hw/pvr/pvr_mem.h"
#include "oslib/oslib.h"
#include "cfg/option.h"
#include "rend/TexCache.h"
#include <memory>
#include <random>
#include <vector>

// The video RAM pages of the textures are protected, and a write to one of them invalidates its textures
class TexCacheLockTest : public ::testing::Test
{
protected:
	struct TestTexture : BaseTextureCacheData
	{
		TestTexture(u32 address, u32 bytes) : BaseTextureCacheData(TSP{}, TCW{}, 0)
		{
			startAddress = mmStartAddress = address;
			size = bytes;
			dirty = 1;	// not protected yet
		}
		std::string GetId() override { return "test"; }
		void UploadToGPU(int, int, const u8 *, bool, bool) override {}
	};

	void SetUp() override
	{
		if (!addrspace::reserve())
			die("addrspace::reserve failed");
		os_InstallFaultHandler();
		emu.init(DC_PLATFORM_DREAMCAST);
		FrameCount = 1;
	}
	void TearDown() override
	{
		emu.term();
		os_UninstallFaultHandler();
	}

	static void write(u32 offset) {
		*(volatile u8 *)&addrspace::ram_base[0x04000000 + offset] = 1;
	}
	static u32 firstPage(const TestTexture& t) { return t.startAddress / PAGE_SIZE; }
	static u32 lastPage(const TestTexture& t) { return (t.startAddress + t.size - 1) / PAGE_SIZE; }
};

TEST_F(TexCacheLockTest, SharedPages)
{
	if (!addrspace::virtmemEnabled())
		GTEST_SKIP();
	// b starts in the last page of a
	TestTexture a(0x100000, PAGE_SIZE * 8 + 100);
	TestTexture b(0x100000 + PAGE_SIZE * 8 + 200, PAGE_SIZE * 4);
	a.dirty = b.dirty = 0;
	a.protectVRam();
	b.protectVRam();
	write(0x100000 + PAGE_SIZE * 2);
	ASSERT_NE(0u, a.dirty);
	ASSERT_EQ(0u, b.dirty);
	// The page they share is still watched for b
	write(0x100000 + PAGE_SIZE * 8);
	ASSERT_NE(0u, b.dirty);
	// Both again
	a.dirty = b.dirty = 0;
	a.protectVRam();
	b.protectVRam();
	write(0x100000 + PAGE_SIZE * 8);
	ASSERT_NE(0u, a.dirty);
	ASSERT_NE(0u, b.dirty);
}

TEST_F(TexCacheLockTest, RandomWrites)
{
	if (!addrspace::virtmemEnabled())
		GTEST_SKIP();
	std::mt19937 rng(1234);
	std::vector<std::unique_ptr<TestTexture>> textures;
	for (int i = 0; i < 40; i++)
	{
		const u32 bytes = 32 << (rng() % 15);
		// close to each other and to the end of the video RAM
		const u32 address = (VRAM_SIZE - 0x100000 + rng() % (0x100000 - bytes)) & ~7;
		textures.push_back(std::make_unique<TestTexture>(address, bytes));
	}
	for (int i = 0; i < 20000; i++)
	{
		TestTexture& t = *textures[rng() % textures.size()];
		switch (rng() % 8)
		{
		case 0:
			t.unprotectVRam();
			t.dirty = 1;
			break;
		case 1:
			{
				const u32 address = VRAM_SIZE - 0x100000 + rng() % 0x100000;
				const u32 page = address / PAGE_SIZE;
				write(address);
				for (const auto& o : textures)
					if (page >= firstPage(*o) && page <= lastPage(*o))
						ASSERT_NE(0u, o->dirty) << "step " << i;
				break;
			}
		default:
			t.dirty = 0;
			t.protectVRam();
			break;
		}
	}
	for (auto& t : textures)
		t->unprotectVRam();
}

// A rewritten texture is only upscaled again if its picture has changed
class TexUpscaleTest : public TexCacheLockTest
{
protected:
	struct TestTexture : BaseTextureCacheData
	{
		TestTexture(TSP tsp, TCW tcw) : BaseTextureCacheData(tsp, tcw, 0) {}
		std::string GetId() override { return "test"; }
		void UploadToGPU(int w, int h, const u8 *data, bool, bool) override {
			uploads++;
			uploaded.assign((const u32 *)data, (const u32 *)data + (tex_type == TextureType::_8888 ? w * h : 0));
		}
		int uploads = 0;
		std::vector<u32> uploaded;
	};

	void SetUp() override {
		TexCacheLockTest::SetUp();
		config::TextureUpscale.override(2);
		config::MaxFilteredTextureSize.override(256);
	}
	void TearDown() override {
		config::TextureUpscale.reset();
		config::MaxFilteredTextureSize.reset();
		TexCacheLockTest::TearDown();
	}

	static TCW makeTcw(u32 fmt)
	{
		TCW tcw{};
		tcw.PixelFmt = fmt;
		tcw.TexAddr = 0x100000 >> 3;
		return tcw;
	}
	static void fill(u8 seed) {
		for (u32 i = 0; i < 64 * 64 * 2; i++)
			vram[0x100000 + i] = (u8)(i * 7 + seed);
	}
	// what a new texture would show
	static std::vector<u32> freshPicture(TSP tsp, TCW tcw)
	{
		TestTexture t(tsp, tcw);
		EXPECT_TRUE(t.Update());
		std::vector<u32> pixels = t.uploaded;
		t.unprotectVRam();
		return pixels;
	}
};

TEST_F(TexUpscaleTest, SkipUnchanged)
{
	if (!addrspace::virtmemEnabled())
		GTEST_SKIP();
	TSP tsp{};
	tsp.TexU = tsp.TexV = 3;	// 64x64
	const TCW tcw = makeTcw(Pixel1555);
	fill(1);
	TestTexture t(tsp, tcw);
	ASSERT_TRUE(t.Update());
	ASSERT_EQ(1, t.uploads);
	ASSERT_EQ(128u * 128u, t.uploaded.size());
	// same picture
	t.invalidate();
	ASSERT_TRUE(t.Update());
	ASSERT_EQ(1, t.uploads);
	ASSERT_EQ(0u, t.dirty);
	ASSERT_NE(nullptr, t.lock_block);	// still watched
	ASSERT_EQ(TextureType::_8888, t.tex_type);
	// one pixel changes, then changes back
	const u8 old = vram[0x100000 + 1234];
	for (int i = 0; i < 2; i++)
	{
		t.invalidate();
		vram[0x100000 + 1234] = i == 0 ? old ^ 0xff : old;
		ASSERT_TRUE(t.Update());
		ASSERT_EQ(2 + i, t.uploads);
		ASSERT_EQ(freshPicture(tsp, tcw), t.uploaded);
	}
	// another scale
	config::TextureUpscale.override(3);
	t.invalidate();
	ASSERT_TRUE(t.Update());
	ASSERT_EQ(4, t.uploads);
	ASSERT_EQ(192u * 192u, t.uploaded.size());
	// not upscaled, then upscaled again
	config::TextureUpscale.override(1);
	t.invalidate();
	ASSERT_TRUE(t.Update());
	ASSERT_EQ(5, t.uploads);
	config::TextureUpscale.override(3);
	t.invalidate();
	ASSERT_TRUE(t.Update());
	ASSERT_EQ(6, t.uploads);
	t.unprotectVRam();
}
