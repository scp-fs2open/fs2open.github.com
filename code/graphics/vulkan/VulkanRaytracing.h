#pragma once

#include "VulkanMemory.h"
#include "VulkanBuffer.h"
#include "VulkanRaytracingScene.h"

#include "graphics/shadows.h"

#include <vulkan/vulkan.hpp>

// Forward declarations to avoid pulling model/model.h into every Vulkan
// translation unit that includes this header.
class polymodel;
struct polymodel_instance;
class transform_stack;
struct matrix;
struct vec3d;

namespace graphics::vulkan {

// Converts an FS2Open world orientation + position into Vulkan's row-major 3x4
// local-to-world VkTransformMatrixKHR used for AS instance placement. Exposed
// (defined in VulkanRaytracing.cpp) so it can be unit tested directly -- see
// test/src/graphics/vulkan/test_vulkan_raytracing.cpp.
vk::TransformMatrixKHR toVkTransform(const matrix& orient, const vec3d& pos);

/**
 * @brief Manages bottom-level acceleration structures (BLAS) for raytraced shadows.
 *
 * One BLAS is built per unique (polymodel id, submodel index, visible texture maps) key, from the
 * submodel's own rasterization geometry buffers (not the merged per-LOD detail
 * buffers, which have no BLAS equivalent since they rely on a shader-side transform
 * lookup to let independently-articulating submodels share one draw call).
 *
 * onModelLoaded() builds the BLASes of the highest detail level. buildTlas() adds the ones that are still
 * missing to the frame command buffer. A cached BLAS is checked against the current generation of its source
 * vertex/index buffers on every lookup (see VulkanBufferManager::getBufferGeneration)
 * and rebuilt if the backing GPU heap was resized since the BLAS was built.
 *
 * If hit data is wanted, buildTlas() also writes one RtGeometryRecord for each geometry of each instance.
 *
 * All work here is a no-op when raytraced shadows are not supported/enabled --
 * callers do not need to guard calls with a capability check themselves.
 */
class VulkanRaytracingManager {
public:
	VulkanRaytracingManager();
	~VulkanRaytracingManager();

	VulkanRaytracingManager(const VulkanRaytracingManager&) = delete;
	VulkanRaytracingManager& operator=(const VulkanRaytracingManager&) = delete;

	/**
	 * @brief Initialize the manager
	 * @param enabled Whether raytraced shadows were negotiated as supported
	 *        (VulkanRenderer::supportsRaytracedShadows()). If false, every other
	 *        method on this class becomes a no-op.
	 */
	bool init(vk::Device device,
		vk::PhysicalDevice physicalDevice,
		VulkanMemoryManager* memoryManager,
		VulkanBufferManager* bufferManager,
		vk::CommandPool commandPool,
		vk::Queue graphicsQueue,
		bool enabled);

	void shutdown();

	/**
	 * @brief Eagerly warm the BLAS cache for a model's LOD0 submodel tree.
	 *
	 * Called after a model finishes loading (its GPU vertex/index buffers are
	 * already uploaded at that point -- see model_interp_submit_buffers). No-op
	 * if raytraced shadows are disabled.
	 */
	void onModelLoaded(int pm_id);

	/**
	 * @brief Purge all cached BLASes for a model and free their GPU resources.
	 * Called from model_unload()/model_free_all() before the model is destroyed.
	 * @return true if any BLAS was retired (the shadow TLAS binding must then be refreshed)
	 */
	bool onModelUnloaded(int pm_id);

	/**
	 * @brief Rebuild the top-level acceleration structure for this frame from
	 * the current set of shadow-casting objects (ships/asteroids/debris/raw POFs/props).
	 *
	 * The object selection and the detail levels are the same as in the raster path. Only the
	 * frustum filter of shadows_render_all() is absent, because it is private to shadows.cpp.
	 * The build goes into the command buffer of the current frame, with a barrier for later
	 * shader reads. Thus the CPU does not wait for the GPU in the usual case.
	 * No-op if raytraced shadows are disabled.
	 *
	 * Known simplification vs. the rasterized shadow pass, affecting a small
	 * minority of models and not correctness-critical for occlusion: no model
	 * autocentering offset.
	 */
	void buildTlas();

	/**
	 * @brief Whether raytraced shadows were negotiated as supported AND this
	 * manager finished initializing successfully (including its fallback TLAS).
	 */
	bool isEnabled() const { return m_enabled; }

