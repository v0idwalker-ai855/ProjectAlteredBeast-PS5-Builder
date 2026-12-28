// Part of ProjectAlteredBeast-PS5-Builder. SPDX-License-Identifier: GPL-3.0-or-later
#include "FrameGen.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace
{
	constexpr std::uint32_t kTextures = 6, kBindings = 13;
	constexpr std::uint32_t kBins = 48 * 48, kMaxColumns = 1000, kMaxRows = 800; // block numbers must fit 16 bits (framegen.glsl, SPLAT)
	constexpr const char* kNames[] = {"COPY", "LUMA", "COMPARE", "DOWN", "MOTION", "SMOOTH", "STATS", "DECIDE", "DISPLAY", "SPLAT", "SELECT", "CALM", "SYNTH", "COMPOSE"};
	std::uint32_t up(std::uint32_t a, std::uint32_t b) { return (a + b - 1) / b; }
}

bool FrameGen::Init(VkPhysicalDevice gpu, VkDevice device, const std::string& source, const std::function<VkShaderModule(const std::string&)>& compile)
{
	m_gpu = gpu, m_device = device;
	const VkSamplerCreateInfo sampler = {VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO, nullptr, 0, VK_FILTER_LINEAR, VK_FILTER_LINEAR, VK_SAMPLER_MIPMAP_MODE_NEAREST,
		VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE};
	bool ok = vkCreateSampler(device, &sampler, nullptr, &m_sampler) == VK_SUCCESS;

	std::array<VkDescriptorSetLayoutBinding, kBindings> b{};
	for (std::uint32_t i = 0; i < kBindings; i++)
		b[i] = {i, i < kTextures ? VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER : i < 11 ? VK_DESCRIPTOR_TYPE_STORAGE_IMAGE : VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr};
	const VkDescriptorSetLayoutCreateInfo set = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, nullptr, VK_DESCRIPTOR_SET_LAYOUT_CREATE_PUSH_DESCRIPTOR_BIT_KHR, kBindings, b.data()};
	ok = ok && vkCreateDescriptorSetLayout(device, &set, nullptr, &m_set_layout) == VK_SUCCESS;
	const VkPushConstantRange range = {VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(Constants)};
	const VkPipelineLayoutCreateInfo layout = {VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, nullptr, 0, 1, &m_set_layout, 1, &range};
	ok = ok && vkCreatePipelineLayout(device, &layout, nullptr, &m_layout) == VK_SUCCESS;

	for (int p = 0; ok && p < PASSES; p++)
	{
		const VkShaderModule module = compile("#version 460 core\n#define PASS_" + std::string(kNames[p]) + " 1\n" + source);
		if (!(ok = module != VK_NULL_HANDLE))
			break;
		const VkComputePipelineCreateInfo info = {VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO, nullptr, 0,
			{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_COMPUTE_BIT, module, "main", nullptr}, m_layout, VK_NULL_HANDLE, -1};
		ok = vkCreateComputePipelines(device, VK_NULL_HANDLE, 1, &info, nullptr, &m_pipeline[p]) == VK_SUCCESS;
		vkDestroyShaderModule(device, module, nullptr);
	}
	ok = ok && Make(m_stats, (8 + 3 * kBins) * 4, false) && Make(m_ring, RING * 8, true);
	if (!ok)
		Destroy();
	return ok;
}

void FrameGen::Destroy()
{
	if (m_device == VK_NULL_HANDLE)
		return;
	FreePictures();
	Free(m_stats), Free(m_ring);
	for (VkPipeline& p : m_pipeline)
	{
		if (p != VK_NULL_HANDLE)
			vkDestroyPipeline(m_device, p, nullptr);
		p = VK_NULL_HANDLE;
	}
	if (m_layout != VK_NULL_HANDLE)
		vkDestroyPipelineLayout(m_device, m_layout, nullptr);
	if (m_set_layout != VK_NULL_HANDLE)
		vkDestroyDescriptorSetLayout(m_device, m_set_layout, nullptr);
	if (m_sampler != VK_NULL_HANDLE)
		vkDestroySampler(m_device, m_sampler, nullptr);
	m_maker.reset();
	*this = FrameGen();
}

