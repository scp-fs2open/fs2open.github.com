#include "lens_flare.h"
#include "lens_flare_internal.h"

#include "parse/parselo.h"

#include <algorithm>
#include <cmath>
#include <utility>

// Paraxial optics: reduce a lens to its two-reflection ghosts at table load.

namespace graphics {
namespace {

// ---- 2x2 ray-transfer matrix helpers ([A B; C D] acting on [height; angle]) ----

struct mat2 {
	float a, b, c, d;
};

mat2 m2_identity() { return {1.0f, 0.0f, 0.0f, 1.0f}; }

mat2 m2_mul(const mat2& m, const mat2& n)
{
	return {m.a * n.a + m.b * n.c, m.a * n.b + m.b * n.d, m.c * n.a + m.d * n.c, m.c * n.b + m.d * n.d};
}

mat2 m2_translate(float t) { return {1.0f, t, 0.0f, 1.0f}; }

// Refraction at a spherical interface with signed curvature 1/R, from index n1 into n2
mat2 m2_refract(float n1, float n2, float inv_r) { return {1.0f, 0.0f, (n1 - n2) * inv_r / n2, n1 / n2}; }

// Mirror reflection at a spherical surface with signed curvature 1/R
mat2 m2_reflect(float inv_r) { return {1.0f, 0.0f, 2.0f * inv_r, 1.0f}; }

float surface_inv_radius(const lens_surface& s)
{
	return (s.radius != 0.0f) ? 1.0f / s.radius : 0.0f;
}

// Refractive index behind a surface at one of the three design wavelengths,
// with Cauchy 2-term dispersion fitted through n_d and the Abbe number.
float surface_index(const lens_surface& s, int wl)
{
	if (s.n <= 1.0005f || s.abbe <= 0.0f) {
		return s.n;
	}
	const float lC = Wavelengths_um[0], lD = Wavelengths_um[1], lF = Wavelengths_um[2];
	float B = (s.n - 1.0f) / (s.abbe * (1.0f / (lF * lF) - 1.0f / (lC * lC)));
	float A = s.n - B / (lD * lD);
	float l = Wavelengths_um[wl];
	return A + B / (l * l);
}

float index_after(const lens_system& lens, int surf, int wl)
{
	return surface_index(lens.surfaces[surf], wl);
}

float index_before(const lens_system& lens, int surf, int wl)
{
	return (surf == 0) ? 1.0f : surface_index(lens.surfaces[surf - 1], wl);
}

// Compose the ray-transfer matrices of one two-reflection ghost path
// (first reflection at surface hi going forward, second at surface lo going
// backward, lo < hi), splitting at the LAST aperture-stop crossing.
void trace_ghost_path(const lens_system& lens, int hi, int lo, int stop, int wl, float bfd,
	float out_ma[4], float out_ms[4])
{
	mat2 m = m2_identity();
	mat2 ma = m2_identity();
	bool have_ma = false;

	auto note_stop = [&] {
		ma = m;
		have_ma = true;
	};

	const auto& surf = lens.surfaces;
	const int n = sz2i(surf.size());

	// Phase 1: forward from surface 0 up to surface hi
	for (int s = 0; s < hi; s++) {
		if (s == stop) {
			note_stop();
		}
		m = m2_mul(m2_refract(index_before(lens, s, wl), index_after(lens, s, wl), surface_inv_radius(surf[s])), m);
		m = m2_mul(m2_translate(surf[s].thickness), m);
	}

	// Reflect at surface hi (now travelling backward; radii of surfaces crossed
	// backward flip sign in the unfolded system)
	m = m2_mul(m2_reflect(surface_inv_radius(surf[hi])), m);

	// Phase 2: backward from surface hi down to surface lo
	for (int s = hi - 1; s > lo; s--) {
		m = m2_mul(m2_translate(surf[s].thickness), m);
		if (s == stop) {
			note_stop();
		}
		m = m2_mul(m2_refract(index_after(lens, s, wl), index_before(lens, s, wl), -surface_inv_radius(surf[s])), m);
	}
	m = m2_mul(m2_translate(surf[lo].thickness), m);

	// Reflect at surface lo (hit from behind; forward again)
	m = m2_mul(m2_reflect(-surface_inv_radius(surf[lo])), m);

	// Phase 3: forward from surface lo to the sensor
	for (int s = lo + 1; s < n; s++) {
		m = m2_mul(m2_translate(surf[s - 1].thickness), m);
		if (s == stop) {
			note_stop();
		}
		m = m2_mul(m2_refract(index_before(lens, s, wl), index_after(lens, s, wl), surface_inv_radius(surf[s])), m);
	}
	m = m2_mul(m2_translate(bfd), m);

	if (!have_ma) {
		// Degenerate prescription (no stop crossing); treat the whole path as Ms
		ma = m2_identity();
	}

	// Ms = M * Ma^-1
	const float det = ma.a * ma.d - ma.b * ma.c;
	const mat2 ms = m2_mul(m, {ma.d / det, -ma.b / det, -ma.c / det, ma.a / det});

	out_ma[0] = ma.a;
	out_ma[1] = ma.b;
	out_ma[2] = ma.c;
	out_ma[3] = ma.d;
	out_ms[0] = ms.a;
	out_ms[1] = ms.b;
	out_ms[2] = ms.c;
	out_ms[3] = ms.d;
}

} // namespace

float lens_flare_fresnel_reflectance(float n1, float n2, float lambda0_nm, float lambda_nm)
{
	if (lambda0_nm <= 0.0f) {
		float r = (n1 - n2) / (n1 + n2);
		return r * r;
	}

	// Single quarter-wave layer (tuned to lambda0) between n1 and n2, ideally
	// index sqrt(n1*n2) but no better than MgF2 (1.38), at normal incidence
	float nc = MAX(1.38f, sqrtf(n1 * n2));
	float r1 = (n1 - nc) / (n1 + nc);
	float r2 = (nc - n2) / (nc + n2);
	float cphi = cosf(PI * lambda0_nm / lambda_nm);
	float num = r1 * r1 + r2 * r2 + 2.0f * r1 * r2 * cphi;
	float den = 1.0f + r1 * r1 * r2 * r2 + 2.0f * r1 * r2 * cphi;
	return num / den;
}

bool lens_flare_precompute(lens_system& lens, SCP_string* reason)
{
	lens.ghosts.clear();

	const auto reject = [reason](const SCP_string& text) {
		if (reason != nullptr) {
			*reason = text;
		}
		return false;
	};
	const auto reject_value = [&reject](const char* field, float value) {
		SCP_string text;
		sprintf(text, "the %s of %g is not valid", field, value);
		return reject(text);
	};

	const int n = sz2i(lens.surfaces.size());
	if (n < 2) {
		return reject("the lens stack has fewer than two surfaces");
	}

	// The frame build divides by these. `!(x > 0)` also rejects NaN.
	const std::pair<const char*, float> sizes[] = {{"$Entrance Pupil Radius:", lens.entrance_radius},
		{"$Aperture Radius:", lens.aperture_radius}, {"$Sensor Width:", lens.sensor_width}};
	for (const auto& [field, value] : sizes) {
		if (!(value > 0.0f) || !std::isfinite(value)) {
			return reject_value(field, value);
		}
	}

	// Normalize stop surfaces: flat, index-continuous with the preceding medium
	for (int i = 0; i < n; i++) {
		if (lens.surfaces[i].is_stop) {
			lens.surfaces[i].radius = 0.0f;
			lens.surfaces[i].n = (i == 0) ? 1.0f : lens.surfaces[i - 1].n;
			lens.surfaces[i].abbe = (i == 0) ? 0.0f : lens.surfaces[i - 1].abbe;
		}
	}

	for (int i = 0; i < n; i++) {
		const lens_surface& s = lens.surfaces[i];
		const std::pair<const char*, float> values[] = {{"radius", s.radius}, {"thickness", s.thickness},
			{"index", s.n}, {"+Abbe:", s.abbe}};
		for (const auto& [field, value] : values) {
			if (!std::isfinite(value)) {
				return reject_value(("surface " + std::to_string(i + 1) + " " + field).c_str(), value);
			}
		}
		// A very small Abbe number makes the index for red or blue negative
		for (int wl = 0; wl < 3; wl++) {
			const float index = surface_index(s, wl);
			if (!(index > 0.0f) || !std::isfinite(index)) {
				static const char* const colors[] = {"red", "green", "blue"};
				SCP_string text;
				sprintf(text, "surface %d has a refractive index of %g for %s (index %g, +Abbe: %g)", i + 1, index,
					colors[wl], s.n, s.abbe);
				return reject(text);
			}
		}
	}

	// Without an explicit stop, use the plane of the middle surface for the aperture clipping
	const auto stop_it =
		std::find_if(lens.surfaces.begin(), lens.surfaces.end(), [](const lens_surface& s) { return s.is_stop; });
	const int stop = (stop_it != lens.surfaces.end()) ? sz2i(stop_it - lens.surfaces.begin()) : n / 2;

	// Effective focal length and back focal distance (green), sensor placed at
	// the infinity focus
	mat2 sys = m2_identity();
	for (int s = 0; s < n; s++) {
		sys = m2_mul(m2_refract(index_before(lens, s, 1), index_after(lens, s, 1), surface_inv_radius(lens.surfaces[s])), sys);
		if (s < n - 1) {
			sys = m2_mul(m2_translate(lens.surfaces[s].thickness), sys);
		}
	}
	if (!(fabsf(sys.c) >= 1e-6f)) {
		return reject("the lens stack does not focus the light");
	}
	lens.efl = -1.0f / sys.c;
	lens.bfd = -sys.a / sys.c;
	if (!(lens.efl > 0.0f) || !std::isfinite(lens.efl)) {
		return reject_value("focal length", lens.efl);
	}
	if (!(lens.bfd > 0.0f) || !std::isfinite(lens.bfd)) {
		return reject_value("distance from the last surface to the sensor", lens.bfd);
	}

	const auto coating_wavelength = [&lens](int surf) {
		const float own = lens.surfaces[surf].coating_wavelength;
		return (own < 0.0f) ? lens.coating_wavelength : own;
	};

	// Enumerate all two-reflection ghost paths between refractive surfaces
	struct scored_ghost {
		lens_flare_ghost g;
		float key;
	};
	SCP_vector<scored_ghost> scored;

	for (int hi = 1; hi < n; hi++) {
		if (fabsf(index_before(lens, hi, 1) - index_after(lens, hi, 1)) < 1e-4f) {
			continue; // no index step -> no reflection (also skips the stop)
		}
		for (int lo = 0; lo < hi; lo++) {
			if (fabsf(index_before(lens, lo, 1) - index_after(lens, lo, 1)) < 1e-4f) {
				continue;
			}

			scored_ghost sg;
			sg.g.surf_first = hi;
			sg.g.surf_second = lo;

			for (int wl = 0; wl < 3; wl++) {
				trace_ghost_path(lens, hi, lo, stop, wl, lens.bfd, sg.g.ma[wl], sg.g.ms[wl]);

				float lambda_nm = Wavelengths_um[wl] * 1000.0f;
				float r_first = lens_flare_fresnel_reflectance(index_before(lens, hi, wl), index_after(lens, hi, wl),
					coating_wavelength(hi), lambda_nm);
				float r_second = lens_flare_fresnel_reflectance(index_after(lens, lo, wl), index_before(lens, lo, wl),
					coating_wavelength(lo), lambda_nm);
				sg.g.reflectance[wl] = r_first * r_second;
			}

			if (!(sg.g.reflectance[1] >= 1e-6f)) {
				continue;
			}

			// Brightness-ish sort key: reflectance, boosted for concentrated
			// (small-footprint) ghosts
			float a_g = sg.g.ms[1][0] * sg.g.ma[1][0] + sg.g.ms[1][1] * sg.g.ma[1][2];
			sg.key = sg.g.reflectance[1] * MIN(1.0f / (a_g * a_g + 1e-3f), 100.0f);
			if (std::isfinite(sg.key)) {
				scored.push_back(sg);
			}
		}
	}

	std::sort(scored.begin(), scored.end(), [](const scored_ghost& x, const scored_ghost& y) { return x.key > y.key; });

	// $Max Ghosts: does not limit this list, because an override can change it later
	for (const auto& sg : scored) {
		if (sz2i(lens.ghosts.size()) >= MAX_LENS_FLARE_GHOSTS) {
			break;
		}
		lens.ghosts.push_back(sg.g);
	}

	return !lens.ghosts.empty() || reject("no pair of surfaces makes a visible ghost");
}

} // namespace graphics
