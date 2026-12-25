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