bool FrameGen::Make(Image& i, std::uint32_t w, std::uint32_t h, VkFormat format)
{
	i.w = w, i.h = h;
	const VkImageCreateInfo info = {VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, nullptr, 0, VK_IMAGE_TYPE_2D, format, {w, h, 1}, 1, 1, VK_SAMPLE_COUNT_1_BIT, VK_IMAGE_TILING_OPTIMAL,
		VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT, VK_SHARING_MODE_EXCLUSIVE, 0, nullptr, VK_IMAGE_LAYOUT_UNDEFINED};
	if (vkCreateImage(m_device, &info, nullptr, &i.image) != VK_SUCCESS)
		return false;
	VkMemoryRequirements need;
	vkGetImageMemoryRequirements(m_device, i.image, &need);
	VkPhysicalDeviceMemoryProperties has;
	vkGetPhysicalDeviceMemoryProperties(m_gpu, &has);
	for (std::uint32_t t = 0; t < has.memoryTypeCount; t++)
	{
		if (!(need.memoryTypeBits >> t & 1) || !(has.memoryTypes[t].propertyFlags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT))
			continue;
		const VkMemoryAllocateInfo allocate = {VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, nullptr, need.size, t};
		if (vkAllocateMemory(m_device, &allocate, nullptr, &i.memory) != VK_SUCCESS)
			continue;
		const VkImageViewCreateInfo view = {VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, nullptr, 0, i.image, VK_IMAGE_VIEW_TYPE_2D, format, {}, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
		return vkBindImageMemory(m_device, i.image, i.memory, 0) == VK_SUCCESS && vkCreateImageView(m_device, &view, nullptr, &i.view) == VK_SUCCESS;
	}
	return false;
}

bool FrameGen::Make(Buffer& b, VkDeviceSize size, bool host)
{
	const VkBufferCreateInfo info = {VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, nullptr, 0, size, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, VK_SHARING_MODE_EXCLUSIVE, 0, nullptr};
	if (vkCreateBuffer(m_device, &info, nullptr, &b.buffer) != VK_SUCCESS)
		return false;
	VkMemoryRequirements need;
	vkGetBufferMemoryRequirements(m_device, b.buffer, &need);
	VkPhysicalDeviceMemoryProperties has;
	vkGetPhysicalDeviceMemoryProperties(m_gpu, &has);
	const VkMemoryPropertyFlags want = host ? VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT : VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;
	for (std::uint32_t t = 0; t < has.memoryTypeCount; t++)
	{
		if (!(need.memoryTypeBits >> t & 1) || (has.memoryTypes[t].propertyFlags & want) != want)
			continue;
		const VkMemoryAllocateInfo allocate = {VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, nullptr, need.size, t};
		if (vkAllocateMemory(m_device, &allocate, nullptr, &b.memory) != VK_SUCCESS)
			continue;
		if (vkBindBufferMemory(m_device, b.buffer, b.memory, 0) != VK_SUCCESS)
			return false;
		if (host && vkMapMemory(m_device, b.memory, 0, VK_WHOLE_SIZE, 0, reinterpret_cast<void**>(&b.map)) != VK_SUCCESS)
			return false;
		if (host)
			std::memset(b.map, 0, static_cast<std::size_t>(size));
		return true;
	}
	return false;
}

void FrameGen::Free(Image& i)
{
	if (i.view != VK_NULL_HANDLE)
		vkDestroyImageView(m_device, i.view, nullptr);
	if (i.image != VK_NULL_HANDLE)
		vkDestroyImage(m_device, i.image, nullptr);
	if (i.memory != VK_NULL_HANDLE)
		vkFreeMemory(m_device, i.memory, nullptr);
	i = Image();
}

void FrameGen::Free(Buffer& b)
{
	if (b.buffer != VK_NULL_HANDLE)
		vkDestroyBuffer(m_device, b.buffer, nullptr);
	if (b.memory != VK_NULL_HANDLE)
		vkFreeMemory(m_device, b.memory, nullptr);
	b = Buffer();
}

void FrameGen::FreePictures()
{
	m_maker.reset(), m_made = false;
	for (Picture& p : m_picture)
	{
		Free(p.color);
		for (Image& i : p.luma)
			Free(i);
	}
	for (auto& f : m_field)
		for (Image& i : f)
			Free(i);
	Free(m_smooth[0]), Free(m_smooth[1]), Free(m_near), Free(m_front), Free(m_select), Free(m_display), Free(m_probe), Free(m_full), Free(m_calm);
	m_w = m_h = 0;
	Reset();
}

bool FrameGen::Resize(std::uint32_t w, std::uint32_t h)
{
	if (w == m_w && h == m_h)
		return true;
	if (m_w)
	{
		vkDeviceWaitIdle(m_device); // the size changes with the resolution setting or the video mode, not while playing
		FreePictures();
	}
	m_box = std::max({up(w, kMaxColumns), up(h, kMaxRows), 1u});
	std::uint32_t lw = std::max(w / m_box, 64u), lh = std::max(h / m_box, 64u);
	bool ok = Make(m_near, up(lw, 4), up(lh, 4), VK_FORMAT_R32_UINT) && Make(m_front, up(lw, 4), up(lh, 4), VK_FORMAT_R32_UINT) &&
	          Make(m_select, up(lw, 2), up(lh, 2), VK_FORMAT_R16G16B16A16_SFLOAT) && Make(m_probe, lw, lh, VK_FORMAT_R32_SFLOAT) && Make(m_display, lw, lh, VK_FORMAT_R32_SFLOAT);
	for (Image& i : m_smooth)
		ok = ok && Make(i, up(lw, 4), up(lh, 4), VK_FORMAT_R16G16B16A16_SFLOAT);
	for (Picture& p : m_picture)
		ok = ok && Make(p.color, w, h, VK_FORMAT_R8G8B8A8_UNORM);
	ok = ok && Make(m_full, w, h, VK_FORMAT_R8G8B8A8_UNORM) && Make(m_calm, m_near.w, m_near.h, VK_FORMAT_R16G16B16A16_SFLOAT);
	for (int l = 0; ok && l < LEVELS; l++, lw = std::max(lw / 2, 8u), lh = std::max(lh / 2, 8u))
		for (int k = 0; k < 2; k++)
			ok = ok && Make(m_picture[k].luma[l], lw, lh, VK_FORMAT_R32_SFLOAT) && Make(m_field[k][l], up(lw, 4), up(lh, 4), VK_FORMAT_R16G16B16A16_SFLOAT);
	if (!ok)
	{
		FreePictures();
		return false;
	}
	m_w = w, m_h = h, m_fresh = true;
	return true;
}

void FrameGen::SetMode(int pictures)
{
	const int mode = pictures >= 120 ? 120 : pictures >= 60 ? 60 : 0;
	if (mode != m_mode)
		Reset();
	m_mode = mode;
}

void FrameGen::Reset()
{
	m_held = 0, m_motion = false, m_age = 0, m_period = 1, m_last_gap = 0, m_done = -1.0f;
	m_phase = {1.0f, 1.0f};
	m_changed.fill(0);
}

void FrameGen::Barrier(VkCommandBuffer cmd)
{
	const VkMemoryBarrier b = {VK_STRUCTURE_TYPE_MEMORY_BARRIER, nullptr, VK_ACCESS_SHADER_WRITE_BIT | VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT | VK_ACCESS_TRANSFER_WRITE_BIT};
	constexpr VkPipelineStageFlags s = VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT;
	vkCmdPipelineBarrier(cmd, s, s, 0, 1, &b, 0, nullptr, 0, nullptr);
}

void FrameGen::Run(VkCommandBuffer cmd, Pass pass, const Bind& bind, Constants c, std::uint32_t w, std::uint32_t h)
{
	std::array<VkDescriptorImageInfo, 11> images;
	std::array<VkWriteDescriptorSet, kBindings> writes;
	std::uint32_t n = 0;
	const VkImageView storage[] = {bind.color, bind.vector, bind.luma, bind.near_, bind.front};
	for (std::uint32_t i = 0; i < 11; i++)
	{
		const VkImageView view = i < kTextures ? bind.tex[i] : storage[i - kTextures];
		if (view == VK_NULL_HANDLE)
			continue;
		// the game's picture is the one image that is not ours
		const bool theirs = i == 0 && (pass == COPY || pass == LUMA || (pass == COMPOSE && c.arg[1]));
		images[i] = {i < kTextures ? m_sampler : VK_NULL_HANDLE, view, theirs ? VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_GENERAL};
		writes[n++] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, VK_NULL_HANDLE, i, 0, 1, i < kTextures ? VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER : VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, &images[i], nullptr, nullptr};
	}
	const VkDescriptorBufferInfo buffers[2] = {{m_stats.buffer, 0, VK_WHOLE_SIZE}, {m_ring.buffer, 0, VK_WHOLE_SIZE}};
	for (std::uint32_t i = 0; i < 2; i++)
		writes[n++] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, VK_NULL_HANDLE, 11 + i, 0, 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, nullptr, &buffers[i], nullptr};
	c.size[0] = static_cast<float>(w), c.size[1] = static_cast<float>(h);
	c.base[0] = static_cast<float>(m_probe.w), c.base[1] = static_cast<float>(m_probe.h);
	vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, m_pipeline[pass]);
	vkCmdPushDescriptorSetKHR(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, m_layout, 0, n, writes.data());
	vkCmdPushConstants(cmd, m_layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(c), &c);
	// SPLAT walks the blocks it reads, not the cells it writes
	const std::uint32_t gw = pass == SPLAT ? static_cast<std::uint32_t>(c.in_size[0]) : w, gh = pass == SPLAT ? static_cast<std::uint32_t>(c.in_size[1]) : h;
	vkCmdDispatch(cmd, pass == DECIDE ? 1 : up(gw, 8), pass == DECIDE ? 1 : up(gh, 8), 1);
}

