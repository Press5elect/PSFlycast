/*
    Created on: Oct 2, 2019

	Copyright 2019 flyinghead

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
#include <chrono>
#include "vulkan_context.h"
#include "vulkan_renderer.h"
#include "imgui.h"
#include "imgui_impl_vulkan.h"
#include "ui/gui.h"
#ifdef USE_SDL
#include <sdl/sdl.h>
#include <SDL_vulkan.h>
#endif
#include "compiler.h"
#include "utils.h"
#include "emulator.h"
#include "oslib/oslib.h"
#include "oslib/directory.h"
#include "vulkan_driver.h"
#include "rend/transform_matrix.h"
#include "swappyvk.h"
#include "frame_counters.h"
#if defined(__ANDROID__) && HOST_CPU == CPU_ARM64
#include "adreno.h"
#endif

#if VULKAN_HPP_DISPATCH_LOADER_DYNAMIC == 1
VULKAN_HPP_DEFAULT_DISPATCH_LOADER_DYNAMIC_STORAGE
#endif

#include <memory>
#include <set>
#include <vulkan/vulkan_format_traits.hpp>
#include <algorithm>
#include <cmath>
#include <cstring>

void ReInitOSD();

#ifdef VK_DEBUG
#ifndef __ANDROID__
static vk::Bool32 debugUtilsMessengerCallback(vk::DebugUtilsMessageSeverityFlagBitsEXT messageSeverity, vk::DebugUtilsMessageTypeFlagsEXT messageTypes,
									 vk::DebugUtilsMessengerCallbackDataEXT const *pCallbackData, void * /*pUserData*/)
{
	std::string msg = vk::to_string(static_cast<vk::DebugUtilsMessageSeverityFlagBitsEXT>(messageSeverity)) + ": "
			+ vk::to_string(static_cast<vk::DebugUtilsMessageTypeFlagsEXT>(messageTypes)) + ": ";
	if (pCallbackData->pMessageIdName)
		msg += std::string("messageIDName=") + pCallbackData->pMessageIdName + " ";
//	msg += std::string("messageIdNumber=") + pCallbackData->messageIdNumber + " ";
	if (pCallbackData->pMessage)
		msg += pCallbackData->pMessage;
	/* TODO
	if (0 < pCallbackData->queueLabelCount)
	{
		std::cerr << "\t" << "Queue Labels:\n";
		for (uint8_t i = 0; i < pCallbackData->queueLabelCount; i++)
		{
			std::cerr << "\t\t" << "lableName = <" << pCallbackData->pQueueLabels[i].pLabelName << ">\n";
		}
	}
	if (0 < pCallbackData->cmdBufLabelCount)
	{
		std::cerr << "\t" << "CommandBuffer Labels:\n";
		for (uint8_t i = 0; i < pCallbackData->cmdBufLabelCount; i++)
		{
			std::cerr << "\t\t" << "labelName = <" << pCallbackData->pCmdBufLabels[i].pLabelName << ">\n";
		}
	}
	if (0 < pCallbackData->objectCount)
	{
		std::cerr << "\t" << "Objects:\n";
		for (uint8_t i = 0; i < pCallbackData->objectCount; i++)
		{
			std::cerr << "\t\t" << "Object " << i << "\n";
			std::cerr << "\t\t\t" << "objectType   = " << vk::to_string(static_cast<vk::ObjectType>(pCallbackData->pObjects[i].objectType)) << "\n";
			std::cerr << "\t\t\t" << "objectHandle = " << pCallbackData->pObjects[i].objectHandle << "\n";
			if (pCallbackData->pObjects[i].pObjectName)
			{
				std::cerr << "\t\t\t" << "objectName   = <" << pCallbackData->pObjects[i].pObjectName << ">\n";
			}
		}
	}
	*/
	switch (static_cast<vk::DebugUtilsMessageSeverityFlagBitsEXT>(messageSeverity))
	{
	case vk::DebugUtilsMessageSeverityFlagBitsEXT::eVerbose:
		DEBUG_LOG(RENDERER, "%s", msg.c_str());
		break;
	case vk::DebugUtilsMessageSeverityFlagBitsEXT::eInfo:
		INFO_LOG(RENDERER, "%s", msg.c_str());
		break;
	case vk::DebugUtilsMessageSeverityFlagBitsEXT::eWarning:
		WARN_LOG(RENDERER, "%s", msg.c_str());
		break;
	case vk::DebugUtilsMessageSeverityFlagBitsEXT::eError:
	default:
		ERROR_LOG(RENDERER, "%s", msg.c_str());
		break;
	}
	return VK_FALSE;
}
#else
#if HOST_CPU == CPU_ARM
__attribute__((pcs("aapcs-vfp")))
#endif
static VkBool32 debugReportCallback(VkDebugReportFlagsEXT flags, VkDebugReportObjectTypeEXT objectType, uint64_t object, size_t location, int32_t messageCode,
		const char* pLayerPrefix, const char* pMessage, void* /*pUserData*/)
{
	std::string msg = pMessage;
	if (flags & VK_DEBUG_REPORT_ERROR_BIT_EXT)
		ERROR_LOG(RENDERER, "%s", msg.c_str());
	else if (flags & VK_DEBUG_REPORT_WARNING_BIT_EXT)
		WARN_LOG(RENDERER, "%s", msg.c_str());
	else if (flags & (VK_DEBUG_REPORT_PERFORMANCE_WARNING_BIT_EXT | VK_DEBUG_REPORT_INFORMATION_BIT_EXT))
		NOTICE_LOG(RENDERER, "%s", msg.c_str());
	else
		NOTICE_LOG(RENDERER, "(d) %s", msg.c_str());

	return VK_FALSE;
}
#endif

static void CheckImGuiResult(VkResult err)
{
	if (err != VK_SUCCESS)
		WARN_LOG(RENDERER, "ImGui Vulkan error %d", err);
}
#endif

#if defined(__PROSPERO__)
#include "ps5_diag.h"
#include "ps5_frontend.h"
#include "ps5_fsr.h"
#include "ps5_border.h"
#include "ps5_framegen.h"
#include "ps5_hdr.h"
#include "ps5_aa.h"
#include "ps5_sinden.h"
#include "ps5_sinden_map.h"
#include <cerrno>
#define PS5_MARK(...) ps5::diag::mark(__VA_ARGS__)

// Why the display runs at the rate it does, in the boot log: what param.json
// asks for (the driver reads the same file), and what the driver said when the
// output did not go to 119.88 Hz (its line is in Flycast's log, on stderr).
static void ps5ReportRefreshRequest()
{
	if (FILE *f = fopen("/app0/sce_sys/param.json", "rb"))
	{
		char text[4096];
		const size_t length = fread(text, 1, sizeof(text) - 1, f);
		fclose(f);
		text[length] = '\0';
		const char *at = strstr(text, "\"attribute3\"");
		if (at != nullptr && (at = strchr(at, ':')) != nullptr)
			PS5_MARK("display: param.json attribute3 %#lx (0x80040 asks for 119.88 Hz)", strtoul(at + 1, nullptr, 0));
		else
			PS5_MARK("display: param.json has no attribute3");
	}
	else
		PS5_MARK("display: /app0/sce_sys/param.json cannot be read, so 119.88 Hz is not asked for");
	fflush(stderr);
	// The driver says on stderr why it did not take 119.88 Hz. stderr is
	// Flycast's log by now; a line left in a buffer is written out first.
	fflush(stdout);
	const std::string logPath = ps5::rootDir + "logs/flycast.log";
	if (FILE *log = fopen(logPath.c_str(), "r"))
	{
		char line[512];
		int lines = 0, said = 0;
		while (fgets(line, sizeof(line), log) != nullptr)
		{
			lines++;
			if (strstr(line, "wsi/") != nullptr || strstr(line, "videoout") != nullptr || strstr(line, "VideoOut") != nullptr)
			{
				line[strcspn(line, "\r\n")] = '\0';
				PS5_MARK("display: the driver: %s", line);
				said++;
			}
		}
		fclose(log);
		if (said == 0)
			PS5_MARK("display: the driver said nothing about the refresh rate (%d lines in Flycast's log so far)", lines);
	}
	else
		PS5_MARK("display: %s cannot be read: %s", logPath.c_str(), strerror(errno));
}
extern "C" VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL vk_icdGetInstanceProcAddr(VkInstance instance, const char *name);

// PS5: VK_KHR_display on VideoOut, as PS5_Vulkan's RADV smoke test drives it.
// The 4K mode with the highest refresh rate is taken. The driver lists a
// 119.88 Hz mode, first, only when the title's param.json asks for high frame
// rate output (attribute3 0x80040), the output takes it and the display is
// then measured refreshing at it; otherwise the one mode is 59.94 Hz. Once
// the output runs at 119.88 Hz it flips at every vblank whichever mode the
// surface names, so the faster mode is the one to take, and each frame of the
// game is then presented twice (the swap interval below): the Dreamcast is a
// 60 Hz machine, and FIFO presents pace it one frame every two vblanks, as
// they pace it one a vblank at 59.94 Hz, with a late frame costing 8 ms
// instead of 17.
static vk::UniqueSurfaceKHR createPs5DisplaySurface(vk::Instance instance)
{
	const auto physicalDevices = instance.enumeratePhysicalDevices();
	if (physicalDevices.empty())
		throw std::runtime_error("PS5: no Vulkan device");
	const vk::PhysicalDevice gpu = physicalDevices[0];
	const auto displays = gpu.getDisplayPropertiesKHR();
	if (displays.empty())
		throw std::runtime_error("PS5: no display");
	const auto modes = gpu.getDisplayModePropertiesKHR(displays[0].display);
	if (modes.empty())
		throw std::runtime_error("PS5: the display has no mode");
	const vk::DisplayModePropertiesKHR *best = &modes[0];
	auto score = [](const vk::DisplayModePropertiesKHR& m) {
		const auto& p = m.parameters;
		// The Settings' Output resolution, or else the largest; the fastest of those.
		const int area = (int)(p.visibleRegion.width * p.visibleRegion.height)
				+ ((int)p.visibleRegion.height == ps5::screenLines() ? 1 << 28 : 0);
		const int hz = (int)p.refreshRate;	// millihertz
		return (long long)area * 1000000 + hz;
	};
	for (const auto& mode : modes)
	{
		INFO_LOG(RENDERER, "PS5: display mode %u x %u @ %.3f Hz", mode.parameters.visibleRegion.width,
				mode.parameters.visibleRegion.height, mode.parameters.refreshRate / 1000.f);
		if (score(mode) > score(*best))
			best = &mode;
	}
	const vk::Extent2D extent = best->parameters.visibleRegion;
	settings.display.width = extent.width;
	settings.display.height = extent.height;
	settings.display.refreshRate = best->parameters.refreshRate / 1000.f;
	settings.display.uiScale = extent.height / 720.f;
	INFO_LOG(RENDERER, "PS5: using %u x %u @ %.3f Hz", extent.width, extent.height, settings.display.refreshRate);
	PS5_MARK("display: %u x %u at %.2f Hz (%d mode%s offered)", extent.width, extent.height,
			settings.display.refreshRate, (int)modes.size(), modes.size() == 1 ? "" : "s");
	ps5ReportRefreshRequest();
	vk::DisplaySurfaceCreateInfoKHR info(vk::DisplaySurfaceCreateFlagsKHR(), best->displayMode, 0, 0,
			vk::SurfaceTransformFlagBitsKHR::eIdentity, 1.0f, vk::DisplayPlaneAlphaFlagBitsKHR::eOpaque, extent);
	return instance.createDisplayPlaneSurfaceKHRUnique(info);
}

// RADV's VideoOut WSI (PS5_Mesa patch 0011, wsi_common_videoout.c). Weak, so
// that the title still links with a driver archive that lacks it; it is not
// called then.
extern "C" int wsi_videoout_set_queue_depth(int depth) __attribute__((weak));

