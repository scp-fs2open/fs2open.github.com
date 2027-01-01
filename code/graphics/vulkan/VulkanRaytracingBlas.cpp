// BLAS cache: one bottom-level acceleration structure per unique (polymodel id,
// submodel index, visible texture maps) key, built from the submodel's own rasterization
// geometry buffers and kept for the model's lifetime (see VulkanRaytracing.h's
// class comment). Split out from VulkanRaytracing.cpp since this is the only
// part of the raytracing manager that reaches into model/model.h and the
// per-model load/unload lifecycle, a distinctly different dependency set from
// the per-frame TLAS/scene-gather code in VulkanRaytracingTlas.cpp.

#include "VulkanRaytracing.h"

#include "VulkanBarrier.h"

#include "model/model.h"
#include "model/modelrender.h"

namespace graphics::vulkan {

// Scratch memory for one batch of BLAS builds. A larger value lets more builds run at the same time.
static constexpr vk::DeviceSize MAX_BATCH_SCRATCH_SIZE = 32ull * 1024 * 1024;

bool VulkanRaytracingManager::getGeometryAddresses(const polymodel* pm, const vertex_buffer& buffer,
	GeometryAddresses& out) const
{
	if (!pm->vert_source.Vbuffer_handle.isValid() || !pm->vert_source.Ibuffer_handle.isValid()) {
		return false;
	}

	const vk::Buffer vbuffer = m_bufferManager->getVkBuffer(pm->vert_source.Vbuffer_handle);
	const vk::Buffer ibuffer = m_bufferManager->getVkBuffer(pm->vert_source.Ibuffer_handle);
	if (!vbuffer || !ibuffer) {
		return false;
	}

	// Same base-vertex arithmetic as the rasterized draw path (VulkanDraw.cpp
	// renderModel): a polymodel-level heap offset plus a submodel-local offset,
	// both in vertex units.
	const size_t baseVertex = pm->vert_source.Base_vertex_offset + buffer.vertex_num_offset;
	out.vertices = m_device.getBufferAddress(vk::BufferDeviceAddressInfo{vbuffer}) + baseVertex * buffer.stride;
	out.indices = m_device.getBufferAddress(vk::BufferDeviceAddressInfo{ibuffer}) + pm->vert_source.Index_offset;
	return true;
}

bool VulkanRaytracingManager::createBlas(BlasEntry& entry, const BlasKey& key)
{
	const int pm_id = key.pm_id;
	const int submodel_num = key.submodel_num;
	polymodel* pm = model_get(pm_id);
	Assertion(pm != nullptr, "VulkanRaytracingManager::createBlas got invalid pm_id %d!", pm_id);
	Assertion(submodel_num >= 0 && submodel_num < pm->n_models,
		"VulkanRaytracingManager::createBlas got out-of-range submodel_num %d for model '%s' (n_models=%d)!",
		submodel_num, pm->filename, pm->n_models);

	const bsp_info& sm = pm->submodel[submodel_num];
	const vertex_buffer& vb = sm.buffer;

	if (!(vb.flags & VB_FLAG_POSITION) || vb.tex_buf.empty()) {
		return false; // pure hierarchy node / no renderable geometry -- not an error
	}

	GeometryAddresses addresses;
	if (!getGeometryAddresses(pm, vb, addresses)) {
		nprintf(("vulkan", "VulkanRaytracingManager: model '%s' has no GPU geometry buffers yet\n", pm->filename));
		return false;
	}

	// Locate the POSITION3 attribute within this submodel's interleaved vertex layout.
	const vertex_format_data* posComponent = nullptr;
	for (size_t i = 0; i < vb.layout.get_num_vertex_components(); ++i) {
		const vertex_format_data* comp = vb.layout.get_vertex_component(i);
		if (comp->format_type == vertex_format_data::POSITION3) {
			posComponent = comp;
			break;
		}
	}
	if (posComponent == nullptr) {
		nprintf(("vulkan", "VulkanRaytracingManager: submodel %d of '%s' has no POSITION3 vertex component\n",
			submodel_num, pm->filename));
		return false;
	}

	const vk::DeviceAddress vertexBase = addresses.vertices + posComponent->offset;

	// One geometry entry per visible texture bucket. Each bucket has its own index range within the submodel.
	// addGeometryRecords() must use the same order.
	SCP_vector<vk::AccelerationStructureGeometryKHR> geometries;
	SCP_vector<uint32_t> maxPrimitiveCounts;
	SCP_vector<vk::AccelerationStructureBuildRangeInfoKHR> buildRanges;
	geometries.reserve(vb.tex_buf.size());
	maxPrimitiveCounts.reserve(vb.tex_buf.size());
	buildRanges.reserve(vb.tex_buf.size());

	for (const buffer_data& bucket : vb.tex_buf) {
		if (!isBucketVisible(bucket, key.texture_maps)) {
			continue;
		}

		// n_verts is actually an index count (see VulkanDraw.cpp renderModel).
		auto primitiveCount = static_cast<uint32_t>(bucket.n_verts / 3);
		bool largeIndex = (bucket.flags & VB_FLAG_LARGE_INDEX) != 0;

		vk::AccelerationStructureGeometryTrianglesDataKHR triangles;
		triangles.vertexFormat = vk::Format::eR32G32B32Sfloat; // POSITION3
		triangles.vertexData.deviceAddress = vertexBase;
		triangles.vertexStride = vb.stride;
		triangles.maxVertex = static_cast<uint32_t>(bucket.i_last);
		triangles.indexType = largeIndex ? vk::IndexType::eUint32 : vk::IndexType::eUint16;
		triangles.indexData.deviceAddress = addresses.indices + bucket.index_offset;

		vk::AccelerationStructureGeometryKHR geometry;
		geometry.geometryType = vk::GeometryTypeKHR::eTriangles;
		geometry.geometry = triangles;
		geometry.flags = vk::GeometryFlagBitsKHR::eOpaque;
		geometries.push_back(geometry);

		maxPrimitiveCounts.push_back(primitiveCount);

		vk::AccelerationStructureBuildRangeInfoKHR range;
		range.primitiveCount = primitiveCount;
		range.primitiveOffset = 0;
		range.firstVertex = 0;
		range.transformOffset = 0;
		buildRanges.push_back(range);
	}

	if (geometries.empty()) {
		return false;
	}

	vk::AccelerationStructureBuildGeometryInfoKHR buildInfo;
	buildInfo.type = vk::AccelerationStructureTypeKHR::eBottomLevel;
	buildInfo.flags = vk::BuildAccelerationStructureFlagBitsKHR::ePreferFastTrace;
	buildInfo.mode = vk::BuildAccelerationStructureModeKHR::eBuild;
	buildInfo.geometryCount = static_cast<uint32_t>(geometries.size());
	buildInfo.pGeometries = geometries.data();

	vk::AccelerationStructureBuildSizesInfoKHR sizeInfo = m_device.getAccelerationStructureBuildSizesKHR(
		vk::AccelerationStructureBuildTypeKHR::eDevice, buildInfo, maxPrimitiveCounts);

	vk::UniqueAccelerationStructureKHR accelStruct;
	vk::Buffer asBuffer;
	VulkanAllocation asAllocation;
	if (!createAccelerationStructure(vk::AccelerationStructureTypeKHR::eBottomLevel, sizeInfo.accelerationStructureSize,
			accelStruct, asBuffer, asAllocation)) {
		return false;
	}

	entry.address =
		m_device.getAccelerationStructureAddressKHR(vk::AccelerationStructureDeviceAddressInfoKHR{accelStruct.get()});
	entry.accelStruct = std::move(accelStruct);
	entry.buffer = asBuffer;
	entry.allocation = asAllocation;
	entry.vertexBufferGeneration = m_bufferManager->getBufferGeneration(pm->vert_source.Vbuffer_handle);
	entry.indexBufferGeneration = m_bufferManager->getBufferGeneration(pm->vert_source.Ibuffer_handle);

	m_pendingBuilds.push_back(
		{key, entry.accelStruct.get(), sizeInfo.buildScratchSize, std::move(geometries), std::move(buildRanges)});
	return true;
}

bool VulkanRaytracingManager::recordPendingBuilds(vk::CommandBuffer cmd, RawBuffer& scratch, uint64_t recordedFrame)
{
	if (m_pendingBuilds.empty()) {
		return true;
	}

	SCP_vector<uint64_t> scratchSizes;
	scratchSizes.reserve(m_pendingBuilds.size());
	for (const auto& build : m_pendingBuilds) {
		scratchSizes.push_back(build.scratchSize);
	}
	const BlasScratchPlan plan = planBlasScratch(scratchSizes, m_scratchAlignment, MAX_BATCH_SCRATCH_SIZE);

	// Over-allocate so the aligned address always fits within the buffer.
	if (!createRawBuffer(plan.size + m_scratchAlignment,
			vk::BufferUsageFlagBits::eStorageBuffer | vk::BufferUsageFlagBits::eShaderDeviceAddress,
			MemoryUsage::GpuOnly,
			scratch.buffer,
			scratch.allocation)) {
		for (const auto& build : m_pendingBuilds) {
			auto it = m_blasCache.find(build.key);
			destroyBlasEntry(it->second);
			m_blasCache.erase(it);
		}
		m_pendingBuilds.clear();
		return false;
	}
	const vk::DeviceAddress scratchBase =
		alignUp(m_device.getBufferAddress(vk::BufferDeviceAddressInfo{scratch.buffer}), m_scratchAlignment);

	SCP_vector<vk::AccelerationStructureBuildGeometryInfoKHR> buildInfos;
	SCP_vector<const vk::AccelerationStructureBuildRangeInfoKHR*> buildRanges;
	for (size_t batch = 0; batch < plan.batchStarts.size(); ++batch) {
		const size_t end = batch + 1 < plan.batchStarts.size() ? plan.batchStarts[batch + 1] : m_pendingBuilds.size();

		buildInfos.clear();
		buildRanges.clear();
		for (size_t i = plan.batchStarts[batch]; i < end; ++i) {
			const auto& build = m_pendingBuilds[i];
			vk::AccelerationStructureBuildGeometryInfoKHR info;
			info.type = vk::AccelerationStructureTypeKHR::eBottomLevel;
			info.flags = vk::BuildAccelerationStructureFlagBitsKHR::ePreferFastTrace;
			info.mode = vk::BuildAccelerationStructureModeKHR::eBuild;
			info.dstAccelerationStructure = build.accelStruct;
			info.geometryCount = static_cast<uint32_t>(build.geometries.size());
			info.pGeometries = build.geometries.data();
			info.scratchData.deviceAddress = scratchBase + plan.offsets[i];
			buildInfos.push_back(info);
			buildRanges.push_back(build.ranges.data());
		}
		cmd.buildAccelerationStructuresKHR(static_cast<uint32_t>(buildInfos.size()), buildInfos.data(), buildRanges.data());

		// The next batch uses the same scratch memory, and the TLAS build reads the results
		cmdMemoryBarrier(cmd,
			vk::PipelineStageFlagBits2::eAccelerationStructureBuildKHR,
			vk::AccessFlagBits2::eAccelerationStructureReadKHR | vk::AccessFlagBits2::eAccelerationStructureWriteKHR,
			vk::PipelineStageFlagBits2::eAccelerationStructureBuildKHR,
			vk::AccessFlagBits2::eAccelerationStructureReadKHR | vk::AccessFlagBits2::eAccelerationStructureWriteKHR);
	}

	for (const auto& build : m_pendingBuilds) {
		m_blasCache[build.key].recordedFrame = recordedFrame;
	}
	nprintf(("vulkan", "VulkanRaytracingManager: recorded " SIZE_T_ARG " BLAS builds in " SIZE_T_ARG " batches\n",
		m_pendingBuilds.size(), plan.batchStarts.size()));
	m_pendingBuilds.clear();
	return true;
}

const VulkanRaytracingManager::BlasEntry* VulkanRaytracingManager::getOrCreateBlasEntry(const BlasKey& key)
{
	const polymodel* pm = model_get(key.pm_id);
	auto it = m_blasCache.find(key);
	if (it != m_blasCache.end()) {
		uint64_t curVertGen = m_bufferManager->getBufferGeneration(pm->vert_source.Vbuffer_handle);
		uint64_t curIndexGen = m_bufferManager->getBufferGeneration(pm->vert_source.Ibuffer_handle);
		if (curVertGen == it->second.vertexBufferGeneration && curIndexGen == it->second.indexBufferGeneration) {
			return &it->second;
		}

		// Backing GPU heap was resized since this BLAS was built (stale device
		// address) -- destroy and fall through to rebuild.
		destroyBlasEntry(it->second);
		m_blasCache.erase(it);
		retireBuiltTlases();
	}

	BlasEntry entry;
	if (!createBlas(entry, key)) {
		return nullptr;
	}

	auto insertResult = m_blasCache.emplace(key, std::move(entry));
	return &insertResult.first->second;
}

void VulkanRaytracingManager::onModelLoaded(int pm_id)
{
	if (!m_enabled) {
		return;
	}

	polymodel* pm = model_get(pm_id);
	if (pm == nullptr) {
		return;
	}

	int root = pm->detail[0];
	if (root < 0 || root >= pm->n_models) {
		return;
	}

	// Walk the LOD0 submodel tree and warm the BLAS cache for every submodel
	// with renderable geometry. This is bounded to LOD0 (not every LOD/debris
	// variant) to keep load-time cost reasonable.
	const model_render_params default_params;
	SCP_vector<int> stack;
	stack.push_back(root);
	while (!stack.empty()) {
		int idx = stack.back();
		stack.pop_back();
		if (idx < 0 || idx >= pm->n_models) {
			continue;
		}

		const bsp_info& sm = pm->submodel[idx];
		if (const uint64_t texture_maps = rtVisibleTextureMaps(pm, sm.buffer, default_params)) {
			getOrCreateBlasEntry({pm_id, idx, texture_maps});
		}

		for (int child = sm.first_child; child >= 0; child = pm->submodel[child].next_sibling) {
			stack.push_back(child);
		}
	}

	if (m_pendingBuilds.empty()) {
		return;
	}

	// A model can load while a render pass is open, so the frame command buffer is not usable here
	RawBuffer scratch;
	const vk::CommandBuffer cmd = beginSingleTimeCommands();
	recordPendingBuilds(cmd, scratch, UINT64_MAX);
	endSingleTimeCommands(cmd);

	if (scratch.buffer) {
		m_device.destroyBuffer(scratch.buffer);
		m_memoryManager->freeAllocation(scratch.allocation);
	}
}

bool VulkanRaytracingManager::onModelUnloaded(int pm_id)
{
	if (!m_enabled) {
		return false;
	}

	bool retired = false;
	for (auto it = m_blasCache.begin(); it != m_blasCache.end();) {
		if (it->first.pm_id == pm_id) {
			destroyBlasEntry(it->second);
			it = m_blasCache.erase(it);
			retired = true;
		} else {
			++it;
		}
	}

	if (retired) {
		retireBuiltTlases();
	}
	return retired;
}

bool VulkanRaytracingManager::onFrameDiscarded()
{
	if (!m_enabled || !isTlasBuiltThisFrame()) {
		return false;
	}

	const uint64_t frameNumber = m_bufferManager->getCurrentFrameNumber();
	for (auto it = m_blasCache.begin(); it != m_blasCache.end();) {
		if (it->second.recordedFrame == frameNumber) {
			destroyBlasEntry(it->second);
			it = m_blasCache.erase(it);
		} else {
			++it;
		}
	}

	retireTlas(m_frameTlas[currentFrameIndex()]);
	m_lastTlasBuildFrame = UINT64_MAX;
	return true;
}

} // namespace graphics::vulkan