void FrameGen::ReadRing()
{
	// what the GPU found out about earlier pushes. The caller has at most three command buffers under way, and each push is presented, so a push of four refreshes ago is done.
	for (int i = 0; i < RING; i++)
		if (const std::uint64_t push = m_ring_push[i]; push && m_pushes >= push + 4)
		{
			m_changed[push & 15] = m_ring.map[i * 2 + 1] * 5000ull > static_cast<std::uint64_t>(m_probe.w) * m_probe.h ? 2 : 1;
			m_ring_push[i] = 0;
		}
}

void FrameGen::Take(VkCommandBuffer cmd, VkImageView picture, VkImageView scene)
{
	Picture& p = m_picture[m_now];
	m_apart = scene != VK_NULL_HANDLE;
	if (m_apart)
	{
		Bind f{};
		f.tex[0] = picture, f.color = m_full.view;
		Run(cmd, COPY, f, {}, m_w, m_h);
	}
	Bind b{};
	b.tex[0] = m_apart ? scene : picture, b.color = p.color.view;
	Run(cmd, COPY, b, {}, m_w, m_h);
	// level 0 was made for the comparison (m_probe): it becomes this picture's
	std::swap(p.luma[0], m_probe);
	for (int l = 1; l < 1; l++) // the pyramid of the motion search that was here before PS5SX2's
	{
		Bind d{};
		d.tex[0] = p.luma[l - 1].view, d.luma = p.luma[l].view;
		Run(cmd, DOWN, d, {}, p.luma[l].w, p.luma[l].h);
		Barrier(cmd);
	}
}