// What the display really shows. Its mode says 119.88 Hz, and each frame of a
// 60 Hz machine is then presented twice. On some displays a present still
// takes a 60th of a second in that mode (a tester's: every game ran at 30),
// so the presents are counted while a game runs: when the frames wait for
// the display most of the time, and far fewer of them reach it in a second
// than its mode has refreshes, a frame is presented once from then on.
namespace ps5display
{
double waited;		// seconds spent waiting for a swapchain image, in this window
int flips;			// presents, in this window
std::chrono::steady_clock::time_point began;
bool counting;
int slow;			// windows in a row that found the display slower than its mode
bool once;			// one present a frame, whatever the mode says
bool said;

bool asked;			// whether the driver was asked how variable refresh went

// The frames queued for the screen ("Short display queue" in the Settings,
// off by default until the console has shown what it does here). Crux2's
// lesson (PS5_Mesa patch 0011): an acquire may wait while `depth` images are
// presented and not yet shown. Two a game frame while the game keeps up, so
// that what is shown follows the controls closely; while it is behind, all
// the images but one, so that a frame waiting for its vblank does not hold
// the next one back. 0 is the driver's own rule (only for a free image),
// which the menus, variable refresh and the setting off keep.
int queueDepth = -1;	// what the driver was last told; -1 nothing yet
int depthLines;			// the changes said in the boot log (the first few)
bool depthMissing;		// the driver has no such call (said once)

void setQueueDepth(int depth, int images, int presentsPerFrame, bool behind)
{
	depth = std::clamp(depth, 0, std::max(images - 1, 0));
	if (depth == queueDepth || (depth == 0 && queueDepth < 0))
		return;
	if (wsi_videoout_set_queue_depth == nullptr)
	{
		if (!depthMissing)
			PS5_MARK("display: this graphics driver cannot limit the frames queued for the screen "
					"(no wsi_videoout_set_queue_depth): the driver's own rule");
		depthMissing = true;
		queueDepth = depth;
		return;
	}
	const int result = wsi_videoout_set_queue_depth(depth);
	if (++depthLines <= 8)
		PS5_MARK("display: frames queued for the screen: %d of %d images (%s; %d present%s a frame)%s", depth, images,
				depth == 0 ? "the driver's own rule" : behind ? "the game is behind" : "the game keeps up",
				presentsPerFrame, presentsPerFrame == 1 ? "" : "s",
				result != 0 ? ": the driver refused it" : "");
	else if (depthLines == 9)
		PS5_MARK("display: the frames queued for the screen change often: not said again");
	queueDepth = depth;
}

// Present frames until what a closed game freed is given back (the objects
// wait for the frames that might still use them), then the memory line.
int memoryIn;

int perFrame(int swapInterval)
{
	if (!asked)
	{
		// The driver's display code leaves "on" here once the output has left
		// its fixed rate ("Variable refresh rate" in the Settings): a frame
		// is then shown when it is ready, once, and the sound paces the game.
		asked = true;
		const char *const variable = getenv("PS5_VIDEOOUT_VRR");
		ps5::variableRefresh = variable != nullptr && strcmp(variable, "on") == 0;
		if (variable != nullptr)
			PS5_MARK("display: variable refresh %s", ps5::variableRefresh ? "is on: one present a frame" : "was refused");
	}
	return once || ps5::variableRefresh ? 1 : swapInterval;
}

void reset()
{
	counting = false;
	slow = 0;
	once = false;
	asked = false;
}

// After a frame's presents, flipsNow of them.
void frame(int flipsNow, bool measure, float refreshRate)
{
	using namespace std::chrono;
	if (!measure)
	{
		counting = false;
		return;
	}
	const steady_clock::time_point now = steady_clock::now();
	if (!counting)
	{
		counting = true;
		began = now;
		waited = 0;
		flips = 0;
		return;
	}
	flips += flipsNow;
	const double span = duration<double>(now - began).count();
	if (span < 1.0)
		return;
	const double rate = flips / span, share = waited / span;
	if (!said)
	{
		said = true;
		PS5_MARK("display: in a game, %.1f presents a second on the %.2f Hz output, waiting for it %.0f%% of the time",
				rate, refreshRate, share * 100.0);
	}
	slow = share > 0.5 && rate < refreshRate * 0.75f ? slow + 1 : 0;
	if (slow >= 2)
	{
		once = true;
		counting = false;
		PS5_MARK("display: %.1f presents a second reach the screen in its %.2f Hz mode: one present a frame from now on",
				rate, refreshRate);
		return;
	}
	began = now;
	waited = 0;
	flips = 0;
}
}
#else
#define PS5_MARK(...) do {} while (0)
#endif

bool VulkanContext::InitInstance(const char** extensions, uint32_t extensions_count)
{
	try
	{
#if VULKAN_HPP_DISPATCH_LOADER_DYNAMIC == 1
		PFN_vkGetInstanceProcAddr vkGetInstanceProcAddr = nullptr;
#if defined(__PROSPERO__)
		// PS5: RADV (PS5_Vulkan / PS5_Mesa) is linked into the title; its ICD
		// entry point resolves every command.
		vkGetInstanceProcAddr = vk_icdGetInstanceProcAddr;
#elif defined(__ANDROID__) && HOST_CPU == CPU_ARM64
		vkGetInstanceProcAddr = loadVulkanDriver();
#elif defined(__APPLE__) && defined(USE_SDL)
		vkGetInstanceProcAddr = reinterpret_cast<PFN_vkGetInstanceProcAddr>(SDL_Vulkan_GetVkGetInstanceProcAddr());
#else
		static vk::detail::DynamicLoader dl;
		vkGetInstanceProcAddr = dl.getProcAddress<PFN_vkGetInstanceProcAddr>("vkGetInstanceProcAddr");
#endif
		if (vkGetInstanceProcAddr == nullptr) {
			ERROR_LOG(RENDERER, "Vulkan entry point vkGetInstanceProcAddr not found");
			return false;
		}
		VULKAN_HPP_DEFAULT_DISPATCHER.init(vkGetInstanceProcAddr);
#endif
		bool vulkan11 = false;
		if (VULKAN_HPP_DEFAULT_DISPATCHER.vkEnumerateInstanceVersion != nullptr)
		{
			const u32 apiVersion = vk::enumerateInstanceVersion();

			vulkan11 = (apiVersion >= VK_API_VERSION_1_1);
		}

		vk::ApplicationInfo applicationInfo("Flycast", 1, "Flycast", 1, vulkan11 ? VK_API_VERSION_1_1 : VK_API_VERSION_1_0);
		std::vector<const char *> vext;
		for (uint32_t i = 0; i < extensions_count; i++)
			vext.push_back(extensions[i]);

		std::vector<const char *> layer_names;
		//layer_names.push_back("VK_LAYER_ARM_AGA");
#ifdef VK_DEBUG
#ifndef __ANDROID__
		vext.push_back(vk::EXTDebugUtilsExtensionName);
		layer_names.push_back("VK_LAYER_KHRONOS_validation");
#else
		vext.push_back(vk::EXTDebugReportExtensionName);	// NDK <= 19?
		layer_names.push_back("VK_LAYER_GOOGLE_threading");
		layer_names.push_back("VK_LAYER_LUNARG_parameter_validation");
		layer_names.push_back("VK_LAYER_LUNARG_core_validation");
		layer_names.push_back("VK_LAYER_GOOGLE_unique_objects");
#endif
#endif
		vk::InstanceCreateFlags instanceFlags{};
#if defined(VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME) \
	&& (defined(VK_USE_PLATFORM_METAL_EXT) || defined(__APPLE__))
		// MoltenVK is a portability driver. Vulkan loaders >= 1.3.216
		// will not enumerate portability ICDs unless the application
		// opts in via VK_KHR_portability_enumeration. Without this,
		// instance creation fails with VK_ERROR_INCOMPATIBLE_DRIVER on
		// macOS / iOS where MoltenVK is the only available ICD.
		// Only opt in if the loader actually advertises the extension:
		// older loaders that predate it would otherwise reject the
		// instance with VK_ERROR_EXTENSION_NOT_PRESENT.
		{
			bool portabilityEnumSupported = false;
			for (const auto& ext : vk::enumerateInstanceExtensionProperties())
				if (strcmp(ext.extensionName, vk::KHRPortabilityEnumerationExtensionName) == 0) {
					portabilityEnumSupported = true;
					break;
				}
			if (portabilityEnumSupported) {
				const bool alreadyRequested = std::any_of(vext.begin(), vext.end(),
					[](const char *name) {
						return strcmp(name, vk::KHRPortabilityEnumerationExtensionName) == 0;
					});
				if (!alreadyRequested)
					vext.push_back(vk::KHRPortabilityEnumerationExtensionName);
				instanceFlags |= vk::InstanceCreateFlagBits::eEnumeratePortabilityKHR;
			}
		}
#endif
		vk::InstanceCreateInfo instanceCreateInfo(instanceFlags, &applicationInfo, layer_names, vext);
		// create a UniqueInstance
		instance = vk::createInstanceUnique(instanceCreateInfo);

#if VULKAN_HPP_DISPATCH_LOADER_DYNAMIC == 1
		VULKAN_HPP_DEFAULT_DISPATCHER.init(*instance);
#endif

#ifdef VK_DEBUG
#ifndef __ANDROID__
		vk::DebugUtilsMessageSeverityFlagsEXT severityFlags(vk::DebugUtilsMessageSeverityFlagBitsEXT::eInfo
				| vk::DebugUtilsMessageSeverityFlagBitsEXT::eWarning | vk::DebugUtilsMessageSeverityFlagBitsEXT::eError);
		vk::DebugUtilsMessageTypeFlagsEXT messageTypeFlags(vk::DebugUtilsMessageTypeFlagBitsEXT::eGeneral
				| vk::DebugUtilsMessageTypeFlagBitsEXT::ePerformance | vk::DebugUtilsMessageTypeFlagBitsEXT::eValidation);
		debugUtilsMessenger = instance->createDebugUtilsMessengerEXTUnique(vk::DebugUtilsMessengerCreateInfoEXT({}, severityFlags, messageTypeFlags, debugUtilsMessengerCallback));
#else
		vk::DebugReportCallbackCreateInfoEXT createInfo(vk::DebugReportFlagBitsEXT::eDebug | vk::DebugReportFlagBitsEXT::eInformation
				| vk::DebugReportFlagBitsEXT::ePerformanceWarning | vk::DebugReportFlagBitsEXT::eWarning
				| vk::DebugReportFlagBitsEXT::eError, &::debugReportCallback);
		debugReportCallback = instance->createDebugReportCallbackEXTUnique(createInfo);
#endif
#endif

		auto devices = instance->enumeratePhysicalDevices();
		if (devices.empty())
		{
			ERROR_LOG(RENDERER, "Vulkan error: no physical devices found");
			return false;
		}

		// The order of physical-devices provided by the driver should be somewhat preserved with stable-partitions/stable-sorts

		// Prefer GPUs that support optimal R5G5B5/R5G6B5A1/R4G4B4A4
		const auto supportsOptimalFormat = [](vk::Format format)
			{
				return [format](const vk::PhysicalDevice& physicalDevice) -> bool
					{
						const vk::FormatProperties formatProperties = physicalDevice.getFormatProperties(format);
						return (formatProperties.optimalTilingFeatures & vk::FormatFeatureFlagBits::eSampledImage)
							&& (formatProperties.optimalTilingFeatures & vk::FormatFeatureFlagBits::eBlitDst)
							&& (formatProperties.optimalTilingFeatures & vk::FormatFeatureFlagBits::eBlitSrc);
					};
			};
		std::stable_partition(devices.begin(), devices.end(), supportsOptimalFormat(vk::Format::eR5G6B5UnormPack16));
		std::stable_partition(devices.begin(), devices.end(), supportsOptimalFormat(vk::Format::eR5G5B5A1UnormPack16));
		std::stable_partition(devices.begin(), devices.end(), supportsOptimalFormat(vk::Format::eR4G4B4A4UnormPack16));

		// Prefer GPUs that support fragmentStoresAndAtomics
		std::stable_partition(
			devices.begin(), devices.end(),
			[](const vk::PhysicalDevice& physicalDevice) -> bool
			{
				return !!physicalDevice.getFeatures().fragmentStoresAndAtomics;
			}
		);

		// Finally, prefer Discrete GPUs
		std::stable_partition(
			devices.begin(), devices.end(),
			[](const vk::PhysicalDevice& physicalDevice) -> bool
			{
				return physicalDevice.getProperties().deviceType == vk::PhysicalDeviceType::eDiscreteGpu;
			}
		);

		// Top of the device-list is the _most_ qualified GPU
		physicalDevice = devices.front();

		vk::PhysicalDeviceProperties properties = physicalDevice.getProperties();
		if (vulkan11 && properties.apiVersion >= VK_API_VERSION_1_1)
		{
			const auto properties2 = physicalDevice.getProperties2<vk::PhysicalDeviceProperties2, vk::PhysicalDeviceMaintenance3Properties>();
			properties = properties2.get<vk::PhysicalDeviceProperties2>().properties;
			maxMemoryAllocationSize = properties2.get<vk::PhysicalDeviceMaintenance3Properties>().maxMemoryAllocationSize;
			if (maxMemoryAllocationSize == 0)
				// Happens on Windows 7 with NVidia 376.33, ok on 441.66
				maxMemoryAllocationSize = 0xFFFFFFFFu;
		}

		uniformBufferAlignment = properties.limits.minUniformBufferOffsetAlignment;
		storageBufferAlignment = properties.limits.minStorageBufferOffsetAlignment;
		maxStorageBufferRange = properties.limits.maxStorageBufferRange;
		maxSamplerAnisotropy =  properties.limits.maxSamplerAnisotropy;
		sampleCounts = properties.limits.framebufferColorSampleCounts & properties.limits.framebufferDepthSampleCounts
				& properties.limits.framebufferStencilSampleCounts & properties.limits.sampledImageColorSampleCounts;
		vendorID = properties.vendorID;
		NOTICE_LOG(RENDERER, "Vulkan API %s. Device %s", vulkan11 ? "1.1" : "1.0", properties.deviceName.data());

		vk::FormatProperties formatProperties = physicalDevice.getFormatProperties(vk::Format::eR5G5B5A1UnormPack16);
		if ((formatProperties.optimalTilingFeatures & vk::FormatFeatureFlagBits::eSampledImage)
				&& (formatProperties.optimalTilingFeatures & vk::FormatFeatureFlagBits::eBlitDst)
				&& (formatProperties.optimalTilingFeatures & vk::FormatFeatureFlagBits::eBlitSrc))
			optimalTilingSupported1555 = true;
		else
			NOTICE_LOG(RENDERER, "eR5G5B5A1UnormPack16 not supported for optimal tiling");
		formatProperties = physicalDevice.getFormatProperties(vk::Format::eR5G6B5UnormPack16);
		if ((formatProperties.optimalTilingFeatures & vk::FormatFeatureFlagBits::eSampledImage)
				&& (formatProperties.optimalTilingFeatures & vk::FormatFeatureFlagBits::eBlitDst)
				&& (formatProperties.optimalTilingFeatures & vk::FormatFeatureFlagBits::eBlitSrc))
			optimalTilingSupported565 = true;
		else
			NOTICE_LOG(RENDERER, "eR5G6B5UnormPack16 not supported for optimal tiling");
		formatProperties = physicalDevice.getFormatProperties(vk::Format::eR4G4B4A4UnormPack16);
		if ((formatProperties.optimalTilingFeatures & vk::FormatFeatureFlagBits::eSampledImage)
				&& (formatProperties.optimalTilingFeatures & vk::FormatFeatureFlagBits::eBlitDst)
				&& (formatProperties.optimalTilingFeatures & vk::FormatFeatureFlagBits::eBlitSrc))
			optimalTilingSupported4444 = true;
		else
			NOTICE_LOG(RENDERER, "eR4G4B4A4UnormPack16 not supported for optimal tiling");

		ShaderCompiler::Init();

		return true;
	}
	catch (const vk::SystemError& err)
	{
		ERROR_LOG(RENDERER, "Vulkan error: %s", err.what());
	}
	catch (const std::exception& err)
	{
		ERROR_LOG(RENDERER, "Vulkan instance init failed: %s", err.what());
	}
	catch (...)
	{
		ERROR_LOG(RENDERER, "Unknown error");
	}
	return false;
}

