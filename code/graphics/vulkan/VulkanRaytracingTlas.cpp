// Per-frame TLAS: gathers the current shadow-casting object set (ships,
// asteroids, debris, raw POFs/props) into one top-level acceleration
// structure each frame.
// Split out from VulkanRaytracing.cpp since this is the only part of the
// raytracing manager that reaches into Ships/Asteroids/Debris/Objects, a
// distinctly different dependency set from the BLAS cache in
// VulkanRaytracingBlas.cpp, and the part most likely to churn as shadow-caster
// selection evolves.

#include "VulkanRaytracing.h"
#include "VulkanBarrier.h"
#include "VulkanBindless.h"
#include "VulkanDeletionQueue.h"
#include "VulkanRtDebugPass.h"

#include "VulkanState.h"

#include "asteroid/asteroid.h"
#include "debris/debris.h"
#include "globalincs/systemvars.h"
#include "graphics/path_tracing.h"
#include "graphics/ray_tracing_editor.h"
#include "graphics/shadows.h"
#include "mod_table/mod_table.h"
#include "model/model.h"
#include "model/modelrender.h"
#include "object/object.h"
#include "parse/encrypt.h"
#include "prop/prop.h"
#include "render/3d.h"
#include "ship/ship.h"
#include "ship/ship_flags.h"

namespace graphics::vulkan {

// One object during the gather. All submodels of the object use the same render parameters.
struct VulkanRaytracingManager::SceneObject {
	const polymodel* pm = nullptr;
	const polymodel_instance* pmi = nullptr;
	model_render_params params;
	int detail_level = 0;
	uint8_t mask = TLAS_MASK_ALL;

	// Set only for objects with no valid Eye_position-relative distance to compare against (the cockpit, which
	// renders in its own cockpit-relative space -- see gatherCockpitShadowCasterInstance()).
	bool skipDetailBoxCheck = false;

	// The next fields are for the hit data only
	model_material material;
	int elapsed_time = 0;
	bool tooFar = false; // the raster path does not draw the object, but it still has a shadow