void FrameGen::Motion(VkCommandBuffer cmd)
{
	const Picture &cur = m_picture[m_now], &prev = m_picture[m_now ^ 1];
	for (int l = LEVELS - 1; l >= 0; l--)
	{
		for (int side = 0; side < 2; side++)
		{
			const Image &anchor = (side ? prev : cur).luma[l], &other = (side ? cur : prev).luma[l], &field = m_field[side][l];
			Bind b{};
			b.tex[0] = anchor.view, b.tex[1] = other.view, b.vector = field.view;
			b.tex[2] = l < LEVELS - 1 ? m_field[side][l + 1].view : prev.luma[l].view;
			Constants c{};
			c.in_size[0] = static_cast<float>(anchor.w), c.in_size[1] = static_cast<float>(anchor.h);
			c.param = side ? 1.0f : -1.0f;
			c.arg[0] = l == LEVELS - 1, c.arg[1] = l == LEVELS - 1 ? 7 : l == 0 ? 1 : 2, c.arg[2] = l == 0, c.arg[3] = l == 2 ? 12 : 0;
			Run(cmd, MOTION, b, c, field.w, field.h);
		}
		Barrier(cmd);
	}
	for (int side = 0; side < 2; side++)
	{
		Bind b{};
		b.tex[0] = m_field[side][0].view, b.vector = m_smooth[side].view;
		Run(cmd, SMOOTH, b, {}, m_smooth[side].w, m_smooth[side].h);
	}
	vkCmdFillBuffer(cmd, m_stats.buffer, 0, VK_WHOLE_SIZE, 0);
	Barrier(cmd);
	Bind b{};
	b.tex[0] = m_smooth[0].view, b.tex[1] = m_smooth[1].view;
	Run(cmd, STATS, b, {}, m_smooth[0].w, m_smooth[0].h);
	Barrier(cmd);
	Run(cmd, DECIDE, Bind{}, {}, 1, 1);
	Barrier(cmd);
	Bind d{};
	d.tex[0] = prev.luma[0].view, d.tex[1] = cur.luma[0].view, d.tex[2] = m_smooth[0].view, d.luma = m_display.view;
	Constants still{};
	still.arg[0] = m_apart; // nothing to look for then
	Run(cmd, DISPLAY, d, still, m_display.w, m_display.h);
	Barrier(cmd);
	m_motion = true, m_done = -1.0f;
}