vk::SampleCountFlagBits VulkanContext::GetSampleCount(int wanted) const
{
	for (int n : { 8, 4, 2 })
		if (n <= wanted && (sampleCounts & (vk::SampleCountFlagBits)n))
			return (vk::SampleCountFlagBits)n;
	return vk::SampleCountFlagBits::e1;
}

void VulkanContext::InitImgui()
{
	VulkanDriver *vkDriver = dynamic_cast<VulkanDriver *>(imguiDriver.get());
	if (vkDriver == nullptr) {
		imguiDriver.reset();
		imguiDriver = std::unique_ptr<ImGuiDriver>(new VulkanDriver());
	}
	else {
		vkDriver->reset();
	}
	ImGui_ImplVulkan_InitInfo initInfo{};
	initInfo.Instance = (VkInstance)*instance;
	initInfo.PhysicalDevice = (VkPhysicalDevice)physicalDevice;
	initInfo.Device = (VkDevice)*device;
	initInfo.QueueFamily = graphicsQueueIndex;
	initInfo.Queue = (VkQueue)graphicsQueue;
	initInfo.PipelineCache = (VkPipelineCache)*pipelineCache;
	initInfo.DescriptorPool = (VkDescriptorPool)*descriptorPool;
	initInfo.PipelineInfoMain.RenderPass = (VkRenderPass)*renderPass;
	initInfo.MinImageCount = 2;
	initInfo.ImageCount = GetSwapChainSize();
#ifdef VK_DEBUG
	initInfo.CheckVkResultFn = &CheckImGuiResult;
#endif

#if VULKAN_HPP_DISPATCH_LOADER_DYNAMIC == 1
	ImGui_ImplVulkan_LoadFunctions(0, [](const char *function_name, void *) {
		return VULKAN_HPP_DEFAULT_DISPATCHER.vkGetInstanceProcAddr((VkInstance) *Instance()->instance, function_name);
	});
#endif

	if (!ImGui_ImplVulkan_Init(&initInfo))
		throw FlycastException("Vulkan ImGui initialization failed");
}

bool VulkanContext::InitDevice()
{
	if (!instance)
		return false;
	try
	{
		const vk::PhysicalDeviceProperties physicalDeviceProperties = physicalDevice.getProperties();

		std::vector<vk::QueueFamilyProperties> queueFamilyProperties = physicalDevice.getQueueFamilyProperties();
#ifdef VK_DEBUG
		std::for_each(queueFamilyProperties.begin(), queueFamilyProperties.end(),
				[](vk::QueueFamilyProperties const& qfp) { INFO_LOG(RENDERER, "Queue Family: count %d flags %s minImgGranularity %d x %d x %d",
						qfp.queueCount, vk::to_string(qfp.queueFlags).c_str(), qfp.minImageTransferGranularity.width, qfp.minImageTransferGranularity.height,
						qfp.minImageTransferGranularity.depth); });
#endif
		// get the first index into queueFamiliyProperties which supports graphics
		graphicsQueueIndex = (u32)std::distance(queueFamilyProperties.begin(),
				std::find_if(queueFamilyProperties.begin(), queueFamilyProperties.end(),
						[](vk::QueueFamilyProperties const& qfp) { return qfp.queueFlags & vk::QueueFlagBits::eGraphics; }));

		// determine a queueFamilyIndex that supports present
		// first check if the graphicsQueueFamilyIndex is good enough
		presentQueueIndex = physicalDevice.getSurfaceSupportKHR(graphicsQueueIndex, GetSurface()) ? graphicsQueueIndex : queueFamilyProperties.size();
		if (presentQueueIndex == queueFamilyProperties.size())
		{
			// the graphicsQueueFamilyIndex doesn't support present -> look for an other family index that supports both graphics and present
			for (size_t i = 0; i < queueFamilyProperties.size(); i++)
			{
				if ((queueFamilyProperties[i].queueFlags & vk::QueueFlagBits::eGraphics) && physicalDevice.getSurfaceSupportKHR((u32)i, GetSurface()))
				{
					graphicsQueueIndex = (u32)i;
					presentQueueIndex = (u32)i;
					break;
				}
			}
			if (presentQueueIndex == queueFamilyProperties.size())
			{
				// there's nothing like a single family index that supports both graphics and present -> look for an other family index that supports present
				DEBUG_LOG(RENDERER, "Using separate Graphics and Present queue families");
				for (size_t i = 0; i < queueFamilyProperties.size(); i++)
				{
					if (physicalDevice.getSurfaceSupportKHR((u32)i, GetSurface()))
					{
						presentQueueIndex = (u32)i;
						break;
					}
				}
			}
		}
		if (graphicsQueueIndex == queueFamilyProperties.size() || presentQueueIndex == queueFamilyProperties.size()) {
			ERROR_LOG(RENDERER, "Could not find a queue for graphics or present");
			return false;
		}
		if (graphicsQueueIndex == presentQueueIndex)
			DEBUG_LOG(RENDERER, "Using Graphics+Present queue family");
		else
			DEBUG_LOG(RENDERER, "Using distinct Graphics and Present queue families");


		std::set<std::string> supportedExtensions;

		const auto deviceExtensionProperties = physicalDevice.enumerateDeviceExtensionProperties();
		for (const auto& property : deviceExtensionProperties)
		{
			supportedExtensions.insert(property.extensionName);
		}

		std::vector<const char*> enabledExtensions;

		const auto tryAddDeviceExtension = [&supportedExtensions = std::as_const(supportedExtensions), &enabledExtensions]
		(std::string_view extensionName) -> bool
		{
			if (supportedExtensions.count(extensionName.data()))
			{
				enabledExtensions.push_back(extensionName.data());
				NOTICE_LOG(RENDERER, "Device extension enabled: %s", extensionName.data());
				return true;
			}
			NOTICE_LOG(RENDERER, "Device extension unavailable: %s", extensionName.data());
			return false;
		};

		// Required swapchain extension
		tryAddDeviceExtension(vk::KHRSwapchainExtensionName);

#ifdef VK_ENABLE_BETA_EXTENSIONS
		tryAddDeviceExtension(vk::KHRPortabilitySubsetExtensionName);
#endif
#ifdef VK_USE_PLATFORM_METAL_EXT
		tryAddDeviceExtension(vk::EXTMetalObjectsExtensionName);
#endif
#ifdef VK_DEBUG
		tryAddDeviceExtension(vk::EXTDebugMarkerExtensionName);
#endif

		// Enable VK_KHR_dedicated_allocation if available
		if (physicalDeviceProperties.apiVersion >= VK_API_VERSION_1_1)
		{
			// Core in Vulkan 1.1
			dedicatedAllocationSupported = true;
		}
		else
		{
			const bool getMemReq2Supported = tryAddDeviceExtension(vk::KHRGetMemoryRequirements2ExtensionName);
			if (getMemReq2Supported)
			{
				dedicatedAllocationSupported = tryAddDeviceExtension(vk::KHRDedicatedAllocationExtensionName);
			}
		}

		// Check for VK_KHR_get_physical_device_properties2
		// Core as of Vulkan 1.1
		const bool getPhysicalDeviceProperties2Supported =
			(physicalDeviceProperties.apiVersion >= VK_API_VERSION_1_1)
			? true : tryAddDeviceExtension(vk::KHRGetPhysicalDeviceProperties2ExtensionName);

		if (getPhysicalDeviceProperties2Supported)
		{
			// Enable VK_EXT_provoking_vertex if available
			provokingVertexSupported = tryAddDeviceExtension(vk::EXTProvokingVertexExtensionName);
			bufferDeviceAddressSupported = tryAddDeviceExtension(vk::KHRBufferDeviceAddressExtensionName);
		}
		bool googleTimingSupported = false;
#if defined(SWAPPY)
		googleTimingSupported = tryAddDeviceExtension(vk::GOOGLEDisplayTimingExtensionName);
		if (googleTimingSupported)
			NOTICE_LOG(RENDERER, "VK_GOOGLE_display_timing supported");
#endif

		dynamicLocalReadSupported = tryAddDeviceExtension(vk::KHRCreateRenderpass2ExtensionName)
				&& tryAddDeviceExtension(vk::KHRDepthStencilResolveExtensionName)
				&& tryAddDeviceExtension(vk::KHRDynamicRenderingExtensionName)
				&& tryAddDeviceExtension(vk::KHRDynamicRenderingLocalReadExtensionName);

		// Get device features

		vk::StructureChain<
			vk::PhysicalDeviceFeatures2,
			vk::PhysicalDeviceProvokingVertexFeaturesEXT,
			vk::PhysicalDeviceBufferDeviceAddressFeaturesKHR,
			vk::PhysicalDeviceDynamicRenderingFeaturesKHR,
			vk::PhysicalDeviceDynamicRenderingLocalReadFeaturesKHR
		> featuresChainHelper;

		vk::PhysicalDeviceFeatures2& featuresChain = featuresChainHelper.get();
		vk::PhysicalDeviceFeatures& features = featuresChain.features;

		auto& provokingVertexFeatures = featuresChainHelper.get<vk::PhysicalDeviceProvokingVertexFeaturesEXT>();
		if (!provokingVertexSupported)
		{
			featuresChainHelper.unlink<vk::PhysicalDeviceProvokingVertexFeaturesEXT>();
		}

		auto& bufferDeviceAddressFeatures = featuresChainHelper.get<vk::PhysicalDeviceBufferDeviceAddressFeaturesKHR>();
		if (!bufferDeviceAddressSupported)
		{
			featuresChainHelper.unlink<vk::PhysicalDeviceBufferDeviceAddressFeaturesKHR>();
		}
		
		auto& dynaRenderLocalReadFeatures = featuresChainHelper.get<vk::PhysicalDeviceDynamicRenderingLocalReadFeaturesKHR>();
		if (!dynamicLocalReadSupported) {
			featuresChainHelper.unlink<vk::PhysicalDeviceDynamicRenderingFeaturesKHR>();
			featuresChainHelper.unlink<vk::PhysicalDeviceDynamicRenderingLocalReadFeaturesKHR>();
		}

		// Get the physical device's features
		if (getPhysicalDeviceProperties2Supported && featuresChain.pNext)
		{
			physicalDevice.getFeatures2(&featuresChain);
		}
		else
		{
			physicalDevice.getFeatures(&features);
		}

		if (provokingVertexSupported)
		{
			provokingVertexSupported &= provokingVertexFeatures.provokingVertexLast;
			NOTICE_LOG(RENDERER, "provokingVertexSupported %d", provokingVertexSupported);
		}

		if (bufferDeviceAddressSupported)
		{
			bufferDeviceAddressSupported &= bufferDeviceAddressFeatures.bufferDeviceAddress;
			NOTICE_LOG(RENDERER, "bufferDeviceAddressSupported %d", bufferDeviceAddressSupported);
		}
		if (dynamicLocalReadSupported)
		{
			if (!dynaRenderLocalReadFeatures || !dynaRenderLocalReadFeatures.dynamicRenderingLocalRead)
				dynamicLocalReadSupported = false;
			else
				NOTICE_LOG(RENDERER, "dynamicLocalReadSupported");
		}

		samplerAnisotropy = features.samplerAnisotropy;
		// Drawing with several samples reads the secondary accumulation buffer per sample, in a dynamic rendering pass.
		if (!features.sampleRateShading || !dynamicLocalReadSupported)
			sampleCounts = vk::SampleCountFlagBits::e1;
		fragmentStoresAndAtomics = features.fragmentStoresAndAtomics;
		if (!fragmentStoresAndAtomics)
			NOTICE_LOG(RENDERER, "Fragment stores & atomic not supported: no per-pixel sorting");

		// create a UniqueDevice
		float queuePriority = 1.0f;
		vk::DeviceQueueCreateInfo deviceQueueCreateInfo(vk::DeviceQueueCreateFlags(), graphicsQueueIndex, 1, &queuePriority);

		if (getPhysicalDeviceProperties2Supported)
		{
			vk::DeviceCreateInfo deviceCreateInfo(vk::DeviceCreateFlags(), deviceQueueCreateInfo,
				nullptr, enabledExtensions);
			deviceCreateInfo.pNext = &featuresChain;
			device = physicalDevice.createDeviceUnique(deviceCreateInfo);
		}
		else
		{
			device = physicalDevice.createDeviceUnique(vk::DeviceCreateInfo(vk::DeviceCreateFlags(), deviceQueueCreateInfo,
				nullptr, enabledExtensions, &features));
		}

#if VULKAN_HPP_DISPATCH_LOADER_DYNAMIC == 1
		VULKAN_HPP_DEFAULT_DISPATCHER.init(*device);
#endif

	    // Queues
	    graphicsQueue = device->getQueue(graphicsQueueIndex, 0);
#ifdef USE_PS5
	    gpuTimer.init(*device, physicalDevice, graphicsQueueIndex);
#endif
	    presentQueue = device->getQueue(presentQueueIndex, 0);
	    swappyvk::setQueueFamilyIndex(googleTimingSupported, device.get(), presentQueue, presentQueueIndex);

	    // Descriptor pool
        std::array<vk::DescriptorPoolSize, 11> pool_sizes =
        {
            vk::DescriptorPoolSize(vk::DescriptorType::eSampler, 2),
            vk::DescriptorPoolSize(vk::DescriptorType::eCombinedImageSampler, 40000),
            vk::DescriptorPoolSize(vk::DescriptorType::eSampledImage, 2),
            vk::DescriptorPoolSize(vk::DescriptorType::eStorageImage, 12),
            vk::DescriptorPoolSize(vk::DescriptorType::eUniformTexelBuffer, 2),
			vk::DescriptorPoolSize(vk::DescriptorType::eStorageTexelBuffer, 2),
            vk::DescriptorPoolSize(vk::DescriptorType::eUniformBuffer, 80000),
            vk::DescriptorPoolSize(vk::DescriptorType::eStorageBuffer, 100),
            vk::DescriptorPoolSize(vk::DescriptorType::eUniformBufferDynamic, 2),
            vk::DescriptorPoolSize(vk::DescriptorType::eStorageBufferDynamic, 2),
            vk::DescriptorPoolSize(vk::DescriptorType::eInputAttachment, 100)
        };
	    descriptorPool = device->createDescriptorPoolUnique(vk::DescriptorPoolCreateInfo(vk::DescriptorPoolCreateFlagBits::eFreeDescriptorSet,
	    		40000, pool_sizes));

	    constexpr const char *PipelineSection = "validate";
	    constexpr const char *PipelineKey = "vkPipelineCache";

	    std::string cachePath = hostfs::getShaderCachePath("vulkan_pipeline.cache");
	    bool pipelineCacheCorrupted = config::loadBool(PipelineSection, PipelineKey, false);
	    if (pipelineCacheCorrupted) {
	    	flycast::unlink(cachePath.c_str());
	    	config::saveBool(PipelineSection, PipelineKey, false);
	    }
	    FILE *f = nowide::fopen(cachePath.c_str(), "rb");
	    if (f == nullptr)
	    	pipelineCache = device->createPipelineCacheUnique(vk::PipelineCacheCreateInfo());
	    else
	    {
	    	std::fseek(f, 0, SEEK_END);
	    	size_t cacheSize = std::ftell(f);
	    	std::fseek(f, 0, SEEK_SET);
	    	u8 *cacheData = new u8[cacheSize];
	    	if (std::fread(cacheData, 1, cacheSize, f) != cacheSize)
	    		cacheSize = 0;
	    	std::fclose(f);
    		// if this is still true in the next init, it means the cache file is corrupted
    		config::saveBool(PipelineSection, PipelineKey, true);
	    	try {
	    		pipelineCache = device->createPipelineCacheUnique(vk::PipelineCacheCreateInfo(vk::PipelineCacheCreateFlags(), cacheSize, cacheData));
	    		INFO_LOG(RENDERER, "Vulkan pipeline cache loaded from %s: %zd bytes", cachePath.c_str(), cacheSize);
	    	}
	    	catch (const vk::SystemError& err) {
	    		WARN_LOG(RENDERER, "Error loading pipeline cache: %s", err.what());
	    		pipelineCache = device->createPipelineCacheUnique(vk::PipelineCacheCreateInfo());
	    		flycast::unlink(cachePath.c_str());
	    	}
    		delete [] cacheData;
    		config::saveBool(PipelineSection, PipelineKey, false);
	    }
	    allocator.Init(physicalDevice, *device, *instance);

	    shaderManager = std::make_unique<ShaderManager>();
	    quadPipeline = std::make_unique<QuadPipeline>(true, false);
	    quadPipelineWithAlpha = std::make_unique<QuadPipeline>(false, false);
	    quadDrawer = std::make_unique<QuadDrawer>();
	    quadRotatePipeline = std::make_unique<QuadPipeline>(true, true);
	    quadRotateDrawer = std::make_unique<QuadDrawer>();
	    // The game's frame with the flicker filter / 16-bit packing applied (FrameAccuracy, quad.h)
	    quadAccuratePipeline = std::make_unique<QuadPipeline>(true, false, true);
	    quadAccurateDrawer = std::make_unique<QuadDrawer>();
	    quadAccurateRotatePipeline = std::make_unique<QuadPipeline>(true, true, true);
	    quadAccurateRotateDrawer = std::make_unique<QuadDrawer>();

		vk::PhysicalDeviceProperties props = physicalDevice.getProperties();
		driverName = (const char *)props.deviceName;
#ifdef __APPLE__
		driverVersion = std::to_string(VK_API_VERSION_MAJOR(props.apiVersion)) + "."
				+ std::to_string(VK_API_VERSION_MINOR(props.apiVersion)) + "."
				+ std::to_string(VK_API_VERSION_PATCH(props.apiVersion)) + " MoltenVK-"
				// driverVersion = MoltenVK version, not using Vulkan apiVersion encoding
				+ std::to_string(props.driverVersion / 10000) + "."
				+ std::to_string((props.driverVersion % 10000) / 100) + "."
				+ std::to_string(props.driverVersion % 100);
#else
		driverVersion = std::to_string(VK_API_VERSION_MAJOR(props.driverVersion)) + "."
				+ std::to_string(VK_API_VERSION_MINOR(props.driverVersion)) + "."
				+ std::to_string(VK_API_VERSION_PATCH(props.driverVersion));
#endif

		CreateSwapChain();

		return true;
	}
	catch (const vk::SystemError& err)
	{
		ERROR_LOG(RENDERER, "Vulkan error: %s", err.what());
	}
	catch (const InvalidVulkanContext&)
	{
	}
	catch (...)
	{
		ERROR_LOG(RENDERER, "Unknown error");
	}
	return false;
}