	/**
	 * @brief Whether buildTlas() already ran in the current frame. game_render_frame() can run
	 * more than once in a frame (for example, one time for each OpenXR eye), but one build in
	 * each frame is sufficient.
	 */
	bool isTlasBuiltThisFrame() const {
		return m_bufferManager != nullptr && m_lastTlasBuildFrame == m_bufferManager->getCurrentFrameNumber();
	}

	/**
	 * @brief Whether a feature of this frame needs the geometry records.
	 *
	 * The records need the material of each visible object, so ray-traced shadows alone do not request them.
	 */
	static bool isHitDataWanted();

	/**
	 * @brief Hashes of the objects and of the materials in the TLAS of the current frame. They need the hit data.
	 */
	uint32_t getInstanceHash() const;
	uint32_t getRecordHash() const;

	/**
	 * @brief The geometry records for the TLAS of the current frame.
	 * @return A null buffer if this frame has no TLAS with records
	 */
	vk::DescriptorBufferInfo getHitRecords() const;

	/**
	 * @brief Forget the acceleration structures that only the discarded frame would build.
	 * @return true if the shadow TLAS binding must be refreshed
	 */
	bool onFrameDiscarded();

	/**
	 * @brief A permanent, 0-instance TLAS built once at init(). Used as a
	 * valid (non-null) descriptor value in place of getTlasForShaderBinding()
	 * whenever no real TLAS has been built yet -- VK_NULL_HANDLE is not a legal
	 * acceleration-structure descriptor value without the nullDescriptor
	 * feature, which this renderer does not negotiate.
	 */
	vk::AccelerationStructureKHR getFallbackTlas() const { return m_fallbackTlas ? m_fallbackTlas.get() : vk::AccelerationStructureKHR{}; }

	/**
	 * @brief The TLAS to bind into the Global descriptor set this frame:
	 * the current frame slot's real TLAS if one has been built, otherwise the
	 * fallback. Uses the same frame slot buildTlas() just wrote/will write this
	 * frame (see currentFrameIndex()).
	 */
	vk::AccelerationStructureKHR getTlasForShaderBinding() const {
		const FrameTlasResources& frame = m_frameTlas[currentFrameIndex()];
		return frame.tlas ? frame.tlas.get() : getFallbackTlas();
	}

private:
	// One-time build of the 0-instance fallback TLAS (see getFallbackTlas()).
	// Called from init(); on failure, raytraced shadows are disabled for the
	// session (m_enabled is cleared) since the descriptor-writing path
	// requires a valid fallback whenever the Global set declares the binding.
	bool buildFallbackTlas();

	struct BlasEntry {
		vk::UniqueAccelerationStructureKHR accelStruct;
		vk::Buffer buffer = nullptr;
		VulkanAllocation allocation;
		vk::DeviceAddress address = 0;
		uint64_t vertexBufferGeneration = 0;
		uint64_t indexBufferGeneration = 0;
		uint64_t recordedFrame = UINT64_MAX; // the frame whose command buffer has the build
	};

	struct BlasKey {
		int pm_id;
		int submodel_num;
		uint64_t texture_maps; // the visible texture maps, see rtVisibleTextureMaps()

		bool operator==(const BlasKey& other) const
		{
			return pm_id == other.pm_id && submodel_num == other.submodel_num && texture_maps == other.texture_maps;
		}
	};
	struct BlasKeyHash {
		size_t operator()(const BlasKey& key) const;
	};

	// A BLAS that exists but has no build command yet. The list is empty between the public calls.
	struct PendingBlasBuild {
		BlasKey key;
		vk::AccelerationStructureKHR accelStruct;
		vk::DeviceSize scratchSize = 0;
		SCP_vector<vk::AccelerationStructureGeometryKHR> geometries;
		SCP_vector<vk::AccelerationStructureBuildRangeInfoKHR> ranges;
	};

	struct RawBuffer {
		vk::Buffer buffer;
		VulkanAllocation allocation;
	};

	// The device addresses of the first vertex and the first index of a submodel
	struct GeometryAddresses {
		vk::DeviceAddress vertices = 0;
		vk::DeviceAddress indices = 0;
	};

	// One object during the TLAS gather
	struct SceneObject;

	// Rounds a device address up to `alignment` (used for scratch-buffer offsets,
	// which must satisfy minAccelerationStructureScratchOffsetAlignment). A
	// private static method (not an anonymous-namespace free function) since it's
	// called from both VulkanRaytracing.cpp and VulkanRaytracingTlas.cpp.
	static vk::DeviceAddress alignUp(vk::DeviceAddress value, uint32_t alignment);