bool FrameGen::Between(VkCommandBuffer cmd, bool follows)
{
	if (m_failed)
		return false;
	if (!m_maker)
	{
		std::string error;
		m_maker = std::make_unique<ps5::framegen::interpolator>();
		if (!m_maker->create(m_gpu, m_device, m_w, m_h, error, VK_FORMAT_R8G8B8A8_UNORM))
		{
			std::fprintf(stderr, "[framegen] could not start at %ux%u: %s\n", m_w, m_h, error.c_str());
			m_maker.reset(), m_failed = true;
			return false;
		}
		// as PS5SX2 does above 2560x1440: the finest step of the search is most of its cost
		m_maker->set_half_res_flow(static_cast<std::uint64_t>(m_w) * m_h > 2560u * 1440u);
		std::fprintf(stderr, "[framegen] PS5SX2's generator (FSR 3 optical flow) at %ux%u, flow at %s\n", m_w, m_h, m_maker->half_res_flow() ? "half size" : "full size");
		follows = false;
	}
	m_maker->prepare(cmd);
	Barrier(cmd);
	const VkImageCopy all = {{VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, {0, 0, 0}, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, {0, 0, 0}, {m_w, m_h, 1}};
	const VkMemoryBarrier read = {VK_STRUCTURE_TYPE_MEMORY_BARRIER, nullptr, VK_ACCESS_SHADER_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT};
	vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 1, &read, 0, nullptr, 0, nullptr);
	vkCmdCopyImage(cmd, m_picture[m_now].color.image, VK_IMAGE_LAYOUT_GENERAL, m_maker->frame_image(), VK_IMAGE_LAYOUT_GENERAL, 1, &all);
	const bool made = m_maker->record(cmd, !follows);
	m_maker->advance();
	Barrier(cmd);
	static std::uint32_t pictures = 0, done = 0;
	pictures++, done += made;
	if (pictures == 1800)
	{
		double mean = 0, most = 0, flow = 0;
		std::uint32_t count = 0;
		m_maker->take_gpu_time(mean, most, count, flow);
		std::fprintf(stderr, "[framegen] %u of the game's pictures, %u with one between; %.2f ms of the graphics chip each (%.2f the flow), %.2f at most\n", pictures, done, mean, flow, most);
		pictures = done = 0;
	}
	return made;
}