void VulkanContext::CreateSwapChain()
{
	PS5_MARK("vulkan: swapchain");
	try
	{
		device->waitIdle();
#ifdef USE_PS5
		ps5::fsr::reset();
		ps5::hdr::reset();
		ps5::aa::reset();
		ps5::border::reset();
		ps5::framegen::reset();
		ps5display::reset();
#endif

		if (!drawFences.empty())
		{
			std::vector<vk::Fence> allFences = vk::uniqueToRaw(drawFences);
			vk::Result res = device->waitForFences(allFences, true, UINT64_MAX);
			if (res != vk::Result::eSuccess)
				WARN_LOG(RENDERER, "VulkanContext::CreateSwapChain: waitForFences failed %d", (int)res);
		}
		inFlightObjects.clear();
		overlay->Term();
		framebuffers.clear();
		drawFences.clear();
		imageAcquiredSemaphores.clear();
		renderCompleteSemaphores.clear();
		commandBuffers.clear();
		commandPools.clear();
		for (auto& img : imageViews)
			img.reset();
		rendering = false;
		renderDone = false;

		// Determine surface format and color-space
		std::vector<vk::SurfaceFormatKHR> surfaceFormats = physicalDevice.getSurfaceFormatsKHR(GetSurface());

		// Prefer a non-sRGB image format
		std::stable_partition(surfaceFormats.begin(), surfaceFormats.end(),
			[](const vk::SurfaceFormatKHR& surfaceFormat) -> bool
			{
				return std::string_view("SRGB").compare(vk::componentNumericFormat(surfaceFormat.format, 0)) != 0;
			}
		);

		// Prefer an sRGB presentation color-space
		std::stable_partition(surfaceFormats.begin(), surfaceFormats.end(),
			[](const vk::SurfaceFormatKHR& surfaceFormat) -> bool
			{
				return surfaceFormat.colorSpace == vk::ColorSpaceKHR::eSrgbNonlinear;
			}
		);

		// Top of the list is the best candidate surface format/color-space
		const vk::SurfaceFormatKHR& targetSurfaceFormat = surfaceFormats[0];
		presentFormat = targetSurfaceFormat.format;

		int tries = 0;
		do {
			vk::SurfaceCapabilitiesKHR surfaceCapabilities = physicalDevice.getSurfaceCapabilitiesKHR(GetSurface());
			DEBUG_LOG(RENDERER, "Surface capabilities: %d x %d, %s, image count: %d - %d", surfaceCapabilities.currentExtent.width, surfaceCapabilities.currentExtent.height,
					vk::to_string(surfaceCapabilities.currentTransform).c_str(), surfaceCapabilities.minImageCount, surfaceCapabilities.maxImageCount);
			vk::Extent2D swapchainExtent;
			if (surfaceCapabilities.currentExtent.width == std::numeric_limits<uint32_t>::max())
			{
				// If the surface size is undefined, use the current display size
				swapchainExtent.width = std::min(std::max((u32)settings.display.width, surfaceCapabilities.minImageExtent.width), surfaceCapabilities.maxImageExtent.width);
				swapchainExtent.height = std::min(std::max((u32)settings.display.height, surfaceCapabilities.minImageExtent.height), surfaceCapabilities.maxImageExtent.height);
			}
			else
			{
				// If the surface size is defined, the swap chain size must match
				swapchainExtent = surfaceCapabilities.currentExtent;
			}
			SetWindowSize(swapchainExtent.width, swapchainExtent.height);
			resized = false;
			if (!IsValid())
				throw InvalidVulkanContext();

			// The FIFO present mode is guaranteed by the spec to be supported
			vk::PresentModeKHR swapchainPresentMode = vk::PresentModeKHR::eFifo;
			// Use FIFO if VSync is enabled, otherwise use Immediate, or Mailbox if Immediate not available
			if (!swapOnVSync)
			{
				bool mailboxSupported = false;
				for (auto& presentMode : physicalDevice.getSurfacePresentModesKHR(GetSurface()))
				{
					if (presentMode == vk::PresentModeKHR::eMailbox)
						mailboxSupported = true;
					if (presentMode == vk::PresentModeKHR::eImmediate)
					{
						INFO_LOG(RENDERER, "Using immediate present mode");
						swapchainPresentMode = vk::PresentModeKHR::eImmediate;
						break;
					}
				}
				if (swapchainPresentMode == vk::PresentModeKHR::eFifo && mailboxSupported)
				{
					// prefer mailbox over FIFO if immediate isn't available
					INFO_LOG(RENDERER, "Using mailbox present mode");
					swapchainPresentMode = vk::PresentModeKHR::eMailbox;
				}
			}
#if defined(USE_PS5)
			// 119.88 Hz output: two presents for each frame of a 60 Hz machine
			// (119.88 / 60 is just under 2: rounded, not truncated).
			if (swapOnVSync && settings.display.refreshRate > 90.f)
				swapInterval = std::max(1, (int)std::lround(settings.display.refreshRate / 60.f));
			else
#elif !defined(SWAPPY)
			if (swapOnVSync && config::DupeFrames && settings.display.refreshRate > 60.f)
				swapInterval = settings.display.refreshRate / 60.f;
			else
#endif
				swapInterval = 1;

			vk::SurfaceTransformFlagBitsKHR preTransform = (surfaceCapabilities.supportedTransforms & vk::SurfaceTransformFlagBitsKHR::eIdentity) ? vk::SurfaceTransformFlagBitsKHR::eIdentity : surfaceCapabilities.currentTransform;
			INFO_LOG(RENDERER, "Surface capabilities: minImageCount %d maxImageCount %d swapInterval %d", surfaceCapabilities.minImageCount, surfaceCapabilities.maxImageCount, swapInterval);
#ifdef SWAPPY
			// No need to dupe frames
			u32 imageCount = 3;
#else
			u32 imageCount = 4;
#endif
			imageCount = std::max(imageCount * swapInterval, surfaceCapabilities.minImageCount);
			if (surfaceCapabilities.maxImageCount != 0)
				imageCount = std::min(imageCount, surfaceCapabilities.maxImageCount);
			vk::ImageUsageFlags usage = vk::ImageUsageFlagBits::eColorAttachment;
#if defined(USE_PS5)
			// HDR output copies its 10:10:10:2 pixels into the framebuffer (ps5_hdr.cpp).
			usage |= vk::ImageUsageFlagBits::eTransferDst;
#endif
#if defined(TEST_AUTOMATION) || (defined(VIDEO_ROUTING) && defined(TARGET_MAC))
			// for final screenshot or Syphon
			usage |= vk::ImageUsageFlagBits::eTransferSrc;
#endif
			vk::SwapchainCreateInfoKHR swapChainCreateInfo(vk::SwapchainCreateFlagsKHR(), GetSurface(), imageCount, targetSurfaceFormat.format, targetSurfaceFormat.colorSpace,
					swapchainExtent, 1, usage, vk::SharingMode::eExclusive, 0, nullptr, preTransform, vk::CompositeAlphaFlagBitsKHR::eOpaque, swapchainPresentMode, true, nullptr);

			u32 queueFamilyIndices[2] = { graphicsQueueIndex, presentQueueIndex };
			if (graphicsQueueIndex != presentQueueIndex)
			{
				// If the graphics and present queues are from different queue families, we either have to explicitly transfer ownership of images between
				// the queues, or we have to create the swapchain with imageSharingMode as VK_SHARING_MODE_CONCURRENT
				swapChainCreateInfo.imageSharingMode = vk::SharingMode::eConcurrent;
				swapChainCreateInfo.queueFamilyIndexCount = 2;
				swapChainCreateInfo.pQueueFamilyIndices = queueFamilyIndices;
			}

			swappyvk::detachSwapchain();
			swapChain.reset();
			try {
				swapChain = device->createSwapchainKHRUnique(swapChainCreateInfo);
			}
			catch (const vk::SystemError& err)
			{
				DEBUG_LOG(RENDERER, "createSwapchainKHRUnique failed: %s", err.what());
				if (++tries > 10)
					throw InvalidVulkanContext();
			}
		}
		while (!swapChain);

		swappyvk::init(physicalDevice, *device, *swapChain);

		std::vector<vk::Image> swapChainImages = device->getSwapchainImagesKHR(*swapChain);
#if defined(USE_PS5)
		ps5SwapImages = swapChainImages;
#endif

		imageViews.resize(swapChainImages.size());
		commandPools.reserve(swapChainImages.size());
		commandBuffers.reserve(swapChainImages.size());
		vk::ComponentMapping componentMapping(vk::ComponentSwizzle::eR, vk::ComponentSwizzle::eG, vk::ComponentSwizzle::eB, vk::ComponentSwizzle::eA);
		vk::ImageSubresourceRange subResourceRange(vk::ImageAspectFlagBits::eColor, 0, 1, 0, 1);
		u32 imageIdx = 0;
		for (auto image : swapChainImages)
		{
			vk::ImageViewCreateInfo imageViewCreateInfo(vk::ImageViewCreateFlags(), image, vk::ImageViewType::e2D, presentFormat, componentMapping, subResourceRange);
			imageViews[imageIdx++] = device->createImageViewUnique(imageViewCreateInfo);

			// create a UniqueCommandPool to allocate a CommandBuffer from
			commandPools.push_back(device->createCommandPoolUnique(vk::CommandPoolCreateInfo(vk::CommandPoolCreateFlagBits::eTransient, graphicsQueueIndex)));

		    // allocate a CommandBuffer from the CommandPool
		    commandBuffers.push_back(std::move(device->allocateCommandBuffersUnique(vk::CommandBufferAllocateInfo(*commandPools.back(), vk::CommandBufferLevel::ePrimary, 1)).front()));
		}

	    depthFormat = findDepthFormat(physicalDevice);
		if (depthFormat == vk::Format::eUndefined) {
			SetWindowSize(0, 0);
			throw InvalidVulkanContext();
		}

	    // Render pass
	    vk::AttachmentDescription attachmentDescription = vk::AttachmentDescription(vk::AttachmentDescriptionFlags(), presentFormat, vk::SampleCountFlagBits::e1,
	    		vk::AttachmentLoadOp::eClear, vk::AttachmentStoreOp::eStore, vk::AttachmentLoadOp::eDontCare, vk::AttachmentStoreOp::eDontCare,
				vk::ImageLayout::eUndefined, vk::ImageLayout::ePresentSrcKHR);

	    vk::AttachmentReference colorReference(0, vk::ImageLayout::eColorAttachmentOptimal);
	    vk::SubpassDescription subpass(vk::SubpassDescriptionFlags(), vk::PipelineBindPoint::eGraphics, nullptr, colorReference,
	    		nullptr, nullptr);

	    renderPass = device->createRenderPassUnique(vk::RenderPassCreateInfo(vk::RenderPassCreateFlags(),
	    		attachmentDescription, subpass));

	    // Framebuffers, fences, semaphores

	    framebuffers.reserve(imageViews.size());
	    drawFences.reserve(imageViews.size());
	    for (auto const& view : imageViews)
	    {
	    	framebuffers.push_back(device->createFramebufferUnique(vk::FramebufferCreateInfo(vk::FramebufferCreateFlags(), *renderPass,
	    			view.get(), width, height, 1)));
	    	drawFences.push_back(device->createFenceUnique(vk::FenceCreateInfo(vk::FenceCreateFlagBits::eSignaled)));
	    }
	    // indexed with currentImage
	    renderCompleteSemaphores.reserve(imageViews.size());
	    for (unsigned i = 0; i < imageViews.size(); i++)
	    	renderCompleteSemaphores.push_back(device->createSemaphoreUnique(vk::SemaphoreCreateInfo()));
	    // indexed with currentSemaphore
	    imageAcquiredSemaphores.reserve(imageViews.size() + 1);
	    for (unsigned i = 0; i < imageViews.size() + 1; i++)
	    	imageAcquiredSemaphores.push_back(device->createSemaphoreUnique(vk::SemaphoreCreateInfo()));
	    inFlightObjects.resize(imageViews.size());
	    currentSemaphore = 0;
	    quadPipeline->Init(shaderManager.get(), *renderPass, 0);
	    quadPipelineWithAlpha->Init(shaderManager.get(), *renderPass, 0);
	    quadDrawer->Init(quadPipeline.get());
	    quadRotatePipeline->Init(shaderManager.get(), *renderPass, 0);
	    quadRotateDrawer->Init(quadRotatePipeline.get());
	    quadAccuratePipeline->Init(shaderManager.get(), *renderPass, 0);
	    quadAccurateDrawer->Init(quadAccuratePipeline.get());
	    quadAccurateRotatePipeline->Init(shaderManager.get(), *renderPass, 0);
	    quadAccurateRotateDrawer->Init(quadAccurateRotatePipeline.get());
	    overlay->Init(quadPipelineWithAlpha.get());

	    InitImgui();

	    currentImage = GetSwapChainSize() - 1;
	    ReInitOSD();

	    INFO_LOG(RENDERER, "Vulkan swap chain created: %d x %d, swap chain size %d", width, height, (int)imageViews.size());
	}
	catch (const vk::SystemError& err)
	{
		ERROR_LOG(RENDERER, "Vulkan error: %s", err.what());
		SetWindowSize(0, 0);
		throw InvalidVulkanContext();
	}
}

