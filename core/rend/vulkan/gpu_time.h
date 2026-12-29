/*
	PSFlyCast - how long the graphics chip works.

	Copyright 2026 Press5elect and the PSFlyCast contributors
	SPDX-License-Identifier: GPL-2.0-or-later

	For the overlay's GPU usage. Every submission to the graphics queue gets a timestamp before its
	first command buffer and one after its last (two small command buffers of their own, so that the
	renderers know nothing of it), and the time covered by any of them is added up: work that
	overlaps counts once. Measured only while the overlay (wanted) or the texture upscaling (wantedToo)
	asks for it, else nothing is recorded.
*/
#pragma once
#include "vulkan.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <vector>

namespace gputime
{
inline std::atomic<bool> wanted{false};			// the overlay shows it
inline std::atomic<bool> wantedToo{false};		// the texture upscaling shares what is left (texture_enhancer.cpp)
inline std::atomic<uint64_t> busyNs{0};			// only grows

class Timer
{
public:
	void init(vk::Device device, vk::PhysicalDevice physicalDevice, uint32_t queueFamily)
	{
		term();
		const uint32_t bits = physicalDevice.getQueueFamilyProperties()[queueFamily].timestampValidBits;
		period = physicalDevice.getProperties().limits.timestampPeriod;
		if (bits < 36 || period <= 0)
			return;
		mask = bits >= 64 ? ~(uint64_t)0 : ((uint64_t)1 << bits) - 1;
		try {
			queries = device.createQueryPoolUnique(vk::QueryPoolCreateInfo({}, vk::QueryType::eTimestamp, Slots * 2));
			pool = device.createCommandPoolUnique(vk::CommandPoolCreateInfo(
					vk::CommandPoolCreateFlagBits::eTransient | vk::CommandPoolCreateFlagBits::eResetCommandBuffer, queueFamily));
			buffers = device.allocateCommandBuffers(vk::CommandBufferAllocateInfo(*pool, vk::CommandBufferLevel::ePrimary, Slots * 2));
			this->device = device;
		} catch (const vk::SystemError&) {
			term();
		}
	}

	// Before the device goes, with nothing of it running.
	void term()
	{
		buffers.clear();
		pool.reset();
		queries.reset();
		device = nullptr;
		first = next = 0;
		lastEnd = 0;
		slots = {};
	}

	// Around a submission's command buffers.
	void wrap(std::vector<vk::CommandBuffer>& submitted)
	{
		if (!device || submitted.empty())
			return;
		collect();
		// (Half of the slots at most are out, so that a slot's command buffers have long ended when it is
		// used again.) Too many are: this submission is not measured.
		if ((!wanted.load(std::memory_order_relaxed) && !wantedToo.load(std::memory_order_relaxed)) || next - first >= Slots / 2)
			return;
		const uint32_t slot = (uint32_t)(next % Slots);
		try {
			const vk::CommandBuffer before = buffers[slot * 2], after = buffers[slot * 2 + 1];
			before.begin(vk::CommandBufferBeginInfo(vk::CommandBufferUsageFlagBits::eOneTimeSubmit));
			before.resetQueryPool(*queries, slot * 2, 2);
			before.writeTimestamp(vk::PipelineStageFlagBits::eTopOfPipe, *queries, slot * 2);
			before.end();
			after.begin(vk::CommandBufferBeginInfo(vk::CommandBufferUsageFlagBits::eOneTimeSubmit));
			after.writeTimestamp(vk::PipelineStageFlagBits::eBottomOfPipe, *queries, slot * 2 + 1);
			after.end();
			submitted.insert(submitted.begin(), before);
			submitted.push_back(after);
			next++;
		} catch (const vk::SystemError&) {
			// Not measured from here on; the submission goes as it was.
			device = nullptr;
		}
	}

private:
	static constexpr uint32_t Slots = 64;	// a frame has two to four submissions, and three frames are under way at most

	void collect()
	{
		while (first < next)
		{
			const uint32_t slot = (uint32_t)(first % Slots);
			std::array<uint64_t, 4> data{};	// begin, available, end, available
			const VkResult r = VULKAN_HPP_DEFAULT_DISPATCHER.vkGetQueryPoolResults(device, *queries, slot * 2, 2, sizeof(data), data.data(),
					sizeof(uint64_t) * 2, VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WITH_AVAILABILITY_BIT);
			// The slot's last measurement is there until the graphics chip reaches the reset: not this one.
			if ((r != VK_SUCCESS && r != VK_NOT_READY) || data[1] == 0 || data[3] == 0 || data[0] == slots[slot])
				break;
			slots[slot] = data[0];
			first++;
			const uint64_t begin = data[0] & mask, end = data[2] & mask;
			// (A counter that wrapped, a clock that went back, or what was in a query never used before:
			// not counted.)
			const double most = 1e9 / period;	// a second
			if (end < begin || (double)(end - begin) > most || (lastEnd > end && (double)(lastEnd - end) > most))
			{
				lastEnd = 0;
				continue;
			}
			const uint64_t from = std::max(begin, lastEnd);
			if (end > from)
			{
				busyNs.fetch_add((uint64_t)((double)(end - from) * period), std::memory_order_relaxed);
				lastEnd = end;
			}
		}
	}

	vk::Device device;
	vk::UniqueQueryPool queries;
	vk::UniqueCommandPool pool;
	std::vector<vk::CommandBuffer> buffers;
	std::array<uint64_t, Slots> slots{};	// each slot's last begin
	uint64_t first = 0, next = 0;			// the submissions not read yet
	uint64_t mask = 0, lastEnd = 0;
	float period = 1;
};
}