	// Returns false if the submodel has no geometry on the GPU
	bool getGeometryAddresses(const polymodel* pm, const vertex_buffer& buffer, GeometryAddresses& out) const;

	// Creates the BLAS and adds its build to m_pendingBuilds. The caller must call recordPendingBuilds().
	// Returns false (leaving `entry` untouched) if the submodel has no renderable geometry.
	bool createBlas(BlasEntry& entry, const BlasKey& key);

	// Cache lookup. Creates the BLAS if necessary, see createBlas(). Returns nullptr if the submodel has no
	// renderable geometry.
	const BlasEntry* getOrCreateBlasEntry(const BlasKey& key);

	// Records all pending builds and a barrier for later TLAS builds. The command buffer must be outside a render
	// pass. The caller must free `scratch` after the GPU finishes. On failure, the new BLASes are removed again.
	bool recordPendingBuilds(vk::CommandBuffer cmd, RawBuffer& scratch, uint64_t recordedFrame);

	void destroyBlasEntry(BlasEntry& entry);
	void retireBuiltTlases();
	struct FrameTlasResources;
	static void retireTlas(FrameTlasResources& frame);

	bool createRawBuffer(vk::DeviceSize size,
		vk::BufferUsageFlags usage,
		MemoryUsage memUsage,
		vk::Buffer& outBuffer,
		VulkanAllocation& outAllocation);

	vk::CommandBuffer beginSingleTimeCommands();
	void endSingleTimeCommands(vk::CommandBuffer commandBuffer);

	// Creates an acceleration structure with its own buffer. On failure, the outputs hold nothing to clean up.
	bool createAccelerationStructure(vk::AccelerationStructureTypeKHR type,
		vk::DeviceSize size,
		vk::UniqueAccelerationStructureKHR& outAS,
		vk::Buffer& outBuffer,
		VulkanAllocation& outAllocation);

	// Used by buildFallbackTlas(): allocates a fresh backing buffer
	// and scratch buffer sized from `sizeInfo`, creates the AS object, records the
	// build via a synchronous one-shot command buffer, and frees the scratch
	// buffer afterward. `buildInfo` must already have geometryCount/pGeometries/
	// flags/mode set; dstAccelerationStructure/scratchData are filled in here.
	// On failure, there is nothing to clean up on the caller's side.
	bool buildAccelerationStructureOneShot(vk::AccelerationStructureTypeKHR type,
		vk::AccelerationStructureBuildGeometryInfoKHR buildInfo,
		const vk::AccelerationStructureBuildSizesInfoKHR& sizeInfo,
		const vk::AccelerationStructureBuildRangeInfoKHR* const* pBuildRanges,
		vk::UniqueAccelerationStructureKHR& outAS,
		vk::Buffer& outBuffer,
		VulkanAllocation& outAllocation);

	// ---- TLAS (per-frame) ----

	// Adds one TLAS instance for the visible geometry of a submodel, and its records if hit data is wanted
	void addInstance(SceneObject& object, int submodel_num, const matrix& orient, const vec3d& pos);
	void addGeometryRecords(SceneObject& object, const vertex_buffer& buffer, uint64_t texture_maps);

	void gatherShadowCasterInstances();
	// Adds Viewer_obj's cockpit polymodel, which -- unlike ships/asteroids/debris -- has no
	// backing `object` for gatherShadowCasterInstances() to discover. Uses the same gate as
	// the rasterized cockpit shadow pass (shadows_cockpit_casts_shadow()).
	void gatherCockpitShadowCasterInstance();

	// Adds all submodels of the detail level. The root position is relative to Shadow_rt_tlas_origin.
	void addObjectInstances(SceneObject& object, const matrix& orient, const vec3d& rel_pos);
	void walkSubmodelTree(SceneObject& object, transform_stack& stack, int submodel_num);
	void addSingleSubmodelInstance(SceneObject& object, int submodel_num, const matrix& orient, const vec3d& pos);