	int rootSubmodel() const { return pm->detail[detail_level]; }
};

// Mirrors model_draw_list::get_view_position() (modelrender.cpp): expresses the camera
// position in the local space of a submodel given that submodel's already-composed
// world orientation/position, which is exactly what model_render_check_detail_box()'s
// render-box/render-sphere distance checks are evaluated against.
//
// `rel_pos` is TLAS-relative (see Shadow_rt_tlas_origin, shadows.h), so the eye is
// converted to the same frame before subtracting.
static bool submodelPassesDetailBox(const polymodel* pm, int submodel_num, const matrix& world_orient, const vec3d& rel_pos,
	uint64_t model_flags)
{
	vec3d eye_to_submodel;
	vm_vec_sub(&eye_to_submodel, &Eye_position, &Shadow_rt_tlas_origin);
	vm_vec_sub2(&eye_to_submodel, &rel_pos);
	vec3d local_view_pos;
	vm_vec_rotate(&local_view_pos, &eye_to_submodel, &world_orient);

	return model_render_check_detail_box(&local_view_pos, pm, submodel_num, model_flags);
}

bool VulkanRaytracingManager::isHitDataWanted()
{
	return (isRtDebugModeValid() || path_tracing_active()) && getBindlessTable() != nullptr;
}

uint32_t VulkanRaytracingManager::getInstanceHash() const
{
	return hash_fnv1a(m_instances.data(), m_instances.size() * sizeof(m_instances[0]));
}

uint32_t VulkanRaytracingManager::getRecordHash() const
{
	return hash_fnv1a(m_records.data(), m_records.size() * sizeof(m_records[0]));
}

vk::DescriptorBufferInfo VulkanRaytracingManager::getHitRecords() const
{
	const FrameTlasResources& frame = m_frameTlas[currentFrameIndex()];
	if (!isTlasBuiltThisFrame() || !frame.tlas || frame.recordBytes == 0) {
		return {};
	}
	return {frame.recordBuffer, 0, frame.recordBytes};
}

static uint32_t packTextureRef(VulkanBindlessTable::TextureRef ref)
{
	Assertion(ref.slot <= 0xFFFF && ref.layer <= 0xFFFF, "Texture slot %u, layer %u does not fit into a hit record!",
		ref.slot, ref.layer);
	return ref.slot | (ref.layer << 16);
}

static uint32_t packColor(const vec4& color)
{
	uint32_t packed = 0;
	for (int i = 0; i < 4; ++i) {
		packed |= static_cast<uint32_t>(std::clamp(color.a1d[i], 0.0f, 1.0f) * 255.0f + 0.5f) << (8 * i);
	}
	return packed;
}

// The attribute offsets of a submodel for RtGeometryRecord. Returns 0 if a necessary attribute is absent.
static uint32_t getVertexLayout(const vertex_buffer& buffer)
{
	constexpr size_t ABSENT = SIZE_MAX;
	const auto offsetOf = [&](vertex_format_data::vertex_format format) {
		for (size_t i = 0; i < buffer.layout.get_num_vertex_components(); ++i) {
			const auto* component = buffer.layout.get_vertex_component(i);
			if (component->format_type == format) {
				return component->offset;
			}
		}
		return ABSENT;
	};

	const size_t uv = offsetOf(vertex_format_data::TEX_COORD2);
	const size_t normal = offsetOf(vertex_format_data::NORMAL);
	const size_t tangent = offsetOf(vertex_format_data::TANGENT);
	const size_t position = offsetOf(vertex_format_data::POSITION3);
	if (uv == ABSENT || normal == ABSENT || tangent == ABSENT || position == ABSENT) {
		return 0;
	}
	return packVertexLayout(buffer.stride, uv, normal, tangent, position);
}

// Copies the resolved material into the record. The rules are the same as in convert_model_material() and in
// model_material::get_shader_runtime_flags().
static void setRecordMaterial(RtGeometryRecord& record, const model_material& material)
{
	auto* table = getBindlessTable();
	const auto setTexture = [&](RtGeometryRecord::TextureIndex index, int bitmap) {
		if (bitmap < 0) {
			return;
		}
		const auto ref = table->getTexture(bitmap);
		// The fallback is white, which is a usable base color but not a usable normal or glow
		if (ref.slot == BindlessSlotAllocator::FALLBACK_SLOT && index != RtGeometryRecord::BASE) {
			return;
		}
		record.textures[index] = packTextureRef(ref);
		record.flags |= RtGeometryRecord::FIRST_TEXTURE << index;
		if (index == RtGeometryRecord::BASE && ref.canBeTransparent) {
			record.flags |= RtGeometryRecord::ALPHA_TEST;
		}
	};

	const int misc = material.get_texture_map(TM_MISC_TYPE);
	bool is_spec_gloss = false;
	const int specular = material.get_specular_map(&is_spec_gloss);

	setTexture(RtGeometryRecord::BASE, material.get_texture_map(TM_BASE_TYPE));
	setTexture(RtGeometryRecord::GLOW, material.get_texture_map(TM_GLOW_TYPE));
	setTexture(RtGeometryRecord::SPECULAR, specular);
	setTexture(RtGeometryRecord::NORMAL, material.get_texture_map(TM_NORMAL_TYPE));
	setTexture(RtGeometryRecord::AMBIENT, material.get_texture_map(TM_AMBIENT_TYPE));

	if (is_spec_gloss) {
		record.flags |= RtGeometryRecord::SPEC_GLOSS;
	}
	if (material.is_lit()) {
		record.flags |= RtGeometryRecord::LIT;
	}
	if (material.get_cull_mode()) {
		record.flags |= RtGeometryRecord::CULL_BACK_FACE;
	}
	if (material.get_texture_addressing() == TMAP_ADDRESS_CLAMP) {
		record.flags |= RtGeometryRecord::CLAMP;
	}
	if (material.is_desaturated()) {
		record.flags |= RtGeometryRecord::DESATURATE;
	}
	if (misc >= 0 && material.is_team_color_set()) {
		setTexture(RtGeometryRecord::MISC, misc);
		record.flags |= RtGeometryRecord::TEAM_COLOR;
		if (bm_has_alpha_channel(misc)) {
			record.flags |= RtGeometryRecord::TEAM_GLOW;
		}
		const team_color& team = material.get_team_color();
		record.teamBase[0] = team.base.r;
		record.teamBase[1] = team.base.g;
		record.teamBase[2] = team.base.b;
		record.teamStripe[0] = team.stripe.r;
		record.teamStripe[1] = team.stripe.g;
		record.teamStripe[2] = team.stripe.b;
	}
	record.color = packColor(material.get_color());
}

void VulkanRaytracingManager::addGeometryRecords(SceneObject& object, const vertex_buffer& buffer,
	uint64_t texture_maps)
{
	const auto splitAddress = [](vk::DeviceAddress address, uint32_t (&out)[2]) {
		out[0] = static_cast<uint32_t>(address);
		out[1] = static_cast<uint32_t>(address >> 32);
	};

	GeometryAddresses addresses;
	const bool valid = getGeometryAddresses(object.pm, buffer, addresses);
	Assertion(valid, "Model %s has a BLAS but no geometry buffers!", object.pm->filename);

	const uint32_t vertexLayout = getVertexLayout(buffer);

	model_material_context context;
	context.detail_level = object.detail_level;
	context.elapsed_time = object.elapsed_time;
	context.set_textures = !(object.params.get_model_flags() & MR_NO_TEXTURING) && (buffer.flags & VB_FLAG_UV1);

	// The same order as in createBlas()
	for (const buffer_data& bucket : buffer.tex_buf) {
		if (!isBucketVisible(bucket, texture_maps)) {
			continue;
		}

		RtGeometryRecord& record = m_records.emplace_back();
		const vk::DeviceAddress indexAddress = addresses.indices + bucket.index_offset;
		// The shader reads 16-bit indices from 32-bit words
		Assertion(indexAddress % 4 == 0, "The indices of model %s are not aligned to 4 bytes!", object.pm->filename);
		splitAddress(addresses.vertices, record.vertexAddress);
		splitAddress(indexAddress, record.indexAddress);
		record.vertexLayout = vertexLayout;
		if (bucket.flags & VB_FLAG_LARGE_INDEX) {
			record.flags |= RtGeometryRecord::LARGE_INDEX;
		}

		if (object.tooFar || vertexLayout == 0 ||
			!model_render_resolve_material(&object.material, &object.params, object.pm, bucket.texture, context) ||
			object.material.get_depth_mode() != ZBUFFER_TYPE_FULL) {
			record.flags |= RtGeometryRecord::REJECT;
			continue;
		}
		setRecordMaterial(record, object.material);
	}
}

void VulkanRaytracingManager::addInstance(SceneObject& object, int submodel_num, const matrix& orient, const vec3d& pos)
{
	const vertex_buffer& buffer = object.pm->submodel[submodel_num].buffer;
	const uint64_t texture_maps = rtVisibleTextureMaps(object.pm, buffer, object.params);
	if (texture_maps == 0) {
		return;
	}

	const BlasEntry* entry = getOrCreateBlasEntry({object.pm->id, submodel_num, texture_maps});
	if (entry == nullptr) {
		return;
	}

	vk::AccelerationStructureInstanceKHR instance;
	instance.transform = toVkTransform(orient, pos);
	instance.instanceCustomIndex = 0;
	instance.mask = object.mask;
	instance.instanceShaderBindingTableRecordOffset = 0;
	instance.flags = static_cast<VkGeometryInstanceFlagsKHR>(vk::GeometryInstanceFlagBitsKHR::eTriangleFacingCullDisable);
	instance.accelerationStructureReference = entry->address;

	if (m_gatherHitData) {
		Assertion(m_records.size() < (1u << 24), "Too many geometry records for the 24-bit custom index!");
		instance.instanceCustomIndex = static_cast<uint32_t>(m_records.size()) & 0xFFFFFFu;
		addGeometryRecords(object, buffer, texture_maps);
	}
	m_instances.push_back(instance);
}

void VulkanRaytracingManager::addSingleSubmodelInstance(SceneObject& object, int submodel_num, const matrix& orient,
	const vec3d& pos)
{
	const polymodel* pm = object.pm;
	if (submodel_num < 0 || submodel_num >= pm->n_models) {
		return;
	}

	// Do not examine blown_off here. It is set for the hull wreckage of a ship, and submodel_render_queue() ignores it.

	if (pm->submodel[submodel_num].flags[Model::Submodel_flags::Is_thruster]) {
		return;
	}

	if (!submodelPassesDetailBox(pm, submodel_num, orient, pos, object.params.get_model_flags())) {
		return;
	}

	addInstance(object, submodel_num, orient, pos);
}

void VulkanRaytracingManager::addObjectInstances(SceneObject& object, const matrix& orient, const vec3d& rel_pos)
{
	if (object.rootSubmodel() < 0) {
		return;
	}

	if (m_gatherHitData) {
		model_render_init_model_material(&object.material, &object.params);
		object.elapsed_time = model_render_determine_elapsed_time(object.params.get_object_number(),
			object.params.get_model_flags());
	}

	transform_stack stack;
	stack.push(&rel_pos, &orient);
	walkSubmodelTree(object, stack, object.rootSubmodel());
}

void VulkanRaytracingManager::walkSubmodelTree(SceneObject& object, transform_stack& stack, int submodel_num)
{
	const polymodel* pm = object.pm;
	const polymodel_instance* pmi = object.pmi;
	if (submodel_num < 0 || submodel_num >= pm->n_models) {
		return;
	}

	const bsp_info& sm = pm->submodel[submodel_num];
	const submodel_instance* smi = nullptr;

	if (pmi != nullptr) {
		smi = &pmi->submodel[submodel_num];
		if (smi->blown_off) {
			return;
		}
	}

	// Thrusters are visual effects, not solid geometry -- CSM's shadow pass
	// never sets MR_SHOW_THRUSTERS either, so they're skipped unconditionally.
	if (sm.flags[Model::Submodel_flags::Is_thruster]) {
		return;
	}

	// Mirrors the transform composition of the rasterized path (modelrender.cpp), so that
	// BLAS-local geometry lands in the same world position. model_render_queue() draws the
	// root submodel with only the object transform. model_render_children_buffers() applies
	// the offset and the orientation of each submodel below it.
	matrix submodel_orient = vmd_identity_matrix;
	vec3d submodel_offset = vmd_zero_vector;
	if (submodel_num != object.rootSubmodel()) {
		submodel_offset = sm.offset;
		if (smi != nullptr) {
			submodel_orient = smi->canonical_orient;
			vm_vec_add2(&submodel_offset, &smi->canonical_offset);
		}
	}

	stack.push(&submodel_offset, &submodel_orient);

	matrix4 world_transform = stack.get_transform();
	matrix world_orient;
	vec3d world_pos;
	vm_matrix4_get_orientation(&world_orient, &world_transform);
	vm_matrix4_get_offset(&world_pos, &world_transform);

	const uint64_t model_flags = object.params.get_model_flags();
	const bool passesDetailCheck = object.skipDetailBoxCheck
		? (model_flags & MR_FULL_DETAIL) || Detail.detail_distance >= sm.min_model_detail
		: submodelPassesDetailBox(pm, submodel_num, world_orient, world_pos, model_flags);

	// Mirrors the detail-box gate model_render_children_buffers applies (modelrender.cpp)
	// before rendering or recursing into a submodel's children. Without this, a submodel
	// the rasterizer only draws inside (or outside) a configured render-box/render-sphere
	// distance -- e.g. small greeble/antennae visible up close -- still cast raytraced
	// shadows regardless of camera distance, mismatching what was actually on screen and
	// producing self-shadowing flicker that only stabilized once the camera cleared the
	// model's detail-box distance. A failing check also skips this submodel's whole
	// subtree, exactly like the rasterized path (a culled parent hides its children too).
	// The hull is the exception: model_render_queue() draws its children in all cases.
	if (passesDetailCheck) {
		addInstance(object, submodel_num, world_orient, world_pos);
	} else if (submodel_num != object.rootSubmodel()) {
		stack.pop();
		return;
	}

	for (int child = sm.first_child; child >= 0; child = pm->submodel[child].next_sibling) {
		if (!pm->submodel[child].flags[Model::Submodel_flags::Is_thruster]) {
			walkSubmodelTree(object, stack, child);
		}
	}

	stack.pop();
}

// Selects the same detail level as model_render_queue()
static int determineDetailLevel(const polymodel* pm, const object* objp, const model_render_params& params)
{
	const int lock = params.get_detail_level_lock();
	const float depth = model_render_determine_depth(params.get_object_number(), pm->id, &objp->orient, &objp->pos, lock);
	return model_render_determine_detail(depth, pm->id, lock);
}

void VulkanRaytracingManager::gatherShadowCasterInstances()
{
	// Mirrors the object selection in shadows_render_all() (shadows.cpp) --
	// ships/asteroids/debris/raw POFs/props -- but without its per-cascade frustum
	// pre-filter, which lives in shadows.cpp's private state (Shadow_frustums)
	// and is specific to the rasterized cascade layout. Starting unfiltered is
	// simpler and safe (never wrongly excludes a caster); spatial culling of
	// the instance set can be added later if profiling shows it's needed.
	const auto* editor = ray_tracing_editor_frame::current();
	object* objp = Objects;
	for (int i = 0; i <= Highest_object_index; i++, objp++) {
		if (objp->flags[Object::Object_Flags::Should_be_dead]) {
			continue;
		}

		switch (objp->type) {
		case OBJ_START: // Only in editors. The instance is a ship index, as for OBJ_SHIP.
		case OBJ_SHIP: {
			ship* shipp = &Ships[objp->instance];
			if (shipp->flags[Ship::Ship_Flags::Cloaked]) {
				continue; // matches ship_render()'s cloak gate around model_render_queue
			}
			if (shipp->model_instance_num < 0) {
				continue; // model_get_instance() asserts on a negative index
			}

			polymodel_instance* pmi = model_get_instance(shipp->model_instance_num);
			if (pmi == nullptr) {
				continue;
			}
			polymodel* pm = model_get(pmi->model_num);
			if (pm == nullptr || pm->detail[0] < 0) {
				continue;
			}

			SceneObject object;
			object.pm = pm;
			object.pmi = pmi;
			if (!editor) {
				ship_set_material_params(&object.params, shipp);
				ship_set_hull_params(&object.params, objp);
			} else if (!editor->params(objp, &object.params)) {
				continue;
			}
			if (objp == Viewer_obj) {
				// Tag the viewer's own hull so shadow rays can exclude it (see shadows.h).
				object.mask = TLAS_MASK_VIEWER_HULL;
				if (!(Viewer_mode & VM_TOPDOWN)) {
					object.params.set_detail_level_lock(0); // matches ship_render_player_ship()
				}
			}
			object.detail_level = determineDetailLevel(pm, objp, object.params);

			addObjectInstances(object, objp->orient, shadow_rt_relative(objp->pos));
			break;
		}
		case OBJ_ASTEROID: {
			const asteroid& asp = Asteroids[objp->instance];
			int model_num = Asteroid_info[asp.asteroid_type].subtypes[asp.asteroid_subtype].model_number;
			polymodel* pm = model_get(model_num);
			if (pm == nullptr || pm->detail[0] < 0) {
				continue;
			}

			// No polymodel_instance here -- asteroids have no submodel animation.
			SceneObject object;
			object.pm = pm;
			asteroid_set_render_params(&object.params, objp);
			object.detail_level = determineDetailLevel(pm, objp, object.params);
			// The same limit as in model_render_queue()
			object.tooFar = model_render_determine_light_factor(&object.params, &objp->pos,
				object.params.get_model_flags()) < (1.0f / 32.0f);
			addObjectInstances(object, objp->orient, shadow_rt_relative(objp->pos));
			break;
		}
		case OBJ_DEBRIS: {
			const debris& db = Debris[objp->instance];
			if (!db.flags[Debris_Flags::Used]) {
				continue;
			}

			polymodel* pm = model_get(db.model_num);
			if (pm == nullptr) {
				continue;
			}

			// Debris renders a single specific submodel directly in object
			// space (submodel_render_queue pushes only the object transform,
			// no submodel-local offset -- see modelrender.cpp), not a tree walk.
			SceneObject object;
			object.pm = pm;
			debris_set_render_params(&object.params, objp);
			if (m_gatherHitData) {
				model_render_init_submodel_material(&object.material, &object.params);
				object.elapsed_time = model_render_determine_elapsed_time(object.params.get_object_number(),
					object.params.get_model_flags());
			}
			addSingleSubmodelInstance(object, db.submodel_num, objp->orient, shadow_rt_relative(objp->pos));
			break;
		}
		case OBJ_RAW_POF:
		case OBJ_PROP: {
			// Mirrors shadows.cpp's OBJ_RAW_POF/OBJ_PROP case: same shape as
			// OBJ_SHIP (a polymodel + optional polymodel_instance), just
			// resolved generically instead of via ship_info/Ships[].
			int model_num = object_get_model_num(objp);
			polymodel* pm = model_get(model_num);
			if (pm == nullptr || pm->detail[0] < 0) {
				continue;
			}

			int instance_num = object_get_model_instance_num(objp);
			polymodel_instance* pmi = instance_num < 0 ? nullptr : model_get_instance(instance_num);

			SceneObject object;
			object.pm = pm;
			object.pmi = pmi;
			if (editor) {
				if (!editor->params(objp, &object.params)) {
					continue;
				}
			} else if (objp->type == OBJ_PROP) {
				prop_set_render_params(&object.params, objp);
			} else {
				raw_pof_set_render_params(&object.params, objp);
			}
			object.detail_level = determineDetailLevel(pm, objp, object.params);
			addObjectInstances(object, objp->orient, shadow_rt_relative(objp->pos));
			break;
		}
		default:
			break;
		}
	}
}

void VulkanRaytracingManager::gatherCockpitShadowCasterInstance()
{
	object* objp = Viewer_obj;
	if (objp == nullptr || objp->type != OBJ_SHIP || objp->instance < 0) {
		return;
	}

	ship* shipp = &Ships[objp->instance];
	ship_info* sip = &Ship_info[shipp->ship_info_index];

	if (!shadows_cockpit_casts_shadow(sip)) {
		return;
	}

	polymodel* cockpit_pm = model_get(sip->cockpit_model_num);
	if (cockpit_pm == nullptr || cockpit_pm->detail[0] < 0) {
		return;
	}
	polymodel_instance* cockpit_pmi =
		shipp->cockpit_model_instance < 0 ? nullptr : model_get_instance(shipp->cockpit_model_instance);

	const vec3d cockpit_world_pos = shadow_rt_relative(objp->pos) + ship_cockpit_world_offset(sip, objp);

	// The same parameters as in ship_render_player_ship()
	SceneObject object;
	object.pm = cockpit_pm;
	object.pmi = cockpit_pmi;
	object.mask = TLAS_MASK_COCKPIT;
	object.skipDetailBoxCheck = true;
	object.params.set_detail_level_lock(0);
	uint64_t model_flags = MR_NORMAL | MR_NO_FOGGING | MR_NO_INSIGNIA;
	if (shipp->flags[Ship::Ship_Flags::Glowmaps_disabled]) {
		model_flags |= MR_NO_GLOWMAPS;
	}
	object.params.set_flags(model_flags);
	object.params.set_replacement_textures(Player_cockpit_textures);
	addObjectInstances(object, objp->orient, cockpit_world_pos);
}

bool VulkanRaytracingManager::ensureInstanceCapacity(FrameTlasResources& frame, vk::DeviceSize requiredBytes)
{
	if (requiredBytes <= frame.instanceCapacity) {
		return true;
	}

	m_graphicsQueue.waitIdle();

	if (frame.instanceBuffer) {
		if (frame.instanceMapped) {
			m_memoryManager->unmapMemory(frame.instanceAllocation);
			frame.instanceMapped = nullptr;
		}
		m_device.destroyBuffer(frame.instanceBuffer);
		frame.instanceBuffer = nullptr;
	}
	if (frame.instanceAllocation.isValid()) {
		m_memoryManager->freeAllocation(frame.instanceAllocation);
	}
	frame.instanceCapacity = 0;

	if (!createRawBuffer(requiredBytes,
			vk::BufferUsageFlagBits::eShaderDeviceAddress |
				vk::BufferUsageFlagBits::eAccelerationStructureBuildInputReadOnlyKHR,
			MemoryUsage::CpuToGpu,
			frame.instanceBuffer,
			frame.instanceAllocation)) {
		return false;
	}

	frame.instanceMapped = m_memoryManager->mapMemory(frame.instanceAllocation);
	if (frame.instanceMapped == nullptr) {
		nprintf(("vulkan", "VulkanRaytracingManager: failed to map TLAS instance buffer\n"));
		return false;
	}

	frame.instanceCapacity = requiredBytes;
	return true;
}

bool VulkanRaytracingManager::ensureTlasCapacity(FrameTlasResources& frame, vk::DeviceSize requiredBytes)
{
	if (requiredBytes <= frame.tlasCapacity && frame.tlas) {
		return true;
	}

	retireTlas(frame);

	if (!createAccelerationStructure(vk::AccelerationStructureTypeKHR::eTopLevel, requiredBytes, frame.tlas,
			frame.tlasBuffer, frame.tlasAllocation)) {
		return false;
	}

	frame.tlasCapacity = requiredBytes;
	return true;
}

bool VulkanRaytracingManager::ensureScratchCapacity(FrameTlasResources& frame, vk::DeviceSize requiredBytes)
{
	// Over-allocate so the aligned address always fits within the buffer.
	vk::DeviceSize paddedSize = requiredBytes + m_scratchAlignment;
	if (paddedSize <= frame.tlasScratchCapacity) {
		return true;
	}

	m_graphicsQueue.waitIdle();

	if (frame.tlasScratchBuffer) {
		m_device.destroyBuffer(frame.tlasScratchBuffer);
		frame.tlasScratchBuffer = nullptr;
	}
	if (frame.tlasScratchAllocation.isValid()) {
		m_memoryManager->freeAllocation(frame.tlasScratchAllocation);
	}
	frame.tlasScratchCapacity = 0;

	if (!createRawBuffer(paddedSize,
			vk::BufferUsageFlagBits::eStorageBuffer | vk::BufferUsageFlagBits::eShaderDeviceAddress,
			MemoryUsage::GpuOnly,
			frame.tlasScratchBuffer,
			frame.tlasScratchAllocation)) {
		return false;
	}

	frame.tlasScratchCapacity = paddedSize;
	return true;
}

bool VulkanRaytracingManager::writeRecords(FrameTlasResources& frame)
{
	frame.recordBytes = 0;
	if (m_records.empty()) {
		return true;
	}

	const vk::DeviceSize bytes = m_records.size() * sizeof(RtGeometryRecord);
	if (bytes > frame.recordCapacity) {
		if (frame.recordBuffer) {
			getDeletionQueue()->queueBuffer(frame.recordBuffer, frame.recordAllocation);
			frame.recordBuffer = nullptr;
			frame.recordAllocation = VulkanAllocation();
		}
		frame.recordCapacity = 0;

		// Some spare space, so that a slow increase does not create a buffer in each frame
		const vk::DeviceSize capacity = bytes + bytes / 2;
		if (!createRawBuffer(capacity, vk::BufferUsageFlagBits::eStorageBuffer, MemoryUsage::CpuToGpu,
				frame.recordBuffer, frame.recordAllocation)) {
			return false;
		}
		frame.recordCapacity = capacity;
	}

	void* mapped = m_memoryManager->mapMemory(frame.recordAllocation);
	if (mapped == nullptr) {
		return false;
	}
	memcpy(mapped, m_records.data(), static_cast<size_t>(bytes));
	m_memoryManager->flushMemory(frame.recordAllocation, 0, bytes);
	m_memoryManager->unmapMemory(frame.recordAllocation);

	frame.recordBytes = bytes;
	return true;
}

void VulkanRaytracingManager::buildTlas()
{
	if (!m_enabled) {
		return;
	}

	// Build only one time in each frame. See isTlasBuiltThisFrame().
	if (isTlasBuiltThisFrame()) {
		return;
	}
	m_lastTlasBuildFrame = m_bufferManager->getCurrentFrameNumber();

	// Each frame-in-flight slot owns its own instance/TLAS/scratch buffers (see
	// FrameTlasResources' declaration for why a single shared set would race
	// across overlapping in-flight frames).
	FrameTlasResources& frame = m_frameTlas[currentFrameIndex()];

	// Rebase the whole TLAS onto the camera so every coordinate near the viewer stays small;
	// float32 has ~1 mm steps at 10 km, which made cockpit-scale shadows shimmer far from the
	// mission origin. Shaders receive the matching offset via shadow_ray_view_origin.
	Shadow_rt_tlas_origin = Eye_position;

	if (!recordTlasBuild(frame)) {
		// Without a TLAS, the shaders get the empty fallback. The old TLAS of this slot shows an old scene, and
		// its instances can refer to a BLAS that does not exist.
		retireTlas(frame);
	}
}

bool VulkanRaytracingManager::recordTlasBuild(FrameTlasResources& frame)
{
	m_instances.clear();
	m_records.clear();
	m_gatherHitData = isHitDataWanted();
	gatherShadowCasterInstances();
	gatherCockpitShadowCasterInstance();

	vk::CommandBuffer cmd = getStateTracker()->getCommandBuffer();

	// Record the new BLASes before each return below, because the cache already contains them
	RawBuffer blasScratch;
	const bool blasesReady = recordPendingBuilds(cmd, blasScratch, m_bufferManager->getCurrentFrameNumber());
	if (blasScratch.buffer) {
		getDeletionQueue()->queueBuffer(blasScratch.buffer, blasScratch.allocation);
	}
	if (!blasesReady || m_instances.empty()) {
		return false;
	}

	vk::DeviceSize requiredInstanceBytes = sizeof(vk::AccelerationStructureInstanceKHR) * m_instances.size();
	if (!ensureInstanceCapacity(frame, requiredInstanceBytes)) {
		return false;
	}
	memcpy(frame.instanceMapped, m_instances.data(), static_cast<size_t>(requiredInstanceBytes));
	m_memoryManager->flushMemory(frame.instanceAllocation, 0, requiredInstanceBytes);

	vk::AccelerationStructureGeometryInstancesDataKHR instancesData;
	instancesData.arrayOfPointers = VK_FALSE;
	instancesData.data.deviceAddress = m_device.getBufferAddress(vk::BufferDeviceAddressInfo{frame.instanceBuffer});

	vk::AccelerationStructureGeometryKHR geometry;
	geometry.geometryType = vk::GeometryTypeKHR::eInstances;
	geometry.geometry = instancesData;
	geometry.flags = vk::GeometryFlagBitsKHR::eOpaque;

	vk::AccelerationStructureBuildGeometryInfoKHR buildInfo;
	buildInfo.type = vk::AccelerationStructureTypeKHR::eTopLevel;
	buildInfo.flags = vk::BuildAccelerationStructureFlagBitsKHR::ePreferFastTrace;
	buildInfo.mode = vk::BuildAccelerationStructureModeKHR::eBuild;
	buildInfo.geometryCount = 1;
	buildInfo.pGeometries = &geometry;

	auto primitiveCount = static_cast<uint32_t>(m_instances.size());
	vk::AccelerationStructureBuildSizesInfoKHR sizeInfo = m_device.getAccelerationStructureBuildSizesKHR(
		vk::AccelerationStructureBuildTypeKHR::eDevice, buildInfo, primitiveCount);

	if (!ensureTlasCapacity(frame, sizeInfo.accelerationStructureSize)) {
		return false;
	}
	if (!ensureScratchCapacity(frame, sizeInfo.buildScratchSize)) {
		return false;
	}
	if (!writeRecords(frame)) {
		// getHitRecords() then returns no buffer. The shadows do not need the records.
		nprintf(("vulkan", "VulkanRaytracingManager: failed to write the hit records\n"));
	}

	buildInfo.dstAccelerationStructure = frame.tlas.get();
	vk::DeviceAddress scratchRaw = m_device.getBufferAddress(vk::BufferDeviceAddressInfo{frame.tlasScratchBuffer});
	buildInfo.scratchData.deviceAddress = alignUp(scratchRaw, m_scratchAlignment);

	vk::AccelerationStructureBuildRangeInfoKHR range;
	range.primitiveCount = primitiveCount;
	const vk::AccelerationStructureBuildRangeInfoKHR* pRange = &range;

	// Recorded into the *current frame's* command buffer (not a one-shot
	// submission) so this doesn't stall the CPU/GPU every frame the way
	// onModelLoaded()'s waitIdle() path would.
	cmd.buildAccelerationStructuresKHR(1, &buildInfo, &pRange);

	// Acceleration structure write -> future shader reads (the fragment shaders
	// that ray-query against the TLAS via GlobalBinding::Tlas, and compute shaders).
	cmdMemoryBarrier(cmd,
		vk::PipelineStageFlagBits2::eAccelerationStructureBuildKHR,
		vk::AccessFlagBits2::eAccelerationStructureWriteKHR,
		vk::PipelineStageFlagBits2::eFragmentShader | vk::PipelineStageFlagBits2::eComputeShader,
		vk::AccessFlagBits2::eAccelerationStructureReadKHR);
	return true;
}

} // namespace graphics::vulkan
