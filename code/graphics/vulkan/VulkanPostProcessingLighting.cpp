#include "VulkanPostProcessing.h"

#include <array>

#include "gr_vulkan.h"
#include "VulkanRenderer.h"
#include "VulkanBuffer.h"
#include "VulkanTexture.h"
#include "VulkanPipeline.h"
#include "VulkanDescriptorManager.h"
#include "VulkanRaytracing.h"
#include "graphics/openxr.h"
#include "graphics/util/uniform_structs.h"
#include "graphics/util/primitives.h"
#include "graphics/grinternal.h"
#include "graphics/light.h"
#include "graphics/matrix.h"
#include "graphics/shadows.h"
#include "graphics/cortao_params.h"
#include "graphics/ssao.h"
#include "graphics/2d.h"
#include "bmpman/bmpman.h"
#include "lighting/lighting_profiles.h"
#include "lighting/lighting.h"
#include "math/vecmat.h"
#include "mod_table/mod_table.h"
#include "render/3d.h"
#include "tracing/tracing.h"
#include "nebula/neb.h"
#include "mission/missionparse.h"

extern float Sun_spot;
extern int Game_subspace_effect;
extern SCP_vector<light> Lights;
extern int Num_lights;


namespace graphics::vulkan {


// ===== Light Accumulation (Deferred Lighting) =====

void VulkanDeferredLighting::init(PostProcessContext& ctx, const RenderTarget& sceneColor,
                                  const VulkanDeferredGBuffer& gbuffer, const VulkanShadowMap& shadow)
{
	m_ctx = &ctx;
	m_sceneColor = &sceneColor;
	m_gbuffer = &gbuffer;
	m_shadow = &shadow;
}

bool VulkanDeferredLighting::initLightVolumes()
{
	if (m_lightVolumesInitialized) {
		return true;
	}

	// Generate sphere mesh (16 rings x 16 segments)
	{
		auto mesh = graphics::util::generate_sphere_mesh(16, 16);
		m_sphereMesh.vertexCount = mesh.vertex_count;
		m_sphereMesh.indexCount = mesh.index_count;

		// Create VBO
		vk::BufferCreateInfo vboInfo;
		vboInfo.size = mesh.vertices.size() * sizeof(float);
		vboInfo.usage = vk::BufferUsageFlagBits::eVertexBuffer;
		vboInfo.sharingMode = vk::SharingMode::eExclusive;

		try {
			m_sphereMesh.vbo = m_ctx->device.createBuffer(vboInfo);
		} catch (const vk::SystemError& e) {
			nprintf(("vulkan", "VulkanPostProcessor: Failed to create sphere VBO: %s\n", e.what()));
			return false;
		}

		if (!m_ctx->memoryManager->allocateBufferMemory(
				m_sphereMesh.vbo, MemoryUsage::CpuToGpu, m_sphereMesh.vboAlloc, MemoryPurpose::Geometry)) {
			m_ctx->device.destroyBuffer(m_sphereMesh.vbo);
			m_sphereMesh.vbo = nullptr;
			return false;
		}

		auto* mapped = m_ctx->memoryManager->mapMemory(m_sphereMesh.vboAlloc);
		if (mapped) {
			memcpy(mapped, mesh.vertices.data(), mesh.vertices.size() * sizeof(float));
			m_ctx->memoryManager->unmapMemory(m_sphereMesh.vboAlloc);
		}

		// Create IBO
		vk::BufferCreateInfo iboInfo;
		iboInfo.size = mesh.indices.size() * sizeof(ushort);
		iboInfo.usage = vk::BufferUsageFlagBits::eIndexBuffer;
		iboInfo.sharingMode = vk::SharingMode::eExclusive;

		try {
			m_sphereMesh.ibo = m_ctx->device.createBuffer(iboInfo);
		} catch (const vk::SystemError& e) {
			nprintf(("vulkan", "VulkanPostProcessor: Failed to create sphere IBO: %s\n", e.what()));
			return false;
		}

		if (!m_ctx->memoryManager->allocateBufferMemory(
				m_sphereMesh.ibo, MemoryUsage::CpuToGpu, m_sphereMesh.iboAlloc, MemoryPurpose::Geometry)) {
			m_ctx->device.destroyBuffer(m_sphereMesh.ibo);
			m_sphereMesh.ibo = nullptr;
			return false;
		}

		mapped = m_ctx->memoryManager->mapMemory(m_sphereMesh.iboAlloc);
		if (mapped) {
			memcpy(mapped, mesh.indices.data(), mesh.indices.size() * sizeof(ushort));
			m_ctx->memoryManager->unmapMemory(m_sphereMesh.iboAlloc);
		}
	}

	// Generate cylinder mesh (16 segments)
	{
		auto mesh = graphics::util::generate_cylinder_mesh(16);
		m_cylinderMesh.vertexCount = mesh.vertex_count;
		m_cylinderMesh.indexCount = mesh.index_count;

		vk::BufferCreateInfo vboInfo;
		vboInfo.size = mesh.vertices.size() * sizeof(float);
		vboInfo.usage = vk::BufferUsageFlagBits::eVertexBuffer;
		vboInfo.sharingMode = vk::SharingMode::eExclusive;

		try {
			m_cylinderMesh.vbo = m_ctx->device.createBuffer(vboInfo);
		} catch (const vk::SystemError& e) {
			nprintf(("vulkan", "VulkanPostProcessor: Failed to create cylinder VBO: %s\n", e.what()));
			return false;
		}

		if (!m_ctx->memoryManager->allocateBufferMemory(
				m_cylinderMesh.vbo, MemoryUsage::CpuToGpu, m_cylinderMesh.vboAlloc, MemoryPurpose::Geometry)) {
			m_ctx->device.destroyBuffer(m_cylinderMesh.vbo);
			m_cylinderMesh.vbo = nullptr;
			return false;
		}

		auto* mapped = m_ctx->memoryManager->mapMemory(m_cylinderMesh.vboAlloc);
		if (mapped) {
			memcpy(mapped, mesh.vertices.data(), mesh.vertices.size() * sizeof(float));
			m_ctx->memoryManager->unmapMemory(m_cylinderMesh.vboAlloc);
		}

		vk::BufferCreateInfo iboInfo;
		iboInfo.size = mesh.indices.size() * sizeof(ushort);
		iboInfo.usage = vk::BufferUsageFlagBits::eIndexBuffer;
		iboInfo.sharingMode = vk::SharingMode::eExclusive;

		try {
			m_cylinderMesh.ibo = m_ctx->device.createBuffer(iboInfo);
		} catch (const vk::SystemError& e) {
			nprintf(("vulkan", "VulkanPostProcessor: Failed to create cylinder IBO: %s\n", e.what()));
			return false;
		}

		if (!m_ctx->memoryManager->allocateBufferMemory(
				m_cylinderMesh.ibo, MemoryUsage::CpuToGpu, m_cylinderMesh.iboAlloc, MemoryPurpose::Geometry)) {
			m_ctx->device.destroyBuffer(m_cylinderMesh.ibo);
			m_cylinderMesh.ibo = nullptr;
			return false;
		}

		mapped = m_ctx->memoryManager->mapMemory(m_cylinderMesh.iboAlloc);
		if (mapped) {
			memcpy(mapped, mesh.indices.data(), mesh.indices.size() * sizeof(ushort));
			m_ctx->memoryManager->unmapMemory(m_cylinderMesh.iboAlloc);
		}
	}

	// Create deferred UBO for light data (host-visible). One full-size region per
	// (frame-in-flight, lighting mode); see DEFERRED_UBO_REGIONS.
	{
		vk::BufferCreateInfo bufInfo;
		bufInfo.size = static_cast<vk::DeviceSize>(DEFERRED_UBO_REGIONS) * (openxr_requested() ? 2 : 1) * DEFERRED_UBO_SIZE;
		bufInfo.usage = vk::BufferUsageFlagBits::eUniformBuffer;
		bufInfo.sharingMode = vk::SharingMode::eExclusive;

		try {
			m_deferredUBO = m_ctx->device.createBuffer(bufInfo);
		} catch (const vk::SystemError& e) {
			nprintf(("vulkan", "VulkanPostProcessor: Failed to create deferred UBO: %s\n", e.what()));
			return false;
		}

		if (!m_ctx->memoryManager->allocateBufferMemory(m_deferredUBO, MemoryUsage::CpuToGpu, m_deferredUBOAlloc)) {
			m_ctx->device.destroyBuffer(m_deferredUBO);
			m_deferredUBO = nullptr;
			return false;
		}
	}

	m_lightVolumesInitialized = true;
	nprintf(("vulkan", "VulkanPostProcessor: Light volumes initialized (sphere: %u verts/%u idx, cylinder: %u verts/%u idx)\n",
		m_sphereMesh.vertexCount, m_sphereMesh.indexCount,
		m_cylinderMesh.vertexCount, m_cylinderMesh.indexCount));
	return true;
}

void VulkanDeferredLighting::shutdown()
{
	if (!m_ctx || !m_ctx->device) {
		return;
	}

	auto destroyMesh = [&](LightVolumeMesh& mesh) {
		if (mesh.vbo) { m_ctx->device.destroyBuffer(mesh.vbo); mesh.vbo = nullptr; }
		if (mesh.vboAlloc.isValid()) { m_ctx->memoryManager->freeAllocation(mesh.vboAlloc); }
		if (mesh.ibo) { m_ctx->device.destroyBuffer(mesh.ibo); mesh.ibo = nullptr; }
		if (mesh.iboAlloc.isValid()) { m_ctx->memoryManager->freeAllocation(mesh.iboAlloc); }
		mesh.vertexCount = 0;
		mesh.indexCount = 0;
	};

	destroyMesh(m_sphereMesh);
	destroyMesh(m_cylinderMesh);

	if (m_deferredUBO) {
		m_ctx->device.destroyBuffer(m_deferredUBO);
		m_deferredUBO = nullptr;
	}
	if (m_deferredUBOAlloc.isValid()) {
		m_ctx->memoryManager->freeAllocation(m_deferredUBOAlloc);
	}

	if (m_lightAccumFramebuffer) {
		m_ctx->device.destroyFramebuffer(m_lightAccumFramebuffer);
		m_lightAccumFramebuffer = nullptr;
	}
	if (m_lightAccumRenderPass) {
		m_ctx->device.destroyRenderPass(m_lightAccumRenderPass);
		m_lightAccumRenderPass = nullptr;
	}

	m_lightVolumesInitialized = false;
}

bool VulkanDeferredLighting::initLightAccumPass()
{
	// Light accumulation render pass: single RGBA16F color attachment
	// loadOp=eLoad (preserves emissive copy), storeOp=eStore
	// initialLayout=eColorAttachmentOptimal, finalLayout=eShaderReadOnlyOptimal
	{
		vk::AttachmentDescription att;
		att.format = HDR_COLOR_FORMAT;
		att.samples = vk::SampleCountFlagBits::e1;
		att.loadOp = vk::AttachmentLoadOp::eLoad;
		att.storeOp = vk::AttachmentStoreOp::eStore;
		att.stencilLoadOp = vk::AttachmentLoadOp::eDontCare;
		att.stencilStoreOp = vk::AttachmentStoreOp::eDontCare;
		att.initialLayout = vk::ImageLayout::eColorAttachmentOptimal;
		att.finalLayout = vk::ImageLayout::eShaderReadOnlyOptimal;

		vk::AttachmentReference colorRef;
		colorRef.attachment = 0;
		colorRef.layout = vk::ImageLayout::eColorAttachmentOptimal;

		vk::SubpassDescription subpass;
		subpass.pipelineBindPoint = vk::PipelineBindPoint::eGraphics;
		subpass.colorAttachmentCount = 1;
		subpass.pColorAttachments = &colorRef;

		vk::SubpassDependency dep;
		dep.srcSubpass = VK_SUBPASS_EXTERNAL;
		dep.dstSubpass = 0;
		dep.srcStageMask = vk::PipelineStageFlagBits::eTransfer
		                  | vk::PipelineStageFlagBits::eColorAttachmentOutput;
		dep.dstStageMask = vk::PipelineStageFlagBits::eColorAttachmentOutput
		                  | vk::PipelineStageFlagBits::eFragmentShader;
		dep.srcAccessMask = vk::AccessFlagBits::eTransferWrite
		                  | vk::AccessFlagBits::eColorAttachmentWrite;
		dep.dstAccessMask = vk::AccessFlagBits::eColorAttachmentRead
		                  | vk::AccessFlagBits::eColorAttachmentWrite
		                  | vk::AccessFlagBits::eShaderRead;

		vk::RenderPassCreateInfo rpInfo;
		rpInfo.attachmentCount = 1;
		rpInfo.pAttachments = &att;
		rpInfo.subpassCount = 1;
		rpInfo.pSubpasses = &subpass;
		rpInfo.dependencyCount = 1;
		rpInfo.pDependencies = &dep;

		try {
			m_lightAccumRenderPass = m_ctx->device.createRenderPass(rpInfo);
		} catch (const vk::SystemError& e) {
			nprintf(("vulkan", "VulkanPostProcessor: Failed to create light accum render pass: %s\n", e.what()));
			return false;
		}
	}

	// Framebuffer using composite image as sole color attachment
	return createLightAccumFramebuffer();
}

bool VulkanDeferredLighting::createLightAccumFramebuffer()
{
	std::array<vk::ImageView, 1> attachments = { m_gbuffer->compositeView() };

	vk::FramebufferCreateInfo fbInfo;
	fbInfo.renderPass = m_lightAccumRenderPass;
	fbInfo.attachmentCount = static_cast<uint32_t>(attachments.size());
	fbInfo.pAttachments = attachments.data();
	fbInfo.width = m_ctx->sceneExtent.width;
	fbInfo.height = m_ctx->sceneExtent.height;
	fbInfo.layers = 1;

	try {
		m_lightAccumFramebuffer = m_ctx->device.createFramebuffer(fbInfo);
	} catch (const vk::SystemError& e) {
		nprintf(("vulkan", "VulkanPostProcessor: Failed to create light accum framebuffer: %s\n", e.what()));
		return false;
	}
	return true;
}

bool VulkanDeferredLighting::onResize()
{
	if (!m_lightVolumesInitialized) {
		// Lazy resources don't exist yet; first render picks up the new views.
		return true;
	}

	// Only the framebuffer is extent/view-dependent: it attaches the G-buffer
	// composite view, which the G-buffer resize just recreated. Meshes, the
	// deferred UBO, and the render pass are unaffected.
	if (m_lightAccumFramebuffer) {
		m_ctx->device.destroyFramebuffer(m_lightAccumFramebuffer);
		m_lightAccumFramebuffer = nullptr;
	}

	// If the G-buffer got disabled by a failed resize there is no composite
	// view to attach anymore; disable deferred lighting too.
	if (!m_gbuffer->isInitialized()) {
		return false;
	}

	return createLightAccumFramebuffer();
}

namespace {

// Writes the values that deferred-f.sdr uses for one light
void packLight(const DeferredLight& l, graphics::deferred_light_data& data, graphics::matrix_uniforms& matrices)
{
	const light& source = l.source;
	memset(&data, 0, sizeof(data));
	memset(&matrices, 0, sizeof(matrices));

	data.lightType = static_cast<int>(source.type);
	data.diffuseLightColor = l.color;
	data.sourceRadius = l.sourceRadius;
	data.enable_shadows = l.shadow ? 1 : 0;

	if (source.type == Light_Type::Directional) {
		vec3d light_dir;
		vm_vec_copy_scale(&light_dir, &source.vec, -1.0f);
		vm_vec_transform(&data.lightDir, &light_dir, &gr_view_matrix, false);
	}
	if (source.type == Light_Type::Directional || source.type == Light_Type::Ambient) {
		matrices.modelViewMatrix = gr_env_texture_matrix;
		return;
	}

	data.lightRadius = l.radius;
	data.scale = vm_vec_new(l.radius * 1.05f, l.radius * 1.05f, l.radius * 1.05f);
	if (source.type == Light_Type::Tube) {
		data.scale.xyz.z = vm_vec_dist(&source.vec, &source.vec2) + l.radius * 2.0f;

		vec3d dir, position;
		matrix orient;
		vm_vec_normalized_dir(&dir, &source.vec, &source.vec2);
		vm_vector_2_matrix_norm(&orient, &dir, nullptr, nullptr);
		vm_vec_scale_sub(&position, &source.vec2, &dir, source.radb);
		g3_start_instance_matrix(&position, &orient, true);
	} else {
		if (source.type == Light_Type::Cone) {
			data.dualCone = (source.flags & LF_DUAL_CONE) ? 1 : 0;
			data.coneAngle = source.cone_angle;
			data.coneInnerAngle = source.cone_inner_angle;
			vm_vec_transform(&data.coneDir, &source.vec2, &gr_view_matrix, false);
		}
		g3_start_instance_matrix(&source.vec, &vmd_identity_matrix, true);
	}
	matrices.modelViewMatrix = gr_model_view_matrix;
	matrices.projMatrix = gr_projection_matrix;
	g3_done_instance(true);
}

} // namespace

bool VulkanDeferredLighting::packLights(const SCP_vector<DeferredLight>& lights, UniformLayout& layout)
{
	auto* uboMapped = static_cast<uint8_t*>(m_ctx->memoryManager->mapMemory(m_deferredUBOAlloc));
	if (!uboMapped) {
		return false;
	}

	const uint32_t uboAlign = getRendererInstance()->getMinUniformBufferOffsetAlignment();
	const auto alignUp = [uboAlign](size_t v) {
		return (static_cast<uint32_t>(v) + uboAlign - 1) & ~(uboAlign - 1);
	};

	// Layout within this pass's region:
	// [0]: deferred_global_data (header)
	// [aligned offset 1..N]: deferred_light_data per light
	// [aligned offset N+1..2N]: matrix_uniforms per light
	const uint32_t globalDataSize = alignUp(sizeof(graphics::deferred_global_data));
	layout.lightSize = alignUp(sizeof(graphics::deferred_light_data));
	layout.matrixSize = alignUp(sizeof(graphics::matrix_uniforms));

	const uint32_t maxLights = (DEFERRED_UBO_SIZE - globalDataSize) / (layout.lightSize + layout.matrixSize);
	layout.lightCount = std::min(static_cast<uint32_t>(lights.size()), maxLights);
	if (layout.lightCount < lights.size()) {
		// Fire a release-visible warning once so a user who hits this knows to
		// report it and we know to bump DEFERRED_MAX_LIGHTS / DEFERRED_UBO_SIZE.
		// Subsequent overflows this session only log quietly to avoid spam.
		static bool warned_deferred_ubo_overflow = false;
		if (!warned_deferred_ubo_overflow) {
			warned_deferred_ubo_overflow = true;
			ReleaseWarning(LOCATION,
				"Deferred lighting UBO overflow: the frame has %d lights but the buffer has space for only %u. "
				"Some lights will not be rendered. Please report this so "
				"the deferred light budget (DEFERRED_MAX_LIGHTS) can be increased.",
				static_cast<int>(lights.size()), maxLights);
		} else {
			nprintf(("vulkan", "VulkanPostProcessor: Deferred UBO overflow (%d > %u), skipping lights\n",
				static_cast<int>(lights.size()), maxLights));
		}
	}

	// Nothing may pack over bytes another pass could still be reading. The scene and
	// cockpit passes share one command buffer, so the second would otherwise clobber
	// the first before either ran; and flip() waits only on the fence of the slot it
	// reuses, so frame N+1 packs while frame N's light draws may still be executing.
	const uint32_t regionIndex = (static_cast<uint32_t>(openxr_get_current_eye()) * DEFERRED_UBO_REGIONS)
	                           + (getDescriptorManager()->getCurrentFrame() * static_cast<uint32_t>(lighting_mode::MAX_LIGHTING_MODES))
	                           + static_cast<uint32_t>(Lighting_mode);
	layout.globalOffset = regionIndex * DEFERRED_UBO_SIZE;
	layout.lightOffset = layout.globalOffset + globalDataSize;
	layout.matrixOffset = layout.lightOffset + layout.lightCount * layout.lightSize;

	auto* header = reinterpret_cast<graphics::deferred_global_data*>(uboMapped + layout.globalOffset);
	memset(header, 0, sizeof(graphics::deferred_global_data));
	// Same as the OpenGL backend: deferred-f.sdr normalizes gl_FragCoord against these to
	// sample the G-buffer, so they must describe the G-buffer, not gr_screen. resize() keeps
	// sceneExtent equal to gr_screen today, which is why deriving it from the extent is a
	// no-op here -- but it states the actual requirement instead of relying on that.
	header->invScreenWidth = 1.0f / static_cast<float>(m_ctx->sceneExtent.width);
	header->invScreenHeight = 1.0f / static_cast<float>(m_ctx->sceneExtent.height);
	header->nearPlane = gr_near_plane;
	shadows_fill_deferred_global_data(*header);

	for (uint32_t i = 0; i < layout.lightCount; ++i) {
		packLight(lights[i],
			*reinterpret_cast<graphics::deferred_light_data*>(uboMapped + layout.lightOffset + i * layout.lightSize),
			*reinterpret_cast<graphics::matrix_uniforms*>(uboMapped + layout.matrixOffset + i * layout.matrixSize));
	}

	m_ctx->memoryManager->flushMemory(m_deferredUBOAlloc, layout.globalOffset,
		layout.matrixOffset + layout.lightCount * layout.matrixSize - layout.globalOffset);
	m_ctx->memoryManager->unmapMemory(m_deferredUBOAlloc);
	return true;
}

void VulkanDeferredLighting::render(vk::CommandBuffer cmd, vk::ImageView ssaoView, const DeferredLightList& list)
{
	TRACE_SCOPE(tracing::ApplyLights);

	if (!m_gbuffer->isInitialized()) {
		return;
	}

	// Lazy-init light volumes and accumulation pass on first use
	if (!m_lightVolumesInitialized) {
		if (!initLightVolumes() || !initLightAccumPass()) {
			return;
		}
	}

	auto* pipelineMgr = getPipelineManager();
	auto* descriptorMgr = getDescriptorManager();
	auto* bufferMgr = getBufferManager();
	auto* texMgr = getTextureManager();

	if (!pipelineMgr || !descriptorMgr || !bufferMgr || !texMgr) {
		return;
	}

	GR_DEBUG_SCOPE("Build buffer data");

	UniformLayout layout;
	if (!packLights(list.lights, layout)) {
		return;
	}

	const bool shadowsEnabled = m_shadow->isInitialized() && Shadow_quality != ShadowQuality::Disabled;
	if (shadowsEnabled) {
		shadow_cascade_params_bind_deferred();
	}

	// Determine if environment maps are available
	bool envMapAvailable = (ENVMAP > 0) && list.environment;
	tcache_slot_vulkan* envMapSlot = nullptr;
	tcache_slot_vulkan* irrMapSlot = nullptr;
	if (envMapAvailable) {
		texMgr->ensureCubemapUploaded(ENVMAP);
		envMapSlot = texMgr->getTextureSlot(ENVMAP);
		if (!envMapSlot || !envMapSlot->imageView || !envMapSlot->isCubemap) {
			envMapAvailable = false;
		}
	}
	if (envMapAvailable && IRRMAP > 0) {
		irrMapSlot = texMgr->getTextureSlot(IRRMAP);
		if (!irrMapSlot || !irrMapSlot->imageView || !irrMapSlot->isCubemap) {
			irrMapSlot = nullptr;  // Fall back to fallback cube for irrmap
		}
	}

	GR_DEBUG_SCOPE("Render light geometry");

	// Both fullscreen and volume lights use the same vertex layout (POSITION3).
	// For fullscreen lights the shader ignores vertex data and generates positions
	// from gl_VertexIndex, but Vulkan requires all declared vertex inputs to have
	// matching pipeline attributes and bound buffers.
	vertex_layout volLayout;
	volLayout.add_vertex_component(vertex_format_data::POSITION3, sizeof(float) * 3, 0);

	bool rtShadowsActive = shadows_use_raytracing() && shadowsEnabled;

	unsigned int lightShaderFlags = 0;
	if (rtShadowsActive) {
		lightShaderFlags |= SDR_FLAG_DEFERRED_RT_SHADOWS;
	}
	if (ssaoView) {
		// VulkanCortao::execute() gives the CORTAO passes the bent-normal flags from the same check.
		lightShaderFlags |= cortao_deferred_shader_flags(ssao_bent_normals_active(envMapAvailable));
	}
	if (envMapAvailable) {
		lightShaderFlags |= SDR_FLAG_ENV_MAP;
	}

	PipelineConfig lightConfig;
	lightConfig.shaderType = SDR_TYPE_DEFERRED_LIGHTING;
	lightConfig.shaderFlags = lightShaderFlags;
	lightConfig.vertexLayoutHash = volLayout.hash();
	lightConfig.primitiveType = PRIM_TYPE_TRIS;
	lightConfig.depthMode = ZBUFFER_TYPE_NONE;
	lightConfig.blendMode = ALPHA_BLEND_ADDITIVE;
	lightConfig.cullEnabled = false;
	lightConfig.depthWriteEnabled = false;
	lightConfig.renderPass = m_lightAccumRenderPass;

	vk::Pipeline lightPipeline = pipelineMgr->getPipeline(lightConfig, volLayout);
	if (!lightPipeline) {
		return;
	}

	// Draw only the faces of a light volume that point away from the camera. Without this, a light adds two times if the
	// camera is outside its volume. The camera transform is a mirror, so these are the front faces for Vulkan. Render
	// targets use a flipped projection, which reverses the winding.
	lightConfig.cullEnabled = true;
	lightConfig.frontFaceCW = gr_screen.rendering_to_texture != -1;
	// Clamp the depth, so that a volume also lights geometry if its far faces are behind the far plane.
	lightConfig.depthClampEnabled = getRendererInstance()->isDepthClampSupported();
	vk::Pipeline volumePipeline = pipelineMgr->getPipeline(lightConfig, volLayout);
	if (!volumePipeline) {
		return;
	}

	vk::PipelineLayout pipelineLayout = pipelineMgr->getPipelineLayout();

	// Begin light accumulation render pass
	{
		vk::RenderPassBeginInfo rpBegin;
		rpBegin.renderPass = m_lightAccumRenderPass;
		rpBegin.framebuffer = m_lightAccumFramebuffer;
		rpBegin.renderArea.offset = vk::Offset2D(0, 0);
		rpBegin.renderArea.extent = m_ctx->sceneExtent;

		cmd.beginRenderPass(rpBegin, vk::SubpassContents::eInline);
	}

	// Set viewport and scissor.
	// Negative-height viewport (Y-flip) to match the G-buffer render pass: the sphere/cylinder
	// light volumes are transformed with the same projMatrix/modelViewMatrix convention used
	// for regular scene geometry, which assumes this flip. Without it, point/tube light volumes
	// rasterize mirrored vertically relative to the G-buffer they're sampling, misaligning them
	// with the actual light position (full-frame directional/ambient lights are unaffected since
	// their fullscreen triangle covers every pixel regardless of orientation).
	vk::Viewport viewport;
	viewport.x = 0.0f;
	viewport.y = static_cast<float>(m_ctx->sceneExtent.height);
	viewport.width = static_cast<float>(m_ctx->sceneExtent.width);
	viewport.height = -static_cast<float>(m_ctx->sceneExtent.height);
	viewport.minDepth = 0.0f;
	viewport.maxDepth = 1.0f;
	cmd.setViewport(0, viewport);

	vk::Rect2D scissor;
	scissor.offset = vk::Offset2D(0, 0);
	scissor.extent = m_ctx->sceneExtent;
	cmd.setScissor(0, scissor);

	// Pre-build G-buffer texture array (shared across all light draws)
	const auto& fallbacks = descriptorMgr->getFallbacks();
	std::array<vk::DescriptorImageInfo, VulkanDescriptorManager::MAX_TEXTURE_BINDINGS> gbufTexArray;
	gbufTexArray.fill(fallbacks.texture2D);
	gbufTexArray[0] = {m_ctx->linearSampler, m_sceneColor->view, vk::ImageLayout::eShaderReadOnlyOptimal};
	gbufTexArray[1] = {m_ctx->linearSampler, m_gbuffer->normalView(), vk::ImageLayout::eShaderReadOnlyOptimal};
	gbufTexArray[2] = {m_ctx->linearSampler, m_gbuffer->positionView(), vk::ImageLayout::eShaderReadOnlyOptimal};
	gbufTexArray[3] = {m_ctx->linearSampler, m_gbuffer->specularView(), vk::ImageLayout::eShaderReadOnlyOptimal};
	if (ssaoView) {
		// SsaoBuffer in deferred-f.sdr. The shader reads it with texelFetch.
		gbufTexArray[4] = {m_ctx->linearSampler, ssaoView, vk::ImageLayout::eShaderReadOnlyOptimal};
	}

	// Pre-build shadow/env/irr image infos (shared across all light draws).
	// Shadow map is depth-only, sampled with a depth-compare sampler
	// (sampler2DArrayShadow) for hardware PCF.
	vk::DescriptorImageInfo shadowTexInfo;
	vk::DescriptorImageInfo shadowRawTexInfo;
	if (m_shadow->isInitialized() && m_shadow->depthView()) {
		shadowTexInfo = {m_shadow->compareSampler(), m_shadow->depthView(), vk::ImageLayout::eShaderReadOnlyOptimal};
		shadowRawTexInfo = {m_shadow->rawSampler(), m_shadow->depthView(), vk::ImageLayout::eShaderReadOnlyOptimal};
	}

	// Shadow cascade params (projection matrices/distances) are bound per-frame via
	// shadow_cascade_params_bind() -> gr_bind_uniform_buffer(), landing in the draw
	// manager's pending uniform binding table; pick it up the same way applyMaterial()
	// does for other pending UBOs.
	vk::DescriptorBufferInfo shadowCascadeParamsInfo;
	{
		auto* drawManager = getDrawManager();
		const auto& pending = drawManager->getPendingUniformBinding(static_cast<size_t>(uniform_block_type::ShadowCascadeParams));
		if (pending.valid) {
			// Resolved through getVkBufferForBinding() like applyMaterial's own pending UBOs: the
			// block lives in a streaming buffer, so a binding made in an earlier frame no longer
			// points at anything and has to fall back to the placeholder rather than assert.
			vk::Buffer buf = bufferMgr->getVkBufferForBinding(pending.bufferHandle);
			if (buf) {
				shadowCascadeParamsInfo = vk::DescriptorBufferInfo(buf, pending.offset, pending.size);
			}
		}
	}
	vk::DescriptorImageInfo envTexInfo;
	if (envMapAvailable && envMapSlot) {
		envTexInfo = fallbacks.textureCube;
		envTexInfo.imageView = envMapSlot->imageView;
	}
	vk::DescriptorImageInfo irrTexInfo;
	if (envMapAvailable && irrMapSlot) {
		irrTexInfo = fallbacks.textureCube;
		irrTexInfo.imageView = irrMapSlot->imageView;
	}

	// Helper lambda to allocate + write descriptor sets for a single light draw
	auto bindLightDescriptors = [&](uint32_t li) {
		DescriptorWriter writer;
		writer.reset(m_ctx->device, fallbacks);

		// Set 0: Global
		vk::DescriptorSet globalSet = descriptorMgr->allocateFrameSet(DescriptorSetIndex::Global);
		if (!globalSet) return false;
		writer.writeSet(DescriptorSetIndex::Global, globalSet);
		writer.setBuffer(GlobalBinding::Lights, {m_deferredUBO,
			layout.lightOffset + (li * layout.lightSize), sizeof(graphics::deferred_light_data)});
		writer.setBuffer(GlobalBinding::DeferredData, {m_deferredUBO,
			layout.globalOffset, sizeof(graphics::deferred_global_data)});
		writer.setImage(GlobalBinding::ShadowMap, shadowTexInfo);
		writer.setImage(GlobalBinding::EnvMap, envTexInfo);
		writer.setImage(GlobalBinding::IrradianceMap, irrTexInfo);
		writer.setBuffer(GlobalBinding::ShadowCascadeParams, shadowCascadeParamsInfo);
		writer.setImage(GlobalBinding::ShadowMapRaw, shadowRawTexInfo);

		// Set 1: Material
		vk::DescriptorSet materialSet = descriptorMgr->allocateFrameSet(DescriptorSetIndex::Material);
		if (!materialSet) return false;
		writer.writeSet(DescriptorSetIndex::Material, materialSet);
		writer.setImageArray(MaterialBinding::TextureArray, gbufTexArray);

		// Set 2: PerDraw
		vk::DescriptorSet perDrawSet = descriptorMgr->allocateFrameSet(DescriptorSetIndex::PerDraw);
		if (!perDrawSet) return false;
		writer.writeSet(DescriptorSetIndex::PerDraw, perDrawSet);
		writer.setBuffer(PerDrawBinding::Matrices, {m_deferredUBO,
			layout.matrixOffset + (li * layout.matrixSize), sizeof(graphics::matrix_uniforms)});
		writer.flush();

		const vk::DescriptorSet sets[] = {globalSet, materialSet, perDrawSet};
		writer.bindSets(cmd, pipelineLayout, DescriptorSetIndex::Global, sets);

		return true;
	};

	// The list has the full-frame lights (directional and ambient) first, then the spheres (point and cone), then the
	// cylinders (tube). So the pipeline and the mesh change at most two times.
	const LightVolumeMesh* boundMesh = nullptr;
	vk::Pipeline boundPipeline;
	for (uint32_t i = 0; i < layout.lightCount; ++i) {
		const Light_Type type = list.lights[i].source.type;
		const bool fullFrame = type == Light_Type::Directional || type == Light_Type::Ambient;
		GR_DEBUG_SCOPE(fullFrame ? "Deferred apply single dir light" : "Deferred apply light volume");

		const vk::Pipeline pipeline = fullFrame ? lightPipeline : volumePipeline;
		if (pipeline != boundPipeline) {
			cmd.bindPipeline(vk::PipelineBindPoint::eGraphics, pipeline);
			boundPipeline = pipeline;
		}
		// The shader ignores the vertex data of a full-frame light, but Vulkan needs a vertex buffer
		const LightVolumeMesh& mesh = type == Light_Type::Tube ? m_cylinderMesh : m_sphereMesh;
		if (&mesh != boundMesh) {
			cmd.bindVertexBuffers(0, mesh.vbo, vk::DeviceSize(0));
			cmd.bindIndexBuffer(mesh.ibo, 0, vk::IndexType::eUint16);
			boundMesh = &mesh;
		}

		if (!bindLightDescriptors(i)) {
			continue;
		}
		if (fullFrame) {
			cmd.draw(3, 1, 0, 0);
		} else {
			cmd.drawIndexed(mesh.indexCount, 1, 0, 0, 0);
		}
	}

	// End render pass (composite → eShaderReadOnlyOptimal)
	cmd.endRenderPass();
}

} // namespace graphics::vulkan
