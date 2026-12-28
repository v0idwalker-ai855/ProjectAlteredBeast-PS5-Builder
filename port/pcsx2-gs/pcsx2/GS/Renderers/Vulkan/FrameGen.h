// Frame generation for the Vulkan renderer: pictures between two pictures of the game (Original 30, 60, 120).
// Part of ProjectAlteredBeast-PS5-Builder. SPDX-License-Identifier: GPL-3.0-or-later
//
// Per emulated refresh, outside a render pass:
//   const u32 n = fg.Push(cmd, view_of_the_merged_picture, w, h, drawn);   // n = pictures to present in this refresh (1 or 2)
//   for (i < n) if (fg.Wants(i)) fg.Generate(cmd, i, out_view); else present the merged picture itself
// Everything is recorded into the caller's command buffer. The caller's picture must be in SHADER_READ_ONLY_OPTIMAL,
// `out_view` an rgba8 storage image of the same size in GENERAL. Nothing here waits for the GPU.
#pragma once

#ifdef FRAMEGEN_STANDALONE
#include <vulkan/vulkan.h>
#else
#include "GS/Renderers/Vulkan/VKLoader.h"
#endif

#include "ps5sx2/ps5_framegen.h"

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

class FrameGen
{
public:
	// `compile` makes a module of a whole GLSL compute shader; `source` is shaders/vulkan/framegen.glsl.
	bool Init(VkPhysicalDevice gpu, VkDevice device, const std::string& source, const std::function<VkShaderModule(const std::string&)>& compile);
	void Destroy(); // the GPU must be idle
	bool Ready() const { return m_device != VK_NULL_HANDLE; }

	void SetMode(int pictures); // 0 (or 30) = off, 60, 120. 120 = two presents per refresh, for a 119.88 Hz output
	void SetHalf(bool half) { m_half = half; } // at 120: both presents of a refresh show the same picture
	int Mode() const { return m_mode; }

	// `drawn`: the game wrote the picture in this refresh. The picture may still be the same one: that is measured and learned.
	// `scene`: the same picture without the status display and the menus, if there is one. Only the scene is moved, and they are put over it.
	// Returns 0 when it cannot work (no memory): present as without frame generation.
	std::uint32_t Push(VkCommandBuffer cmd, VkImageView picture, std::uint32_t width, std::uint32_t height, bool drawn, VkImageView scene = VK_NULL_HANDLE);
	bool Wants(std::uint32_t i) const { return m_phase[i & 1] < 0.999f; }
	float Phase(std::uint32_t i) const { return m_phase[i & 1]; }
	// `between`: the scene as it is at that moment, drawn by the renderer itself; only the status display has to be put over it then.
	// `cut`: the two pictures are of different places, there is nothing between them.
	void Generate(VkCommandBuffer cmd, std::uint32_t i, VkImageView out, VkImageView between = VK_NULL_HANDLE, bool cut = false);
	std::vector<float> Times() const; // the phases to come for the next picture, if it stays as long as this one

	void Reset(); // forget the pictures: a loaded state, a menu over the game, another resolution

private:
	enum Pass { COPY, LUMA, COMPARE, DOWN, MOTION, SMOOTH, STATS, DECIDE, DISPLAY, SPLAT, SELECT, CALM, SYNTH, COMPOSE, PASSES };
	static constexpr int LEVELS = 5, RING = 16;
	struct Image { VkImage image = VK_NULL_HANDLE; VkDeviceMemory memory = VK_NULL_HANDLE; VkImageView view = VK_NULL_HANDLE; std::uint32_t w = 0, h = 0; };
	struct Buffer { VkBuffer buffer = VK_NULL_HANDLE; VkDeviceMemory memory = VK_NULL_HANDLE; std::uint32_t* map = nullptr; };
	struct Picture { Image color; std::array<Image, LEVELS> luma; };
	struct Constants { float size[2], in_size[2], base[2], t, param; std::int32_t arg[4]; };
	struct Bind { VkImageView tex[6]; VkImageView color, vector, luma, near_, front; };

	bool Make(Image& i, std::uint32_t w, std::uint32_t h, VkFormat format);
	bool Make(Buffer& b, VkDeviceSize size, bool host);
	void Free(Image& i);
	void Free(Buffer& b);
	bool Resize(std::uint32_t w, std::uint32_t h);
	void FreePictures();
	void Run(VkCommandBuffer cmd, Pass pass, const Bind& bind, Constants c, std::uint32_t w, std::uint32_t h);
	void Barrier(VkCommandBuffer cmd);
	void Take(VkCommandBuffer cmd, VkImageView picture, VkImageView scene);  // picture -> the current one's copy and pyramid
	void Motion(VkCommandBuffer cmd);
	void ReadRing();

	VkPhysicalDevice m_gpu = VK_NULL_HANDLE;
	VkDevice m_device = VK_NULL_HANDLE;
	VkDescriptorSetLayout m_set_layout = VK_NULL_HANDLE;
	VkPipelineLayout m_layout = VK_NULL_HANDLE;
	VkSampler m_sampler = VK_NULL_HANDLE;
	std::array<VkPipeline, PASSES> m_pipeline{};

	std::uint32_t m_w = 0, m_h = 0, m_box = 1;
	std::array<Picture, 2> m_picture{}; // m_now = cur, the other one = prev
	std::array<std::array<Image, LEVELS>, 2> m_field{}; // F, B
	std::array<Image, 2> m_smooth{};
	Image m_calm; // what to do where the motion is not to be trusted (PASS_CALM)
	Image m_full; // the current picture with the status display and the menus on it; m_picture's are without them when the game gave both
	Image m_near, m_front, m_select, m_display, m_probe; // m_probe: level 0 of a picture that is only compared
	Buffer m_stats, m_ring;
	bool m_apart = false; // the current picture came with its scene
	bool m_fresh = false; // the images were just made: their layout is still undefined

	int m_mode = 0;
	bool m_half = false;
	// The picture halfway between two of the game's, as PS5SX2 makes it (ps5sx2/ps5_framegen.h: FSR 3's optical flow and Swordpdf's
	// interpolation), of the scene alone: the status display and the menus are put over it from the game's own picture.
	std::unique_ptr<ps5::framegen::interpolator> m_maker;
	bool m_made = false;     // its picture lies between the two kept
	bool m_failed = false;   // it could not start: the game's own pictures are shown
	bool Between(VkCommandBuffer cmd, bool follows);
	int m_now = 0, m_held = 0;       // m_held: how many pictures are kept (0..2)
	bool m_motion = false;           // F and B are for the two pictures kept
	std::uint32_t m_age = 0;         // refreshes since the current picture came
	std::uint32_t m_period = 1;      // refreshes a picture is expected to stay
	std::uint32_t m_last_gap = 0;
	std::array<float, 2> m_phase{1.0f, 1.0f};
	std::uint64_t m_pushes = 0;
	std::array<std::uint64_t, RING> m_ring_push{};
	std::array<std::uint8_t, 16> m_changed{}; // by push & 15: 0 not known yet, 1 the same picture, 2 a new one
	float m_done = -1.0f;            // the phase whose SELECT is in m_select
};