std::uint32_t FrameGen::Push(VkCommandBuffer cmd, VkImageView picture, std::uint32_t width, std::uint32_t height, bool drawn, VkImageView scene)
{
	m_phase = {1.0f, 1.0f};
	if (!m_mode || !Ready())
		return 1;
	const bool same_size = width == m_w && height == m_h;
	if (!Resize(width, height))
		return 0;
	if (!same_size)
		drawn = true;
	if (m_fresh)
	{
		m_fresh = false;
		std::array<VkImageMemoryBarrier, 40> all;
		std::uint32_t n = 0;
		const auto add = [&](const Image& i) {
			all[n++] = {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, nullptr, 0, VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT | VK_ACCESS_TRANSFER_WRITE_BIT, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL,
				VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, i.image, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
		};
		for (const Picture& p : m_picture)
		{
			add(p.color);
			for (const Image& i : p.luma) add(i);
		}
		for (const auto& f : m_field)
			for (const Image& i : f) add(i);
		for (const Image* i : {&m_smooth[0], &m_smooth[1], &m_near, &m_front, &m_select, &m_display, &m_probe, &m_full, &m_calm}) add(*i);
		vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, n, all.data());
	}

	const std::uint64_t push = ++m_pushes;
	m_changed[push & 15] = 0;
	ReadRing();
	bool fresh = drawn;
	if (drawn)
	{
		Bind b{};
		b.tex[0] = scene != VK_NULL_HANDLE ? scene : picture, b.luma = m_probe.view;
		Constants c{};
		c.arg[0] = static_cast<std::int32_t>(std::min(up(m_box, 2), 3u)); // each sample is the middle of four pixels
		Run(cmd, LUMA, b, c, m_probe.w, m_probe.h);
		if (m_held)
		{
			// compared with the newest picture kept: the answer is known a few refreshes later
			const int slot = static_cast<int>(push % RING);
			m_ring.map[slot * 2 + 1] = 0;
			m_ring_push[slot] = push;
			Barrier(cmd);
			Bind d{};
			d.tex[0] = m_probe.view, d.tex[1] = m_picture[m_now].luma[0].view;
			Constants e{};
			e.arg[0] = slot;
			Run(cmd, COMPARE, d, e, m_probe.w, m_probe.h);
		}
		Barrier(cmd);
		// a game that draws the same picture twice: skip every second push once that has been its habit
		int matches = 0;
		bool every_second = true;
		for (std::uint64_t k = 4; k < 12 && push > k; k++, matches++)
			every_second = every_second && m_changed[(push - k) & 15] == (k % 2 == 0 ? 1 : 2);
		if (every_second && matches == 8)
			fresh = false;
	}

	const std::uint32_t subs = m_mode == 120 ? 2 : 1;
	if (fresh || !m_held)
	{
		const std::uint32_t gap = m_age + 1; // refreshes the last picture stayed
		if (m_held)
		{
			// two gaps that differ by one (24 or 25 pictures a second): the longer one, so that a picture is not cut short
			m_period = gap > 4 ? 1 : (m_last_gap && m_last_gap <= 4 && (m_last_gap > gap ? m_last_gap - gap : gap - m_last_gap) <= 1) ? std::max(gap, m_last_gap) : gap;
			m_last_gap = gap;
		}
		m_age = 0;
		m_now ^= 1;
		const bool follows = m_held && gap <= 4 && m_apart == (scene != VK_NULL_HANDLE);
		Take(cmd, picture, scene);
		Barrier(cmd);
		m_made = Between(cmd, follows);
		m_held = std::min(m_held + 1, 2);
		m_motion = false, m_done = -1.0f;
	}
	else
		m_age++;

	if (m_held == 2)
		for (std::uint32_t s = 0; s < subs; s++)
			m_phase[s] = std::min(1.0f, (static_cast<float>(m_age) + (m_half ? 1.0f : static_cast<float>(s + 1) / static_cast<float>(subs))) / static_cast<float>(m_period));
	return subs;
}

std::vector<float> FrameGen::Times() const
{
	std::vector<float> all;
	const std::uint32_t n = m_period * (m_mode == 120 && !m_half ? 2 : 1);
	for (std::uint32_t k = 1; k < n && all.size() < 5; k++)
		all.push_back(static_cast<float>(k) / static_cast<float>(n));
	return all;
}

void FrameGen::Generate(VkCommandBuffer cmd, std::uint32_t i, VkImageView out, VkImageView between, bool cut)
{
	const float t = Phase(i);
	if (m_held < 2)
		return;
	static_cast<void>(between), static_cast<void>(cut);
	Bind b{};
	const Picture& now = m_picture[m_now];
	b.tex[0] = m_made ? m_maker->output_view() : m_picture[t < 0.499f ? m_now ^ 1 : m_now].color.view;
	b.tex[1] = now.color.view, b.tex[4] = (m_apart ? m_full : now.color).view, b.color = out;
	Constants c{};
	c.arg[0] = m_apart, c.arg[2] = m_made;
#ifdef __PROSPERO__
	c.t = 0.55f;
#else
	static const char* const how = std::getenv("AB_FG_SHARP");
	c.t = how ? static_cast<float>(std::atof(how)) : 0.55f;
#endif
	Barrier(cmd);
	Run(cmd, COMPOSE, b, c, m_w, m_h);
}