bool VulkanContext::init()
{
	std::vector<const char *> extensions;
	extensions.push_back(vk::KHRSurfaceExtensionName);
#if defined(USE_SDL)
	if (!sdl_recreate_window(SDL_WINDOW_VULKAN))
		return false;
    uint32_t extensionsCount = 0;
    SDL_Vulkan_GetInstanceExtensions((SDL_Window *)window, &extensionsCount, NULL);
    extensions.resize(extensionsCount + extensions.size());
    SDL_Vulkan_GetInstanceExtensions((SDL_Window *)window, &extensionsCount, &extensions[extensions.size() - extensionsCount]);
#elif defined(VK_USE_PLATFORM_WIN32_KHR)
    extern void CreateMainWindow();
    CreateMainWindow();
	extensions.push_back(vk::KHRWin32SurfaceExtensionName);
#elif defined(VK_USE_PLATFORM_METAL_EXT)
	extensions.push_back(vk::EXTMetalSurfaceExtensionName);
#elif defined(VK_USE_PLATFORM_XLIB_KHR)
	extensions.push_back(vk::KHRXlibSurfaceExtensionName);
#elif defined(VK_USE_PLATFORM_ANDROID_KHR)
	extensions.push_back(vk::KHRAndroidSurfaceExtensionName);
#elif defined(__PROSPERO__)
	extensions.push_back(vk::KHRDisplayExtensionName);
#endif
	PS5_MARK("vulkan: creating the instance (RADV)");
	if (!InitInstance(&extensions[0], extensions.size())) {
		PS5_MARK("vulkan: instance failed");
		term();
		return false;
	}
	PS5_MARK("vulkan: instance created");

#if defined(USE_SDL)
    VkSurfaceKHR surface;
    if (SDL_Vulkan_CreateSurface((SDL_Window *)window, (VkInstance)*instance, &surface) == 0) {
		term();
    	return false;
    }
    this->surface.reset(vk::SurfaceKHR(surface));
	SDL_Window *sdlWin = (SDL_Window *)window;
	sdl_update_display_metrics(sdlWin, SDL_WINDOW_VULKAN);
#elif defined(VK_USE_PLATFORM_WIN32_KHR)
	vk::Win32SurfaceCreateInfoKHR createInfo(vk::Win32SurfaceCreateFlagsKHR(), GetModuleHandle(NULL), (HWND)window);
	surface = instance->createWin32SurfaceKHRUnique(createInfo);
#elif defined(VK_USE_PLATFORM_XLIB_KHR)
	vk::XlibSurfaceCreateInfoKHR createInfo(vk::XlibSurfaceCreateFlagsKHR(), (Display*)display, (Window)window);
	surface = instance->createXlibSurfaceKHRUnique(createInfo);
#elif defined(VK_USE_PLATFORM_ANDROID_KHR)
	vk::AndroidSurfaceCreateInfoKHR createInfo(vk::AndroidSurfaceCreateFlagsKHR(), (struct ANativeWindow*)window);
	surface = instance->createAndroidSurfaceKHRUnique(createInfo);
#elif defined(VK_USE_PLATFORM_METAL_EXT)
	vk::MetalSurfaceCreateInfoEXT createInfo(vk::MetalSurfaceCreateFlagsEXT(), window);
	surface = instance->createMetalSurfaceEXTUnique(createInfo);
#elif defined(__PROSPERO__)
	try {
		PS5_MARK("vulkan: display surface");
		surface = createPs5DisplaySurface(*instance);
		PS5_MARK("vulkan: display %d x %d @ %.2f Hz", settings.display.width, settings.display.height,
				settings.display.refreshRate);
	} catch (const std::exception& e) {
		PS5_MARK("vulkan: display surface failed: %s", e.what());
		ERROR_LOG(RENDERER, "%s", e.what());
		term();
		return false;
	}
#else
#error "Unknown Vulkan platform"
#endif
	overlay = std::make_unique<VulkanOverlay>();

	PS5_MARK("vulkan: device");
	if (!InitDevice()) {
		PS5_MARK("vulkan: device failed");
		term();
		return false;
	}
	PS5_MARK("vulkan: ready");

	return true;
}

bool VulkanContext::recreateSwapChainIfNeeded()
{
	if (resized || HasSurfaceDimensionChanged())
	{
		CreateSwapChain();
		lastFrameView = vk::ImageView();
		return true;
	}
	else
		return false;
}

void VulkanContext::NewFrame()
{
	recreateSwapChainIfNeeded();
	if (!IsValid())
		throw InvalidVulkanContext();
#if defined(__PROSPERO__)
	const std::chrono::steady_clock::time_point waitBegan = std::chrono::steady_clock::now();
#endif
	vk::Result res = device->acquireNextImageKHR(*swapChain, UINT64_MAX, *imageAcquiredSemaphores[currentSemaphore], nullptr, &currentImage);
	if (res != vk::Result::eSuccess)
		throw InvalidVulkanContext();
	try {
		res = device->waitForFences(*drawFences[currentImage], true, UINT64_MAX);
		if (res != vk::Result::eSuccess)
			throw InvalidVulkanContext();
	} catch (const vk::SystemError& e) {
		WARN_LOG(RENDERER, "vk:SystemError: %s", e.what());
		throw FlycastException("Vulkan system error");
	}
#if defined(__PROSPERO__)
	ps5display::waited += std::chrono::duration<double>(std::chrono::steady_clock::now() - waitBegan).count();
#endif
	device->resetCommandPool(*commandPools[currentImage], vk::CommandPoolResetFlagBits::eReleaseResources);
	inFlightObjects[currentImage].clear();
#if defined(USE_PS5)
	// What a closed game left is given back by now (ReleaseGameResources).
	if (ps5display::memoryIn > 0 && --ps5display::memoryIn == 0)
	{
		ps5::trimHeap("after the game");
		ps5::diag::memory("after the game");
	}
#endif
	vk::CommandBuffer commandBuffer = *commandBuffers[currentImage];
	commandBuffer.begin(vk::CommandBufferBeginInfo(vk::CommandBufferUsageFlagBits::eOneTimeSubmit));
	assert(!rendering);
	rendering = true;
}

void VulkanContext::BeginRenderPass()
{
	if (!IsValid())
		return;
	const std::array<vk::ClearValue, 2> clear_colors = { getBorderColor(), vk::ClearDepthStencilValue{ 0.f, 0 } };
	vk::CommandBuffer commandBuffer = *commandBuffers[currentImage];
	vkcount::pass();
#if defined(USE_PS5)
	// HDR output: the picture's layer first, the menus' after (BeginMenusLayer), made into HDR10
	// at EndFrame (ps5_hdr.cpp).
	hdrMenus = false;
	hdrFrame = ps5::hdr::frameStart(presentFormat, width, height);
	if (hdrFrame)
	{
		ps5::hdr::beginPicture(commandBuffer, *renderPass, width, height, clear_colors[0]);
		return;
	}
#endif
	commandBuffer.beginRenderPass(vk::RenderPassBeginInfo(*renderPass, *framebuffers[currentImage], vk::Rect2D({0, 0}, {width, height}), clear_colors),
			vk::SubpassContents::eInline);
}

void VulkanContext::BeginMenusLayer()
{
#if defined(USE_PS5)
	if (!hdrFrame || hdrMenus || !IsValid())
		return;
	hdrMenus = true;
	ps5::hdr::beginMenus(*commandBuffers[currentImage], *renderPass, width, height);
#endif
}

void VulkanContext::EndFrame(vk::CommandBuffer overlayCmdBuffer)
{
	if (!IsValid())
		return;
	vk::CommandBuffer commandBuffer = *commandBuffers[currentImage];
#if defined(USE_PS5)
	if (hdrFrame)
	{
		BeginMenusLayer();	// a frame with no menus has an empty layer of them
		ps5::hdr::finish(commandBuffer, ps5SwapImages[currentImage], *imageViews[currentImage], presentFormat, width, height);
		hdrFrame = false;
		hdrMenus = false;
	}
#endif
	commandBuffer.endRenderPass();
	commandBuffer.end();
	vk::PipelineStageFlags wait_stage(vk::PipelineStageFlagBits::eColorAttachmentOutput);
	std::vector<vk::CommandBuffer> allCmdBuffers;
	if (overlayCmdBuffer)
		allCmdBuffers.push_back(overlayCmdBuffer);
	allCmdBuffers.push_back(commandBuffer);
#ifdef USE_PS5
	gpuTimer.wrap(allCmdBuffers);
#endif
	vk::SubmitInfo submitInfo(*imageAcquiredSemaphores[currentSemaphore], wait_stage, allCmdBuffers, *renderCompleteSemaphores[currentImage]);
	device->resetFences(*drawFences[currentImage]);
	graphicsQueue.submit(submitInfo, *drawFences[currentImage]);
	currentSemaphore = (currentSemaphore + 1) % imageAcquiredSemaphores.size();
	assert(rendering);
	rendering = false;
	renderDone = true;
}

