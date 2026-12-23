#include "VulkanPostProcessing.h"

#include "VulkanBarrier.h"
#include "VulkanBindless.h"
#include "VulkanDescriptorManager.h"
#include "VulkanPipeline.h"
#include "VulkanTexture.h"
#include "gr_vulkan.h"

#include "cmdline/cmdline.h"
#include "io/timer.h"

namespace graphics::vulkan {

namespace {

// These constants must match bindless-debug-c.sdr
constexpr uint32_t GRID_COLUMNS = 10;
constexpr uint32_t GRID_ROWS = 6;
constexpr uint32_t TILE_SIZE = 180;
constexpr uint32_t WORKGROUP_SIZE = 8; // width and height
constexpr uint32_t EMPTY_TILE = 0xFFFFFFFF;

constexpr uint32_t TILES_PER_PAGE = GRID_COLUMNS * GRID_ROWS;
constexpr uint32_t OUTPUT_WIDTH = GRID_COLUMNS * TILE_SIZE;
constexpr uint32_t OUTPUT_HEIGHT = GRID_ROWS * TILE_SIZE;
constexpr int PAGE_MILLISECONDS = 2000;

// The minimum array stride in std140 is 16 bytes, so the shader reads two tiles from each uvec4
struct TileData {
	struct Tile {
		uint32_t slot = EMPTY_TILE;
		uint32_t layer = 0;
	};
	std::array<Tile, 64> tiles;
};
static_assert(TILES_PER_PAGE <= 64);
static_assert(sizeof(TileData) == 512);
static_assert(sizeof(TileData) <= PostProcessContext::SCRATCH_UBO_SLOT_SIZE);

} // namespace

void VulkanBindlessDebug::shutdown()
{
	if (!m_ctx) {
		return;
	}
	m_ctx->destroyTarget(m_output);
	m_pipelineLayout.reset();
	m_setLayout.reset();
	m_outputValid = false;
	m_failed = false;
}

bool VulkanBindlessDebug::createResources()
{
	if (m_output.view) {
		return true;
	}

	std::array<vk::DescriptorSetLayoutBinding, 2> bindings;
	bindings[0].binding = 0;
	bindings[0].descriptorType = vk::DescriptorType::eStorageImage;
	bindings[0].descriptorCount = 1;
	bindings[0].stageFlags = vk::ShaderStageFlagBits::eCompute;
	bindings[1].binding = 1;
	bindings[1].descriptorType = vk::DescriptorType::eUniformBuffer;
	bindings[1].descriptorCount = 1;
	bindings[1].stageFlags = vk::ShaderStageFlagBits::eCompute;

	vk::DescriptorSetLayoutCreateInfo setInfo;
	setInfo.bindingCount = static_cast<uint32_t>(bindings.size());
	setInfo.pBindings = bindings.data();

	try {
		m_setLayout = m_ctx->device.createDescriptorSetLayoutUnique(setInfo);

		const std::array<vk::DescriptorSetLayout, 2> sets = {getBindlessTable()->setLayout(), m_setLayout.get()};
		vk::PipelineLayoutCreateInfo layoutInfo;
		layoutInfo.setLayoutCount = static_cast<uint32_t>(sets.size());
		layoutInfo.pSetLayouts = sets.data();
		m_pipelineLayout = m_ctx->device.createPipelineLayoutUnique(layoutInfo);
	} catch (const vk::SystemError& e) {
		mprintf(("Vulkan: Failed to create the bindless debug layouts: %s\n", e.what()));
		return false;
	}

	m_output.format = vk::Format::eR16G16B16A16Sfloat;
	m_output.width = OUTPUT_WIDTH;
	m_output.height = OUTPUT_HEIGHT;
	return m_ctx->createImage(OUTPUT_WIDTH, OUTPUT_HEIGHT, m_output.format,
		vk::ImageUsageFlagBits::eStorage | vk::ImageUsageFlagBits::eSampled, vk::ImageAspectFlagBits::eColor,
		m_output.image, m_output.view, m_output.allocation);
}

void VulkanBindlessDebug::execute(vk::CommandBuffer cmd)
{
	m_outputValid = false;

	auto* table = getBindlessTable();
	if (!Cmdline_gr_bindless_debug || !table || m_failed) {
		return;
	}
	if (!createResources()) {
		m_failed = true;
		return;
	}

	const vk::Pipeline pipeline =
		getPipelineManager()->getComputePipeline(SDR_TYPE_BINDLESS_DEBUG, 0, m_pipelineLayout.get());
	if (!pipeline) {
		return;
	}

	GR_DEBUG_SCOPE("Bindless debug");

	const auto handles = VulkanTextureManager::getResident2DTextures();
	const size_t pageCount = std::max<size_t>(1, (handles.size() + TILES_PER_PAGE - 1) / TILES_PER_PAGE);
	const size_t page = static_cast<size_t>(timer_get_milliseconds() / PAGE_MILLISECONDS) % pageCount;

	TileData data;
	size_t fallbackCount = 0;
	for (size_t i = 0; i < TILES_PER_PAGE && page * TILES_PER_PAGE + i < handles.size(); ++i) {
		const auto ref = table->getTexture(handles[page * TILES_PER_PAGE + i]);
		data.tiles[i].slot = ref.slot;
		data.tiles[i].layer = ref.layer;
		if (ref.slot == BindlessSlotAllocator::FALLBACK_SLOT) {
			++fallbackCount;
		}
	}
	if (page != m_loggedPage) {
		m_loggedPage = page;
		mprintf(("Vulkan: Bindless debug page %zu of %zu, %zu resident textures, %zu tiles with the fallback\n",
			page + 1, pageCount, handles.size(), fallbackCount));
	}

	auto* descriptorMgr = getDescriptorManager();
	const vk::DescriptorSet passSet = descriptorMgr->allocateFrameSet(m_setLayout.get());
	if (!passSet) {
		return;
	}

	const vk::DescriptorImageInfo imageInfo(nullptr, m_output.view, vk::ImageLayout::eGeneral);
	const vk::DescriptorBufferInfo bufferInfo(m_ctx->scratchRing.buffer(),
		m_ctx->scratchRing.alloc(descriptorMgr->getCurrentFrame(), &data, sizeof(data)),
		sizeof(data));

	std::array<vk::WriteDescriptorSet, 2> writes;
	writes[0].dstSet = passSet;
	writes[0].dstBinding = 0;
	writes[0].descriptorCount = 1;
	writes[0].descriptorType = vk::DescriptorType::eStorageImage;
	writes[0].pImageInfo = &imageInfo;
	writes[1].dstSet = passSet;
	writes[1].dstBinding = 1;
	writes[1].descriptorCount = 1;
	writes[1].descriptorType = vk::DescriptorType::eUniformBuffer;
	writes[1].pBufferInfo = &bufferInfo;
	m_ctx->device.updateDescriptorSets(writes, nullptr);

	// The final blit of the last frame, or of the other VR eye, can still read the image
	ImageBarrier2 barrier;
	barrier.image = m_output.image;
	barrier.oldLayout = vk::ImageLayout::eUndefined;
	barrier.newLayout = vk::ImageLayout::eGeneral;
	barrier.srcStage = vk::PipelineStageFlagBits2::eFragmentShader;
	barrier.dstStage = vk::PipelineStageFlagBits2::eComputeShader;
	barrier.dstAccess = vk::AccessFlagBits2::eShaderStorageWrite;
	cmdImageBarrier(cmd, barrier);

	const std::array<vk::DescriptorSet, 2> sets = {table->set(), passSet};
	cmd.bindPipeline(vk::PipelineBindPoint::eCompute, pipeline);
	cmd.bindDescriptorSets(vk::PipelineBindPoint::eCompute, m_pipelineLayout.get(), VulkanBindlessTable::SET_INDEX,
		sets, nullptr);
	static_assert(OUTPUT_WIDTH % WORKGROUP_SIZE == 0 && OUTPUT_HEIGHT % WORKGROUP_SIZE == 0);
	cmd.dispatch(OUTPUT_WIDTH / WORKGROUP_SIZE, OUTPUT_HEIGHT / WORKGROUP_SIZE, 1);

	barrier.oldLayout = vk::ImageLayout::eGeneral;
	barrier.newLayout = vk::ImageLayout::eShaderReadOnlyOptimal;
	barrier.srcStage = vk::PipelineStageFlagBits2::eComputeShader;
	barrier.srcAccess = vk::AccessFlagBits2::eShaderStorageWrite;
	barrier.dstStage = vk::PipelineStageFlagBits2::eFragmentShader;
	barrier.dstAccess = vk::AccessFlagBits2::eShaderSampledRead;
	cmdImageBarrier(cmd, barrier);

	m_outputValid = true;
}

} // namespace graphics::vulkan