	// One full set of grow-only TLAS resources per frame-in-flight slot, indexed
	// by currentFrameIndex() -- NOT a single shared instance. buildTlas()
	// rebuilds these in place every frame, and with MAX_FRAMES_IN_FLIGHT frames
	// able to be in flight simultaneously, a single shared instance would let one
	// frame's rebuild race a still-in-flight previous frame's shader reads of the
	// old TLAS/instance data (a torn/inconsistent acceleration structure, not
	// just stale-but-consistent data -- undefined per the Vulkan spec). Mirrors
	// the per-slot pattern already used for VulkanBufferManager::m_frameAllocs
	// and VulkanDescriptorManager::m_framePools, which rely on the same
	// per-frame-slot fence wait (see VulkanRenderFrame::waitForFinish(), called
	// from acquireNextSwapChainImage() before this slot is reused) to guarantee
	// a slot's previous occupant has finished on the GPU before it's rewritten.
	struct FrameTlasResources {
		vk::Buffer instanceBuffer;
		VulkanAllocation instanceAllocation;
		void* instanceMapped = nullptr;
		vk::DeviceSize instanceCapacity = 0;

		vk::UniqueAccelerationStructureKHR tlas;
		vk::Buffer tlasBuffer;
		VulkanAllocation tlasAllocation;
		vk::DeviceSize tlasCapacity = 0;

		vk::Buffer tlasScratchBuffer;
		VulkanAllocation tlasScratchAllocation;
		vk::DeviceSize tlasScratchCapacity = 0;

		vk::Buffer recordBuffer;
		VulkanAllocation recordAllocation;
		vk::DeviceSize recordCapacity = 0;
		vk::DeviceSize recordBytes = 0; // zero if the TLAS of this slot has no records
	};

	// Grow-only: (re)allocates the buffer if `requiredBytes` exceeds current
	// capacity. Returns false on allocation failure. A regrow stalls the
	// queue (safe but rare -- only happens while capacity ramps up to a
	// mission's peak instance/AS-size high-water mark).
	bool ensureInstanceCapacity(FrameTlasResources& frame, vk::DeviceSize requiredBytes);
	// Does the work of buildTlas(). Returns false if this slot has no TLAS for the current scene.
	bool recordTlasBuild(FrameTlasResources& frame);
	bool writeRecords(FrameTlasResources& frame);
	bool ensureTlasCapacity(FrameTlasResources& frame, vk::DeviceSize requiredBytes);
	bool ensureScratchCapacity(FrameTlasResources& frame, vk::DeviceSize requiredBytes);

	// Which of the MAX_FRAMES_IN_FLIGHT slots in m_frameTlas the current frame
	// should use -- shares VulkanBufferManager's frame counter so this manager
	// doesn't need its own frame-advance plumbing. Falls back to slot 0 if
	// queried before init() (m_bufferManager not yet set); real usage is always
	// gated behind m_enabled/m_initialized so this only matters defensively.
	uint32_t currentFrameIndex() const { return m_bufferManager != nullptr ? m_bufferManager->getCurrentFrame() : 0; }

	// Monotonic frame number of the last buildTlas() that ran. buildTlas() uses it to build
	// only one time in each frame. See isTlasBuiltThisFrame().
	uint64_t m_lastTlasBuildFrame = UINT64_MAX;

	vk::Device m_device;
	vk::PhysicalDevice m_physicalDevice;
	VulkanMemoryManager* m_memoryManager = nullptr;
	VulkanBufferManager* m_bufferManager = nullptr;
	vk::CommandPool m_commandPool;
	vk::Queue m_graphicsQueue;

	uint32_t m_scratchAlignment = 1;

	bool m_enabled = false;
	bool m_initialized = false;

	SCP_unordered_map<BlasKey, BlasEntry, BlasKeyHash> m_blasCache;
	SCP_vector<PendingBlasBuild> m_pendingBuilds;

	// The scene of the current buildTlas() call
	SCP_vector<vk::AccelerationStructureInstanceKHR> m_instances;
	SCP_vector<RtGeometryRecord> m_records;
	bool m_gatherHitData = false;

	std::array<FrameTlasResources, MAX_FRAMES_IN_FLIGHT> m_frameTlas;

	// Permanent, 0-instance fallback TLAS (see getFallbackTlas()).
	vk::UniqueAccelerationStructureKHR m_fallbackTlas;
	vk::Buffer m_fallbackTlasBuffer = nullptr;
	VulkanAllocation m_fallbackTlasAllocation;
};

// Global raytracing manager instance (set during renderer init)
VulkanRaytracingManager* getRaytracingManager();
void setRaytracingManager(VulkanRaytracingManager* manager);

} // namespace graphics::vulkan