void VulkanContext::Present() noexcept
{
#if defined(__PROSPERO__)
	static int presents;
	if (presents < 3)
		PS5_MARK("vulkan: present %d", ++presents);
	// What the display really does, once: the frames presented in two
	// seconds of the menus, a little after the start. About 240 at 119.88 Hz
	// (the menus present every refresh), about 120 at 59.94 Hz.
	{
		using namespace std::chrono;
		static const steady_clock::time_point first = steady_clock::now();
		static int counted = -1;		// -1 before the window, -2 after it
		const double at = duration<double>(steady_clock::now() - first).count();
		if (counted == -1 && at >= 3.0)
			counted = 0;
		else if (counted >= 0)
		{
			if (!gui_is_open())
				counted = -2;			// a game started: not the menus' rate
			else if (at >= 5.0)
			{
				PS5_MARK("display: %d frames presented in %.2f s of the menus (%.1f a second), output mode %.2f Hz",
						counted, at - 3.0, counted / (at - 3.0), settings.display.refreshRate);
				counted = -2;
			}
			else if (renderDone)
				counted++;
		}
	}
#endif
	if (renderDone)
	{
		try {
			DoSwapAutomation();
			vk::Result res = swappyvk::present(presentQueue, vk::PresentInfoKHR(1, &(*renderCompleteSemaphores[currentImage]), 1, &(*swapChain), &currentImage));
#if defined(VK_USE_PLATFORM_METAL_EXT) || defined(__APPLE__)
			// presentKHR lists eSuboptimalKHR as a success code so it is
			// returned rather than thrown. Treat it as a request to
			// recreate the swapchain on the next frame; otherwise the
			// surface can stay stuck in a sub-optimal configuration
			// (notably across DPI / window-resize / display-mode changes
			// and with MoltenVK on Apple platforms).
			// Restricted to Apple platforms since this is common on Android unless we use the identity
			// resolution of the screen (which is often vertical so we don't).
			if (res == vk::Result::eSuboptimalKHR)
				resized = true;
#else
			(void)res;
#endif
#ifndef SWAPPY
#if defined(USE_PS5)
			// The display's own factor always (see the swap interval), the
			// game's (a 30 fps game) only with "Duplicate frames" on, as before.
			// With frame generation (ps5_framegen.cpp) every one of a game
			// frame's presents is there, whatever "Duplicate frames" says:
			// the others show pictures made in between, this frame's own last.
			const int perFrame = ps5display::perFrame(swapInterval);
			const bool generating = generatedSlots > 1;
			const bool duplicate = perFrame > 1 || config::DupeFrames || generating;
			const int presents = generating ? generatedSlots : config::DupeFrames ? perFrame * gameSwapInterval : perFrame;
			int flipsNow = 1;
#else
			const bool duplicate = config::DupeFrames;
			const int presents = swapInterval * gameSwapInterval;
#endif
			if (lastFrameView && IsValid() && !gui_is_open()
					&& swapOnVSync && duplicate)
			{
				const int interval = presents;
				for (int i = 1; i < interval && !resized; i++)
				{
#if defined(USE_PS5)
					generatedSlot = i;
#endif
					PresentFrame(vk::Image(), lastFrameView, lastFrameExtent, lastFrameAR);
					res = presentQueue.presentKHR(vk::PresentInfoKHR(1, &(*renderCompleteSemaphores[currentImage]), 1, &(*swapChain), &currentImage));
#if defined(USE_PS5)
					flipsNow++;
#endif
#if defined(VK_USE_PLATFORM_METAL_EXT) || defined(__APPLE__)
					if (res == vk::Result::eSuboptimalKHR)
						resized = true;
#endif
				}
			}
#if defined(USE_PS5)
			generatedSlot = 0;
			generatedSlots = 1;
			ps5display::frame(flipsNow, !gui_is_open() && swapOnVSync && swapInterval > 1 && !ps5display::once
					&& !ps5::variableRefresh,
					settings.display.refreshRate);
			// How many frames may wait for the screen (ps5display::setQueueDepth): only while a
			// game is paced by the display, and with the setting on.
			{
				const bool paced = ps5::options().shortQueue && swapOnVSync && !gui_is_open() && !ps5::variableRefresh;
				const bool behind = paced && ps5::perf::behind();
				const int perGameFrame = std::max(1, presents);
				const int images = (int)imageViews.size();
				ps5display::setQueueDepth(!paced ? 0 : behind ? images - 1 : 2 * perGameFrame, images, perGameFrame, behind);
			}
#endif
#endif
		} catch (const vk::SystemError& e) {
			// Happens when resizing the window
			INFO_LOG(RENDERER, "vk::SystemError %s", e.what());
			resized = true;
			width = height = 0;
		}
		renderDone = false;
	}
	if (swapOnVSync == (settings.input.fastForwardMode || !config::VSync))
	{
		swapOnVSync = (!settings.input.fastForwardMode && config::VSync);
		resized = true;
	}
	if (resized)
		try {
			CreateSwapChain();
			lastFrameView = vk::ImageView();
		} catch (const InvalidVulkanContext&) {
		}
}

#ifdef USE_PS5
// The game's picture on the screen (getWindowboxDimensions), made smaller where the Sinden
// Lightgun's white border is to go round it (ps5_sinden_aim.cpp; 0 while its setting is off, so
// nothing changes then): the border's thickness in pixels, 0 for none.
static int ps5PictureBox(int width, int height, float aspectRatio, int& dx, int& dy, int *plainDx = nullptr,
		int *plainDy = nullptr)
{
	getWindowboxDimensions(width, height, aspectRatio, dx, dy, config::Rotate90);
	if (plainDx != nullptr)
		*plainDx = dx;
	if (plainDy != nullptr)
		*plainDy = dy;
	const int band = config::Rotate90 ? 0 : ps5::sinden::borderBand(height);
	if (band > 0)
	{
		const ps5::sinden::map::Rect r = ps5::sinden::map::fit(width, height,
				ps5::sinden::map::Rect{ dx, dy, width - dx * 2, height - dy * 2 }, band);
		dx = r.x;
		dy = r.y;
	}
	return band;
}
#endif

