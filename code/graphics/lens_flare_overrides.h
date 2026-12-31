#pragma once

#include <optional>

// The part of a camera lens that a mission can change. This header is separate from lens_flare.h,
// so that missionparse.h does not include all of the lens flare interface.

namespace graphics {

// The iris is a stack of multiplicative layers, rendered into one R8 transmission mask.
// The same mask makes the ghosts and the starburst. A layer with strength 0 is off.
//
// The texture cache compares irises by value, so add each new field to operator==.

// Diffraction grating around the rim: radial ridges that add spikes to the starburst.
struct lens_aperture_grating {
	float strength = 0.0f;
	float density = 0.5f; // fraction of the 360 possible ridges
	float length = 0.5f;  // how far in the ridges reach, as a fraction of the iris radius
	float width = 0.25f;  // ridge width as a duty cycle of the spacing between ridges
	float softness = 0.0f;

	bool operator==(const lens_aperture_grating& o) const
	{
		return strength == o.strength && density == o.density && length == o.length && width == o.width &&
			   softness == o.softness;
	}
	bool operator!=(const lens_aperture_grating& o) const { return !(*this == o); }
};

// Scratches on the glass: slivers with a random position and orientation.
struct lens_aperture_scratches {
	float strength = 0.0f;
	float density = 0.5f; // fraction of the 1000 possible scratches
	float length = 0.5f;
	float width = 0.25f;
	float rotation = 0.0f;           // degrees
	float rotation_variation = 0.0f; // 0 = all parallel, 1 = fully random
	float softness = 0.0f;

	bool operator==(const lens_aperture_scratches& o) const
	{
		return strength == o.strength && density == o.density && length == o.length && width == o.width &&
			   rotation == o.rotation && rotation_variation == o.rotation_variation && softness == o.softness;
	}
	bool operator!=(const lens_aperture_scratches& o) const { return !(*this == o); }
};

// Dust on the glass: specks with a random position.
struct lens_aperture_dust {
	float strength = 0.0f;
	float density = 0.5f; // fraction of the 1000 possible specks
	float radius = 0.5f;
	float softness = 0.0f;

	bool operator==(const lens_aperture_dust& o) const
	{
		return strength == o.strength && density == o.density && radius == o.radius && softness == o.softness;
	}
	bool operator!=(const lens_aperture_dust& o) const { return !(*this == o); }
};

// The mask generator does a loop over the blades for each pixel, so the count needs a limit.
constexpr int MAX_LENS_APERTURE_BLADES = 64;

// The softness limit of scratches and dust. A larger one makes each of up to 1000 stamps cover
// most of the mask.
constexpr float MAX_LENS_SPECK_SOFTNESS = 0.25f;

struct lens_aperture {
	int blades = 6;         // fewer than 3 = round iris, limited to MAX_LENS_APERTURE_BLADES
	float rotation = 0.0f;  // degrees
	float curvature = 0.0f; // -1 = concave .. 0 = straight .. 1 = circular
	// Edge feather, as a fraction of the iris radius. The default is also the minimum of the
	// generator (a ramp of 2 pixels). A soft edge makes the starburst spikes weaker.
	float softness = 0.0039f;

	lens_aperture_grating grating;
	lens_aperture_scratches scratches;
	lens_aperture_dust dust;

	bool operator==(const lens_aperture& o) const
	{
		return blades == o.blades && rotation == o.rotation && curvature == o.curvature &&
			   softness == o.softness && grating == o.grating && scratches == o.scratches && dust == o.dust;
	}
	bool operator!=(const lens_aperture& o) const { return !(*this == o); }
};

// The anamorphic streak: the long flare of a cylindrical element. It stays horizontal
// wherever the source is, so it is a separate quad and not a stretched starburst.
struct lens_streak {
	float strength = 0.0f;                // 0 = off
	float length = 1.0f;                  // as a fraction of the sensor width
	float thickness = 0.02f;              // as a fraction of the length, so 0.02 = 50:1
	float tint[3] = {0.35f, 0.55f, 1.0f}; // multiplies the colour of the source

	bool operator==(const lens_streak& o) const
	{
		return strength == o.strength && length == o.length && thickness == o.thickness &&
			   tint[0] == o.tint[0] && tint[1] == o.tint[1] && tint[2] == o.tint[2];
	}
	bool operator!=(const lens_streak& o) const { return !(*this == o); }
};

// The squeeze is the width of a flare footprint relative to its height, 1.0 = spherical. It
// changes the footprints only. The positions of the ghosts and the iris stay the same.
struct lens_anamorphic {
	float squeeze = 1.0f;
	lens_streak streak;

	bool operator==(const lens_anamorphic& o) const { return squeeze == o.squeeze && streak == o.streak; }
	bool operator!=(const lens_anamorphic& o) const { return !(*this == o); }
};

// Changes to the look of the camera, from a mission, the lab, the set-lens-* sexps or an
// editor. An unset field keeps the value of the mounted lens.
struct lens_overrides {
	std::optional<lens_aperture> aperture;
	std::optional<lens_anamorphic> anamorphic;
	std::optional<float> intensity;
	std::optional<bool> starburst;
	std::optional<float> starburst_scale;
	std::optional<bool> keep_sun_bitmap;
	std::optional<int> max_ghosts;
	// These two calibrate the energy model, so no lens tables them.
	std::optional<float> ghost_brightness;
	std::optional<float> starburst_brightness;

	// True when a field of the "$Lens Flare Strength:" block is set
	bool any_strength() const
	{
		return intensity || starburst || starburst_scale || keep_sun_bitmap || max_ghosts || ghost_brightness ||
			   starburst_brightness;
	}
	bool any() const { return aperture || anamorphic || any_strength(); }
	void clear() { *this = lens_overrides(); }

	bool operator==(const lens_overrides& o) const
	{
		return aperture == o.aperture && anamorphic == o.anamorphic && intensity == o.intensity &&
			   starburst == o.starburst && starburst_scale == o.starburst_scale &&
			   keep_sun_bitmap == o.keep_sun_bitmap && max_ghosts == o.max_ghosts &&
			   ghost_brightness == o.ghost_brightness && starburst_brightness == o.starburst_brightness;
	}
	bool operator!=(const lens_overrides& o) const { return !(*this == o); }
};

} // namespace graphics
