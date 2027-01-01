#include "VulkanDeferredLights.h"

#include "graphics/light.h"
#include "graphics/shadows.h"
#include "lighting/lighting_profiles.h"
#include "math/vecmat.h"
#include "model/modelrender.h"
#include "render/3d.h"

namespace graphics::vulkan {

namespace {

bool isLocalLight(const DeferredLight& l)
{
	return l.source.type != Light_Type::Directional && l.source.type != Light_Type::Ambient;
}

DeferredLight makeDeferredLight(const light& l)
{
	const auto* lp = lighting_profiles::current();
	const bool cockpit = Lighting_mode == lighting_mode::COCKPIT;

	DeferredLight out;
	out.source = l;
	out.sourceRadius = l.source_radius;

	const float intensity = (cockpit ? lp->cockpit_light_intensity_modifier.handle(l.intensity) : l.intensity) *
		light_get_deferred_boost(l.type);
	out.color = vm_vec_new(l.r * intensity, l.g * intensity, l.b * intensity);

	if (isLocalLight(out)) {
		const float radius = l.type == Light_Type::Tube ? l.radb : std::max(l.rada, l.radb);
		out.radius = cockpit ? lp->cockpit_light_radius_modifier.handle(radius) : radius;
	}
	return out;
}

DeferredLight makeAmbientLight()
{
	vec3d ambient;
	gr_get_ambient_light(&ambient);

	light l = {};
	l.type = Light_Type::Ambient;
	l.r = ambient.xyz.x;
	l.g = ambient.xyz.y;
	l.b = ambient.xyz.z;
	l.intensity = 1.0f;
	return makeDeferredLight(l);
}

void selectShadows(SCP_vector<DeferredLight>& lights)
{
	// Cascade shadow maps are only ever built for a single light (Static_light.front()),
	// so only raytraced shadows can shadow more than one directional light here -- a second
	// light reading the first light's cascade data would produce incorrect shadows.
	int directionalShadows = shadows_use_raytracing() ? Max_rt_shadow_lights : 1;

	// Decide which local (point/tube/cone) lights get raytraced shadows this frame. This
	// cap is independent of the directional one above -- directional and local
	// lights have very different per-mission counts, so one slider can't sensibly tune
	// both. Priority is nearest-to-camera first, across all light types.
	const bool localShadows = shadows_use_raytraced_local_lights();
	SCP_vector<std::pair<float, DeferredLight*>> candidates;
	for (auto& l : lights) {
		if (l.source.type == Light_Type::Directional) {
			l.shadow = directionalShadows-- > 0;
		} else if (localShadows && isLocalLight(l) && !(l.source.flags & LF_NO_RT_SHADOW)) {
			// LF_NO_RT_SHADOW: e.g. WRT_LASER weapon bolt lights -- these fire far too often to be worth
			// raytracing a shadow for, and excluding them here is a large, cheap cut to
			// the number of lights this selection has to consider every frame.
			candidates.emplace_back(vm_vec_dist_squared(&l.source.vec, &Eye_position), &l);
		}
	}

	std::sort(candidates.begin(), candidates.end(),
		[](const auto& a, const auto& b) { return a.first < b.first; });
	const size_t count = std::min(candidates.size(), static_cast<size_t>(std::max(Max_rt_shadow_local_lights, 0)));
	for (size_t i = 0; i < count; ++i) {
		candidates[i].second->shadow = true;
	}
}

} // namespace

DeferredLightList gatherDeferredLights(bool shadowsEnabled, const LightTest& lightTest)
{
	DeferredLightList list;
	list.environment = !lightTest.active;

	// Same stable sort as OpenGL
	std::stable_sort(Lights.begin(), Lights.end(), light_compare_by_type);

	const auto add = [&list, &lightTest](std::initializer_list<Light_Type> types) {
		for (const auto& l : Lights) {
			if (std::find(types.begin(), types.end(), l.type) != types.end() &&
					(lightTest.onlyType < 0 || l.type == static_cast<Light_Type>(lightTest.onlyType))) {
				list.lights.push_back(makeDeferredLight(l));
			}
		}
	};
	list.lights.reserve(Lights.size() + 1);
	add({Light_Type::Directional});
	if (!lightTest.active) {
		list.lights.push_back(makeAmbientLight());
	}
	add({Light_Type::Point, Light_Type::Cone});
	add({Light_Type::Tube});

	if (shadowsEnabled) {
		selectShadows(list.lights);
	}
	if (lightTest.active) {
		for (auto& l : list.lights) {
			l.shadow = l.shadow && lightTest.shadows;
			l.sourceRadius = lightTest.shadows ? 0.0f : l.sourceRadius;
		}
	}
	return list;
}

vec3d getDeferredAmbientLight()
{
	return makeAmbientLight().color;
}

void selectRasterLights(DeferredLightList& list, RasterLight rasterLight)
{
	if (rasterLight == RasterLight::All) {
		return;
	}
	const bool ambient = rasterLight == RasterLight::Ambient;
	list.environment = list.environment && ambient;
	list.lights.erase(std::remove_if(list.lights.begin(), list.lights.end(),
		[ambient](const DeferredLight& l) { return !ambient || l.source.type != Light_Type::Ambient; }),
		list.lights.end());
}

SCP_vector<RtLight> getRtLights(const DeferredLightList& list)
{
	SCP_vector<RtLight> result;
	result.reserve(list.lights.size());
	for (const auto& l : list.lights) {
		const light& source = l.source;
		if (source.type == Light_Type::Ambient) {
			continue;
		}

		RtLight& out = result.emplace_back();
		out.type = static_cast<int>(source.type);
		out.color = l.color;
		out.radius = l.radius;
		out.sourceRadius = l.sourceRadius;
		if (l.shadow) {
			out.flags |= RtLight::SHADOW;
		}
		switch (source.type) {
		case Light_Type::Directional:
			vm_vec_copy_scale(&out.position, &source.vec, -1.0f);
			vm_vec_normalize_safe(&out.position);
			break;
		case Light_Type::Tube:
			out.position = shadow_rt_relative(source.vec2);
			vm_vec_sub(&out.axis, &source.vec, &source.vec2);
			break;
		case Light_Type::Cone:
			out.position = shadow_rt_relative(source.vec);
			out.axis = source.vec2;
			out.coneAngle = source.cone_angle;
			out.coneInnerAngle = source.cone_inner_angle;
			if (source.flags & LF_DUAL_CONE) {
				out.flags |= RtLight::DUAL_CONE;
			}
			break;
		default:
			out.position = shadow_rt_relative(source.vec);
			break;
		}
	}
	return result;
}

} // namespace graphics::vulkan