void VulkanContext::DrawFrame(vk::ImageView imageView, const vk::Extent2D& extent, float aspectRatio,
		const vk::Extent2D& gameExtent)
{
	QuadVertex vtx[4] {
		{ -1, -1, 0, 0, 0 },
		{  1, -1, 0, 1, 0 },
		{ -1,  1, 0, 0, 1 },
		{  1,  1, 0, 1, 1 },
	};
	float shiftX, shiftY;
	getVideoShift(shiftX, shiftY);
#ifdef USE_PS5
	// The game's shift is in pixels of its own picture: here in those of the one shown.
	shiftX *= (float)extent.width / gameExtent.width;
	shiftY *= (float)extent.height / gameExtent.height;
	int dx = 0;
	int dy = 0;
	int plainDx = 0, plainDy = 0;
	const int sindenBand = ps5PictureBox(width, height, aspectRatio, dx, dy, &plainDx, &plainDy);
	{
		// For the crosshair (osd.cpp): where the picture went inside the border.
		const int plain[4] = { plainDx, plainDy, (int)width - plainDx * 2, (int)height - plainDy * 2 };
		const int drawn[4] = { dx, dy, (int)width - dx * 2, (int)height - dy * 2 };
		ps5::sinden::notePictureBox(sindenBand, plain, drawn);
	}
	// The Sinden Lightgun's border is the picture's edge to its camera: the OLED care's shift stands
	// still inside it. The game's own shift (getVideoShift, VO_STARTX/Y) stays: the gun's place in
	// the game's 640 x 480 is the beam's, as on a real screen, so the picture moved by it is where
	// the game expects its shots.
	if (sindenBand <= 0)
	{
		// OLED care: the picture moves a few pixels in a slow loop (ps5_fsr.cpp).
		int ox, oy, bx = 0, by = 0;
		ps5::oledShift(height, ox, oy);
		if (ox != 0 || oy != 0)
		{
			getWindowboxDimensions(width, height, aspectRatio, bx, by, config::Rotate90);
			shiftX += ox * (float)extent.width / std::max(1, (int)width - bx * 2);
			shiftY -= oy * (float)extent.height / std::max(1, (int)height - by * 2);
		}
	}
	if (!config::Rotate90 && (int)width > dx * 2 && (int)height > dy * 2)
	{
		// By whole pixels of the screen: half of one would blur a picture shown 1:1.
		const float perX = (width - dx * 2) / (float)extent.width, perY = (height - dy * 2) / (float)extent.height;
		shiftX = std::round(shiftX * perX) / perX;
		shiftY = std::round(shiftY * perY) / perY;
	}
#endif
	vtx[0].x = vtx[2].x = -1.f + shiftX * 2.f / extent.width;
	vtx[1].x = vtx[3].x = vtx[0].x + 2;
	vtx[0].y = vtx[1].y = -1.f + shiftY * 2.f / extent.height;
	vtx[2].y = vtx[3].y = vtx[0].y + 2;

	vk::CommandBuffer commandBuffer = GetCurrentCommandBuffer();

	static const float scopeColor[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
	CommandBufferDebugScope _(commandBuffer, "DrawFrame", scopeColor);

#ifndef USE_PS5
	int dx = 0;
	int dy = 0;
	getWindowboxDimensions(width, height, aspectRatio, dx, dy, config::Rotate90);
#else
	// What fills the bars beside the picture (ps5_border.cpp).
	if ((dx > 0 || dy > 0) && !config::Rotate90)
		ps5::border::draw(commandBuffer, *renderPass, width, height,
				vk::Rect2D(vk::Offset2D(dx, dy), vk::Extent2D(width - dx * 2, height - dy * 2)));
	if (sindenBand > 0)
	{
		// The Sinden Lightgun's border: plain white just outside the picture, for its camera to find.
		const int pw = (int)width - dx * 2, ph = (int)height - dy * 2, b = sindenBand;
		// With HDR, the level its pass shows at the white level (1.0 would be the highlights' peak).
		const float level = hdrFrame ? ps5::sinden::map::hdrBorderLevel(std::clamp((int)ps5::hdr::White, 80, 400),
				std::clamp((int)ps5::hdr::Peak, 0, 4000)) : 1.f;
		const vk::ClearAttachment white(vk::ImageAspectFlagBits::eColor, 0,
				vk::ClearValue(vk::ClearColorValue(std::array<float, 4>{ level, level, level, 1.f })));
		const std::array<vk::ClearRect, 4> sides = {
			vk::ClearRect(vk::Rect2D(vk::Offset2D(dx - b, dy - b), vk::Extent2D(pw + 2 * b, b)), 0, 1),
			vk::ClearRect(vk::Rect2D(vk::Offset2D(dx - b, dy + ph), vk::Extent2D(pw + 2 * b, b)), 0, 1),
			vk::ClearRect(vk::Rect2D(vk::Offset2D(dx - b, dy), vk::Extent2D(b, ph)), 0, 1),
			vk::ClearRect(vk::Rect2D(vk::Offset2D(dx + pw, dy), vk::Extent2D(b, ph)), 0, 1),
		};
		commandBuffer.clearAttachments(white, sides);
		ps5::sinden::notePicture(pw, ph, b);
	}
	// The picture upscaled by FSR, where there is one of this frame (ps5_fsr.cpp).
	const bool byFsr = ps5::fsr::present(commandBuffer, imageView, extent, *renderPass,
			vk::Rect2D(vk::Offset2D(dx, dy), vk::Extent2D(width - dx * 2, height - dy * 2)),
			(int)std::lround(shiftX * (width - dx * 2) / (float)extent.width),
			(int)std::lround(shiftY * (height - dy * 2) / (float)extent.height));
	{
		// Diagnostic (FSR's picture out of shape, 2026-11-15): how the picture reaches the screen, once
		// each time any of it changes: the path, the picture's size, its place, the aspect asked for,
		// the shift, and the accurate quad.
		static std::string said;
		char line[320];
		snprintf(line, sizeof(line), "picture: %s, %u x %u into %d x %d at (%d, %d) of %u x %u, aspect %.4f, shift %.2f %.2f%s",
				byFsr ? "the upscaling's own draw (FSR, CAS, NIS, a look or a filter)" : "the plain quad",
				extent.width, extent.height, (int)(width - dx * 2), (int)(height - dy * 2), dx, dy, width, height,
				aspectRatio, shiftX, shiftY, !byFsr && lastFrameAccuracy.active() ? ", accurate (flicker filter / 16-bit)" : "");
		if (said != line)
		{
			said = line;
			ps5::diag::mark("%s", line);
		}
	}
	if (byFsr)
		return;
#endif
	// Bound here, after the bars beside the picture and the upscaling, which bind pipelines of their own:
	// bound before them, the picture was drawn with the bars' pipeline, out of shape (2026-11-15).
	if (config::Rotate90)
		quadRotatePipeline->BindPipeline(commandBuffer);
	else
		quadPipeline->BindPipeline(commandBuffer);

	vk::Viewport viewport(dx, dy, width - dx * 2, height - dy * 2);
	commandBuffer.setViewport(0, viewport);
	commandBuffer.setScissor(0, vk::Rect2D(vk::Offset2D(dx, dy), vk::Extent2D(width - dx * 2, height - dy * 2)));
	// The game's frame with what the PowerVR2 does as it writes it out (flicker filter, 16-bit packing),
	// when the renderer asked for it (SetFrameAccuracy). The same quad, so nothing else changes. A frame
	// made by frame generation is the size of the game's frame, so the same distances apply to it.
	if (lastFrameAccuracy.active())
	{
		QuadPipeline *pipeline = config::Rotate90 ? quadAccurateRotatePipeline.get() : quadAccuratePipeline.get();
		QuadDrawer *drawer = config::Rotate90 ? quadAccurateRotateDrawer.get() : quadAccurateDrawer.get();
		pipeline->BindPipeline(commandBuffer);
		FrameAccuracy accuracy = lastFrameAccuracy;
		// Its distances are in pixels of the game's picture: here in those of the one shown.
		accuracy.flicker[0] *= (float)extent.height / gameExtent.height;
		accuracy.quantAux[0] *= (float)extent.height / gameExtent.height;
		drawer->Draw(commandBuffer, imageView, vtx, !config::LinearInterpolation, accuracy.flicker);
		return;
	}
	if (config::Rotate90)
		quadRotateDrawer->Draw(commandBuffer, imageView, vtx, !config::LinearInterpolation);
	else
		quadDrawer->Draw(commandBuffer, imageView, vtx, !config::LinearInterpolation);
}

size_t VulkanContext::SavePipelineCache()
{
	if (!device || !pipelineCache)
		return 0;
	std::vector<u8> cacheData;
	try {
		cacheData = device->getPipelineCacheData(*pipelineCache);
	} catch (const vk::SystemError&) {
		return 0;
	}
	if (cacheData.empty())
		return 0;
	std::string cachePath = hostfs::getShaderCachePath("vulkan_pipeline.cache");
	// The file as it is already holds this: nothing to write (reading it costs the drive nothing).
	if (FILE *old = nowide::fopen(cachePath.c_str(), "rb"))
	{
		std::vector<u8> chunk(64 * 1024);
		size_t offset = 0;
		bool same = true;
		while (same)
		{
			const size_t n = std::fread(chunk.data(), 1, chunk.size(), old);
			if (n == 0)
				break;
			same = offset + n <= cacheData.size() && std::memcmp(chunk.data(), &cacheData[offset], n) == 0;
			offset += n;
		}
		std::fclose(old);
		if (same && offset == cacheData.size())
			return cacheData.size();
	}
	FILE *f = nowide::fopen(cachePath.c_str(), "wb");
	if (f == nullptr)
		return 0;
	(void)std::fwrite(&cacheData[0], 1, cacheData.size(), f);
	std::fclose(f);
	return cacheData.size();
}

void VulkanContext::WaitIdle() const
{
	try {
		graphicsQueue.waitIdle();
	} catch (const vk::Error &err) {
		WARN_LOG(RENDERER, "WaitIdle: %s", err.what());
	}
}

vk::CommandBuffer VulkanContext::PrepareOverlay(bool vmu, bool crosshair)
{
	return overlay->Prepare(*commandPools[GetCurrentImageIndex()], vmu, crosshair);
}

 void VulkanContext::DrawOverlay(float scaling, bool vmu, bool crosshair)
{
	 if (IsValid())
		 overlay->Draw(GetCurrentCommandBuffer(), vk::Extent2D(width, height), scaling, vmu, crosshair);
}

extern Renderer *renderer;

void VulkanContext::PresentFrame(vk::Image image, vk::ImageView imageView, const vk::Extent2D& extent, float aspectRatio) noexcept
{
	lastFrameView = imageView;
	lastFrameExtent = extent;
	lastFrameAR = aspectRatio;
	// A new picture (image given) takes the FrameAccuracy the renderer set for it, or none: the
	// framebuffer emulation and other callers do not set one. Showing the last frame again
	// (no image) keeps the one it had.
	if (image || !imageView)
	{
		lastFrameAccuracy = pendingFrameAccuracy;
		pendingFrameAccuracy = FrameAccuracy();
	}

	if (imageView && IsValid())
	{
		try {
			NewFrame();
			auto overlayCmdBuffer = PrepareOverlay(config::FloatVMUs, true);
			gui_draw_osd();
			if (GetVendorID() == VulkanContext::VENDOR_NVIDIA && image)
			{
				vk::ImageMemoryBarrier barrier(
						vk::AccessFlagBits::eColorAttachmentWrite,
				        vk::AccessFlagBits::eShaderRead,
				        vk::ImageLayout::eShaderReadOnlyOptimal,
				        vk::ImageLayout::eShaderReadOnlyOptimal,
				        vk::QueueFamilyIgnored,
				        vk::QueueFamilyIgnored,
				        image,
				        vk::ImageSubresourceRange(vk::ImageAspectFlagBits::eColor, 0, 1, 0, 1));
				GetCurrentCommandBuffer().pipelineBarrier(
						vk::PipelineStageFlagBits::eColorAttachmentOutput,
						vk::PipelineStageFlagBits::eFragmentShader,
						{},
						nullptr, nullptr,
						barrier
				);
			}
#ifdef USE_PS5
			// What this present shows: the game's picture, or with frame
			// generation one made between the last and this (ps5_framegen.cpp).
			vk::ImageView shown = imageView;
			vk::Extent2D shownExtent = extent;
			if (lastFrameView)
			{
				if (image)
				{
					// A new picture of the game's: how many presents it has, as Present() counts them.
					generatedSlot = 0;
					generatedSlots = ps5::framegen::wanted() && !gui_is_open() && swapOnVSync && !ps5::variableRefresh
							? ps5display::perFrame(swapInterval) * gameSwapInterval : 1;
				}
				shown = ps5::framegen::show(GetCurrentCommandBuffer(), (bool)image, imageView, extent, generatedSlot,
						generatedSlots);
				if (!gui_is_open())
					ps5::perf::present((bool)image, shown != imageView);
				// FSR upscales the picture in a render pass of its own, before this one; SSAA's
				// down-sampling and SMAA first (ps5_aa.cpp), which hand on a picture of their own.
				int dx = 0, dy = 0;
				ps5PictureBox(width, height, aspectRatio, dx, dy);
				const vk::Rect2D region(vk::Offset2D(dx, dy), vk::Extent2D(width - dx * 2, height - dy * 2));
				const bool fresh = (bool)image || shown != imageView;
				shown = ps5::aa::apply(GetCurrentCommandBuffer(), fresh, shown, shownExtent, region);
				ps5::fsr::upscale(GetCurrentCommandBuffer(), fresh, shown, shownExtent, region);
				if (dx > 0 || dy > 0)
					ps5::border::prepare(GetCurrentCommandBuffer(), (bool)image, shown, shownExtent);
			}
#else
			const vk::ImageView shown = imageView;
			const vk::Extent2D shownExtent = extent;
#endif
			BeginRenderPass();

			if (lastFrameView) // Might have been nullified if swap chain recreated
				DrawFrame(shown, shownExtent, aspectRatio, extent);

			BeginMenusLayer();
#ifdef USE_PS5
			DrawOverlay(config::UIScaling / 100.f, config::FloatVMUs, true);	// as before the windows' scale followed the screen (gui_updateStyle)
#else
			DrawOverlay(settings.display.uiScale, config::FloatVMUs, true);
#endif
			imguiDriver->renderDrawData(ImGui::GetDrawData(), false);
			EndFrame(overlayCmdBuffer);
			static_cast<BaseVulkanRenderer*>(renderer)->RenderVideoRouting();
			
		} catch (const InvalidVulkanContext&) {
			// Re-create swap chain
			resized = true;
		}
	}
}

#if defined(USE_PS5)
// A game has closed (BaseVulkanRenderer::gameEnded, on this thread): what the
// picture's own steps made for it goes. FSR's, the side picture's and frame
// generation's images are the size of the game's picture or the screen, and
// are made again for the next game's first frame, as after a new swapchain.
void VulkanContext::ReleaseGameResources()
{
	WaitIdle();
	lastFrameView = nullptr;
	ps5::fsr::reset();
	ps5::hdr::reset();
	ps5::aa::reset();
	ps5::border::reset();
	ps5::framegen::reset();
	// The memory line once every image has been through a frame again.
	ps5display::memoryIn = (int)imageViews.size() + 1;
}
#endif

void VulkanContext::PresentLastFrame()
{
	if (lastFrameView && IsValid())
		DrawFrame(lastFrameView, lastFrameExtent, lastFrameAR, lastFrameExtent);
}

void VulkanContext::term()
{
	lastFrameView = nullptr;
	if (device && graphicsQueue)
		WaitIdle();
	if (device && !drawFences.empty())
	{
		std::vector<vk::Fence> allFences = vk::uniqueToRaw(drawFences);
		try {
			vk::Result res = device->waitForFences(allFences, true, UINT64_MAX);
			if (res != vk::Result::eSuccess)
				INFO_LOG(RENDERER, "VulkanContext::term: waitForFences failed %d", (int)res);
		} catch (const vk::SystemError& e) {
		}
	}
	inFlightObjects.clear();
	imguiDriver.reset();
#ifdef USE_PS5
	gpuTimer.term();
#endif
	SavePipelineCache();
	overlay.reset();
#ifdef USE_PS5
	ps5::fsr::reset();
	ps5::hdr::reset();
	ps5::aa::reset();
	ps5::border::reset();
	ps5::framegen::reset();
#endif
	ShaderCompiler::Term();
	swapChain.reset();
	imageViews.clear();
	framebuffers.clear();
	renderPass.reset();
	quadDrawer.reset();
	quadPipeline.reset();
	quadPipelineWithAlpha.reset();
	quadRotateDrawer.reset();
	quadRotatePipeline.reset();
	quadAccurateDrawer.reset();
	quadAccuratePipeline.reset();
	quadAccurateRotateDrawer.reset();
	quadAccurateRotatePipeline.reset();
	shaderManager.reset();
	descriptorPool.reset();
	commandBuffers.clear();
	commandPools.clear();
	imageAcquiredSemaphores.clear();
	renderCompleteSemaphores.clear();
	drawFences.clear();
	allocator.Term();
#ifndef USE_SDL
	surface.reset();
#else
	if (instance && surface)
		instance->destroySurfaceKHR(surface.release());
#endif
	pipelineCache.reset();
	swappyvk::detachDevice();
	device.reset();
#ifdef VK_DEBUG
#ifndef __ANDROID__
	debugUtilsMessenger.reset();
#else
	debugReportCallback.reset();
#endif
#endif
	instance.reset();
#if defined(__ANDROID__) && HOST_CPU == CPU_ARM64
	unloadVulkanDriver();
#endif
}

void VulkanContext::DoSwapAutomation()
{
#ifdef TEST_AUTOMATION
	extern bool do_screenshot;

	if (do_screenshot)
	{
		bool supportsBlit = true;
		vk::FormatProperties properties;
		physicalDevice.getFormatProperties(presentFormat, &properties);
		if (!(properties.optimalTilingFeatures & vk::FormatFeatureFlagBits::eBlitSrc))
			supportsBlit = false;
		physicalDevice.getFormatProperties(vk::Format::eR8G8B8A8Unorm, &properties);
		if (!(properties.linearTilingFeatures & vk::FormatFeatureFlagBits::eBlitDst))
			supportsBlit = false;

		{
			vk::Image srcImage = device->getSwapchainImagesKHR(*swapChain)[currentImage];

			vk::ImageCreateInfo imageCreateInfo(vk::ImageCreateFlags(), vk::ImageType::e2D, vk::Format::eR8G8B8A8Unorm,
					vk::Extent3D(width, height, 1), 1, 1,
					vk::SampleCountFlagBits::e1, vk::ImageTiling::eLinear, vk::ImageUsageFlagBits::eTransferDst,
					vk::SharingMode::eExclusive, nullptr, vk::ImageLayout::eUndefined);
			vk::UniqueImage dstImage = device->createImageUnique(imageCreateInfo);

			vk::MemoryRequirements memReq = device->getImageMemoryRequirements(*dstImage);
			u32 memoryType = findMemoryType(physicalDevice.getMemoryProperties(), memReq.memoryTypeBits,
					vk::MemoryPropertyFlagBits::eHostCoherent | vk::MemoryPropertyFlagBits::eHostVisible);
			vk::UniqueDeviceMemory deviceMemory = device->allocateMemoryUnique(vk::MemoryAllocateInfo(memReq.size, memoryType));
			device->bindImageMemory(dstImage.get(), *deviceMemory, 0);

			vk::UniqueCommandBuffer cmdBuffer = std::move(device->allocateCommandBuffersUnique(
					vk::CommandBufferAllocateInfo(*commandPools.back(), vk::CommandBufferLevel::ePrimary, 1)).front());
			cmdBuffer->begin(vk::CommandBufferBeginInfo(vk::CommandBufferUsageFlagBits::eOneTimeSubmit));

			// Transition destination image to transfer destination layout
			vk::ImageMemoryBarrier barrier(vk::AccessFlags(), vk::AccessFlagBits::eTransferWrite,
					vk::ImageLayout::eUndefined, vk::ImageLayout::eTransferDstOptimal,
					vk::QueueFamilyIgnored, vk::QueueFamilyIgnored,
					*dstImage, vk::ImageSubresourceRange(vk::ImageAspectFlagBits::eColor, 0, 1, 0, 1));
			cmdBuffer->pipelineBarrier(vk::PipelineStageFlagBits::eTransfer, vk::PipelineStageFlagBits::eTransfer,
					vk::DependencyFlags(), nullptr, nullptr, barrier);
			// Transition swapchain image from present to transfer source layout
			barrier = vk::ImageMemoryBarrier(vk::AccessFlagBits::eMemoryRead, vk::AccessFlagBits::eTransferRead,
								vk::ImageLayout::ePresentSrcKHR, vk::ImageLayout::eTransferSrcOptimal,
								vk::QueueFamilyIgnored, vk::QueueFamilyIgnored,
								srcImage, vk::ImageSubresourceRange(vk::ImageAspectFlagBits::eColor, 0, 1, 0, 1));
			cmdBuffer->pipelineBarrier(vk::PipelineStageFlagBits::eTransfer, vk::PipelineStageFlagBits::eTransfer,
								vk::DependencyFlags(), nullptr, nullptr, barrier);

			if (supportsBlit)
			{
				vk::Offset3D blitSize(width, height, 1);
				vk::ImageBlit imageBlit(
						vk::ImageSubresourceLayers(vk::ImageAspectFlagBits::eColor, 0, 0, 1), { vk::Offset3D(), blitSize },
						vk::ImageSubresourceLayers(vk::ImageAspectFlagBits::eColor, 0, 0, 1), { vk::Offset3D(), blitSize });
				cmdBuffer->blitImage(srcImage, vk::ImageLayout::eTransferSrcOptimal, *dstImage, vk::ImageLayout::eTransferDstOptimal,
						imageBlit, vk::Filter::eNearest);
			}
			else
			{
				vk::ImageCopy imageCopy(vk::ImageSubresourceLayers(vk::ImageAspectFlagBits::eColor, 0, 0, 1), vk::Offset3D(),
						vk::ImageSubresourceLayers(vk::ImageAspectFlagBits::eColor, 0, 0, 1), vk::Offset3D(), { width, height, 1 });
				cmdBuffer->copyImage(srcImage, vk::ImageLayout::eTransferSrcOptimal, *dstImage, vk::ImageLayout::eTransferDstOptimal,
										imageCopy);
			}
			// Transition destination image to general layout, which is the required layout for mapping the image memory later on
			barrier = vk::ImageMemoryBarrier(vk::AccessFlagBits::eTransferWrite, vk::AccessFlagBits::eMemoryRead,
											vk::ImageLayout::eTransferDstOptimal, vk::ImageLayout::eGeneral,
											vk::QueueFamilyIgnored, vk::QueueFamilyIgnored,
											*dstImage, vk::ImageSubresourceRange(vk::ImageAspectFlagBits::eColor, 0, 1, 0, 1));
			cmdBuffer->pipelineBarrier(vk::PipelineStageFlagBits::eTransfer, vk::PipelineStageFlagBits::eTransfer,
					vk::DependencyFlags(), nullptr, nullptr, barrier);
			// Transition back the swap chain image after the blit is done
			barrier = vk::ImageMemoryBarrier(vk::AccessFlagBits::eTransferRead, vk::AccessFlagBits::eMemoryRead,
											vk::ImageLayout::eTransferSrcOptimal, vk::ImageLayout::ePresentSrcKHR,
											vk::QueueFamilyIgnored, vk::QueueFamilyIgnored,
											srcImage, vk::ImageSubresourceRange(vk::ImageAspectFlagBits::eColor, 0, 1, 0, 1));
			cmdBuffer->pipelineBarrier(vk::PipelineStageFlagBits::eTransfer, vk::PipelineStageFlagBits::eTransfer,
					vk::DependencyFlags(), nullptr, nullptr, barrier);
			cmdBuffer->end();
			vk::PipelineStageFlags wait_stage = vk::PipelineStageFlagBits::eColorAttachmentOutput;
			vk::SubmitInfo submitInfo(nullptr, nullptr, cmdBuffer.get(), nullptr);
			graphicsQueue.submit(submitInfo, nullptr);
			graphicsQueue.waitIdle();

			vk::ImageSubresource subresource(vk::ImageAspectFlagBits::eColor, 0, 0);
			vk::SubresourceLayout subresourceLayout;
			device->getImageSubresourceLayout(*dstImage, &subresource, &subresourceLayout);

			u8* img = (u8*)device->mapMemory(*deviceMemory, 0, vk::WholeSize);
			img += subresourceLayout.offset;

			u8 *end = img + settings.display.width * settings.display.height * 4;
			if (!supportsBlit && presentFormat == vk::Format::eB8G8R8A8Unorm)
			{
				for (u8 *p = img; p < end; p += 4)
				{
					u8 b = p[0];
					p[0] = p[2];
					p[2] = b;
					p[3] = 0xff;
				}
			}
			else
			{
				for (u8 *p = img; p < end; p += 4)
					p[3] = 0xff;
			}
			dump_screenshot(img, settings.display.width, settings.display.height, true, subresourceLayout.rowPitch, false);

			device->unmapMemory(*deviceMemory);
		}
		dc_exit();
	}
#endif
}

bool VulkanContext::HasSurfaceDimensionChanged() const
{
	vk::SurfaceCapabilitiesKHR surfaceCapabilities =
			physicalDevice.getSurfaceCapabilitiesKHR(GetSurface());
	vk::Extent2D swapchainExtent;
	if (surfaceCapabilities.currentExtent.width == std::numeric_limits<uint32_t>::max())
	{
		// If the surface size is undefined, the size is set to the size of the images requested.
		swapchainExtent.width = std::min(
				std::max(width, surfaceCapabilities.minImageExtent.width),
				surfaceCapabilities.maxImageExtent.width);
		swapchainExtent.height = std::min(
				std::max(height, surfaceCapabilities.minImageExtent.height),
				surfaceCapabilities.maxImageExtent.height);
	}
	else
	{
		// If the surface size is defined, the swap chain size must match
		swapchainExtent = surfaceCapabilities.currentExtent;
	}
	return width != swapchainExtent.width || height != swapchainExtent.height;
}

void VulkanContext::SetWindowSize(u32 width, u32 height)
{
	if (width != this->width || height != this->height)
	{
		this->width = width;
		this->height = height;
		// When the window is minimized, it can happen that the max surface dimension is 0,0
		// In this case, the context becomes invalid but we keep the previous
		// dimensions to not confuse the renderer and imgui
		if (width != 0)
			settings.display.width = width;

		if (height != 0)
			settings.display.height = height;

		resize();
	}
}

void VulkanContext::Create(void *window, void *display) {
	new VulkanContext(window, display);
}

VulkanContext::VulkanContext(void *window, void *display)
	: GraphicsContext(window, display)
{
	if (!init())
		throw FlycastException("Vulkan initialization failed");
}

VulkanContext::~VulkanContext() {
	term();
}

bool VulkanContext::GetLastFrame(std::vector<u8>& data, int& width, int& height)
{
	if (!lastFrameView)
		return false;

	if (width != 0) {
		height = width / lastFrameAR;
	}
	else if (height != 0) {
		width = lastFrameAR * height;
	}
	else
	{
		width = lastFrameExtent.width;
		height = lastFrameExtent.height;
		if (config::Rotate90)
			std::swap(width, height);
		// We need square pixels for PNG
		int w = lastFrameAR * height;
		if (width > w)
			height = width / lastFrameAR;
		else
			width = w;
	}

	vk::Format imageFormat = vk::Format::eR8G8B8A8Unorm;
	const vk::ImageUsageFlags imageUsage = vk::ImageUsageFlagBits::eColorAttachment | vk::ImageUsageFlagBits::eTransferSrc;

	// Test if RGB8 is natively supported to avoid having to do a format conversion
	bool nativeRgb8 = false;
	vk::ImageFormatProperties rgb8Properties{};
	if (physicalDevice.getImageFormatProperties(vk::Format::eR8G8B8Unorm, vk::ImageType::e2D, vk::ImageTiling::eOptimal, imageUsage, {}, &rgb8Properties) == vk::Result::eSuccess)
	{
		nativeRgb8 = true;
		imageFormat = vk::Format::eR8G8B8Unorm;
	}

	// color attachment
	FramebufferAttachment attachment(physicalDevice, *device);
	attachment.Init(width, height, imageFormat, imageUsage, "screenshot");
	// command buffer
	vk::UniqueCommandBuffer commandBuffer = std::move(device->allocateCommandBuffersUnique(
			vk::CommandBufferAllocateInfo(*commandPools.back(), vk::CommandBufferLevel::ePrimary, 1)).front());
	commandBuffer->begin(vk::CommandBufferBeginInfo(vk::CommandBufferUsageFlagBits::eOneTimeSubmit));

	static const float scopeColor[4] = { 1.0f, 1.0f, 0.0f, 1.0f };
	CommandBufferDebugScope cmdBufDebug(commandBuffer.get(), "GetLastFrame", scopeColor);

	// render pass
	vk::AttachmentDescription attachmentDescription = vk::AttachmentDescription(vk::AttachmentDescriptionFlags(), imageFormat, vk::SampleCountFlagBits::e1,
			vk::AttachmentLoadOp::eClear, vk::AttachmentStoreOp::eStore, vk::AttachmentLoadOp::eDontCare, vk::AttachmentStoreOp::eDontCare,
			vk::ImageLayout::eUndefined, vk::ImageLayout::eTransferSrcOptimal);
	vk::AttachmentReference colorReference(0, vk::ImageLayout::eColorAttachmentOptimal);
	vk::SubpassDescription subpass(vk::SubpassDescriptionFlags(), vk::PipelineBindPoint::eGraphics, nullptr, colorReference,
			nullptr, nullptr);
	vk::UniqueRenderPass renderPass = device->createRenderPassUnique(vk::RenderPassCreateInfo(vk::RenderPassCreateFlags(),
    		attachmentDescription,	subpass));
	// framebuffer
	vk::ImageView imageView = attachment.GetImageView();
	vk::UniqueFramebuffer framebuffer = device->createFramebufferUnique(vk::FramebufferCreateInfo(vk::FramebufferCreateFlags(),
				*renderPass, imageView, width, height, 1));
	vk::ClearValue clearValue;
	commandBuffer->beginRenderPass(vk::RenderPassBeginInfo(*renderPass, *framebuffer, vk::Rect2D({0, 0}, {(u32)width, (u32)height}), clearValue),
			vk::SubpassContents::eInline);

	// Pipeline
	QuadPipeline pipeline(true, config::Rotate90);
	pipeline.Init(shaderManager.get(), *renderPass, 0);
	pipeline.BindPipeline(*commandBuffer);

	// Draw
	QuadVertex vtx[4] {
		{ -1, -1, 0, 0, 0 },
		{  1, -1, 0, 1, 0 },
		{ -1,  1, 0, 0, 1 },
		{  1,  1, 0, 1, 1 },
	};

	vk::Viewport viewport(0, 0, width, height);
	commandBuffer->setViewport(0, viewport);
	commandBuffer->setScissor(0, vk::Rect2D(vk::Offset2D(0, 0), vk::Extent2D(width, height)));
	QuadDrawer drawer;
	drawer.Init(&pipeline);
	drawer.Draw(*commandBuffer, lastFrameView, vtx, false);
	commandBuffer->endRenderPass();

	if (vendorID == VENDOR_ARM)
	{
		// Mali GPUs need an extra mem barrier here for some reason
		vk::MemoryBarrier memoryBarrier(
				vk::AccessFlagBits::eColorAttachmentWrite,
				vk::AccessFlagBits::eTransferRead);
		commandBuffer->pipelineBarrier(vk::PipelineStageFlagBits::eColorAttachmentOutput,
						vk::PipelineStageFlagBits::eTransfer, {}, memoryBarrier, nullptr, nullptr);
	}

	// Copy back
	vk::BufferImageCopy copyRegion(0, width, height, vk::ImageSubresourceLayers(vk::ImageAspectFlagBits::eColor, 0, 0, 1), vk::Offset3D(0, 0, 0),
			vk::Extent3D(width, height, 1));
	commandBuffer->copyImageToBuffer(attachment.GetImage(), vk::ImageLayout::eTransferSrcOptimal,
			*attachment.GetBufferData()->buffer, copyRegion);

	vk::BufferMemoryBarrier bufferMemoryBarrier(
			vk::AccessFlagBits::eTransferWrite,
			vk::AccessFlagBits::eHostRead,
			vk::QueueFamilyIgnored,
			vk::QueueFamilyIgnored,
			*attachment.GetBufferData()->buffer,
			0,
			vk::WholeSize);
	commandBuffer->pipelineBarrier(vk::PipelineStageFlagBits::eTransfer,
					vk::PipelineStageFlagBits::eHost, {}, nullptr, bufferMemoryBarrier, nullptr);
	cmdBufDebug.end();
	commandBuffer->end();

	vk::UniqueFence fence = device->createFenceUnique(vk::FenceCreateInfo());
	vk::SubmitInfo submitInfo(nullptr, nullptr, commandBuffer.get(), nullptr);
	graphicsQueue.submit(submitInfo, *fence);

	vk::Result res = device->waitForFences(fence.get(), true, UINT64_MAX);
	if (res != vk::Result::eSuccess)
		WARN_LOG(RENDERER, "VulkanContext::GetLastFrame: waitForFences failed %d", (int)res);

	const u8 *img = (const u8 *)attachment.GetBufferData()->MapMemory();
	data.clear();
	if (nativeRgb8)
	{
		// Format is already RGB, can be directly copied
		data.resize(width * height * 3);
		std::memcpy(data.data(), img, width * height * 3);
	}
	else
	{
		data.reserve(width * height * 3);
		// RGBA -> RGB
		for (int y = 0; y < height; y++)
		{
			for (int x = 0; x < width; x++)
			{
				data.push_back(*img++);
				data.push_back(*img++);
				data.push_back(*img++);
				img++;
			}
		}
	}
	attachment.GetBufferData()->UnmapMemory();

	return true;
}

void VulkanContext::setSwapInterval(int interval)
{
	interval = std::min(interval, 2);
	if (gameSwapInterval != interval) {
		NOTICE_LOG(RENDERER, "Swap interval changed to %d", swapOnVSync ? swapInterval * interval : 0);
		swappyvk::setSwapInterval(interval);
	}
	gameSwapInterval = interval;
}
