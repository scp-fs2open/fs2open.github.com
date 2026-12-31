/*
 * Copyright (C) Volition, Inc. 1999.  All rights reserved.
 *
 * All source code herein is the property of Volition, Inc. You may not sell 
 * or otherwise commercially exploit the source or things you created based on the 
 * source.
 *
*/



#ifndef _FS2_NEB2_EFFECT_HEADER_FILE
#define _FS2_NEB2_EFFECT_HEADER_FILE

// --------------------------------------------------------------------------------------------------------
// NEBULA DEFINES/VARS
//
#include "camera/camera.h"
#include "globalincs/globals.h"
#include "globalincs/pstypes.h"
#include "graphics/generic.h"
#include "utils/RandomRange.h"

class ship;
class object;

extern bool Nebula_sexp_used;

// nebula rendering mode
#define NEB2_RENDER_NONE								0			// no rendering
#define NEB2_RENDER_POF									1			// background is the nice pof file -- used by FRED
#define NEB2_RENDER_HTL									2			// We are using proper fogging now 
extern int Neb2_render_mode;

// the AWACS suppresion level for the nebula
extern float Neb2_awacs;

extern bool  Neb2_fog_save_legacy_values;
extern float Neb2_fog_legacy_near_mult;
extern float Neb2_fog_legacy_far_mult;

// The visual render distance multipliers for the nebula
extern float Neb2_fog_near_distance;
extern float Neb2_fog_1000m_visibility;
extern float Neb2_fog_skybox_clip_distance;
extern float Neb2_fog_clip_distance;

extern float Neb2_fog_visibility_trail;
extern float Neb2_fog_visibility_thruster;
extern float Neb2_fog_visibility_weapon;
extern float Neb2_fog_visibility_shield;
extern float Neb2_fog_visibility_glowpoint;
extern float Neb2_fog_visibility_beam_const;
extern float Neb2_fog_visibility_beam_scaled_factor;
extern float Neb2_fog_visibility_particle_const;
extern float Neb2_fog_visibility_particle_scaled_factor;
extern float Neb2_fog_visibility_shockwave;
extern float Neb2_fog_visibility_fireball_const;
extern float Neb2_fog_visibility_fireball_scaled_factor;

extern std::unique_ptr<ubyte[]> Neb2_poof_flags;

// pof texture filenames
extern SCP_vector<SCP_string> Neb2_bitmap_filenames;

// texture to use for this level
extern char Neb2_texture_name[MAX_FILENAME_LEN];

typedef struct poof_info {
	char name[NAME_LENGTH];
	char bitmap_filename[MAX_FILENAME_LEN];
	generic_anim bitmap;
	::util::ParsedRandomFloatRange scale;
	float density;						 // poofs per square meter; can get *really* small but vague approximation is ok at those levels
	::util::ParsedRandomFloatRange rotation;
	float view_dist;
	::util::ParsedRandomFloatRange alpha;
	vec3d alignment;

	// These values are dynamic, unlike the above and can change during a mission.
	// They are used for fading poof types in and out via sexp
	TIMESTAMP fade_start;			// when the fade began
	int fade_duration;		// the length of the fade in milliseconds
	bool fade_in;			// true if fading the poof type in, false if fading out
	float fade_multiplier;	// the current multiplier for a poof's alpha transparency used to render the poofs of this type

	poof_info() : 
		scale(::util::UniformFloatRange(175.f)),
		rotation(::util::UniformFloatRange(-3.7f, 3.7f)),
		alpha(::util::UniformFloatRange(0.8f))
	{
		bitmap_filename[0] = '\0';
		generic_anim_init(&bitmap);
		density = 1 / (110.f * 110.f * 110.f);
		view_dist = 250.f;
		fade_start = TIMESTAMP::invalid();
		fade_duration = -1;
		fade_in = true;
		fade_multiplier = -1.0f;
		alignment = vmd_zero_vector;
	}
} poof_info;

extern SCP_vector<poof_info> Poof_info;

// the color of the fog/background
extern ubyte Neb2_fog_color[3];

// nebula poofs
typedef struct poof {
	vec3d	pt;				// point in space
	size_t		poof_info_index;
	float		radius;
	vec3d		up_vec;			// to keep track of the poofs rotation
								// must be the full vector instead of an angle to prevent parallel transport when looking around
	float		rot_speed;		// rotation speed, deg/sec
	float		flash;			// lightning flash
	float		alpha;			// base amount of alpha to start with
	float		anim_time;		// how far along the animation is
} poof;

extern SCP_vector<poof> Neb2_poofs;

// nebula detail level
typedef struct neb2_detail {
	float max_alpha_glide;		// max alpha for this detail level in Glide
	float max_alpha_d3d;		// max alpha for this detail level in D3d
	float break_alpha;			// break alpha (below which, poofs don't draw). this affects the speed and visual quality a lot
	float cube_dim;				// total dimension of player poof cube
	float cube_inner;			// inner radius of the player poof cube
	float cube_outer;			// outer radius of the player pood cube
	float prad;					// radius of the poofs
	float wj, hj, dj;			// width, height, depth jittering. best left at 1.0
} neb2_detail;


// --------------------------------------------------------------------------------------------------------
// NEBULA FUNCTIONS
//

// neb2 stuff (specific nebula densities) -----------------------------------

// initialize neb2 stuff at game startup
void neb2_init();

// set poof bits using a list of poof names
void neb2_set_poof_bits(const SCP_vector<SCP_string>& list);

//init neb stuff  - WMC
void neb2_level_init();

void neb2_pre_level_init();

// get the fog values of a mission that does not set them
void neb2_get_default_fog(float *near_distance, float *visibility_1000m, float *skybox_clip_distance, float *clip_distance);

// calculate the modern fog values from the legacy fog multipliers
void neb2_convert_legacy_fog(float near_mult, float far_mult, float *near_distance, float *visibility_1000m, float *skybox_clip_distance, float *clip_distance);

// initialize nebula stuff - call from game_post_level_init(), so the mission has been loaded
void neb2_post_level_init(bool fog_color_override);

// helper function, used in above and in FRED
void neb2_generate_fog_color(const char *fog_color_palette, ubyte fog_color[]);

// shutdown nebula stuff
void neb2_level_close();

// call before beginning all rendering
void neb2_render_setup(camid cid);

// turns a poof on or off
void neb2_toggle_poof(int poof_idx, bool enabling);
void neb2_toggle_poof_finalize();	// must be called after all poofs have been toggled

// fades poofs
void neb2_fade_poof(int poof_idx, int time, bool type);

/**
 * @brief Fades the whole nebula (fog, poofs and background color) in or out, switching it on at the start of a fade in
 * and off at the end of a fade out. A fade that is already running continues from where it is.
 * @param[in] fade_in True to fade in, false to fade out
 * @param[in] time Length of the fade in milliseconds; 0 switches at once
 * @param[in] range Sensor range for a fade in; 0 for the default, or for no change if the nebula is already on
 */
void neb2_start_fade(bool fade_in, int time, float range);

// drops any fade of the whole nebula, leaving the nebula at full strength if it is on
void neb2_cancel_fade();

// call once per simulation frame
void neb2_fade_frame();

bool neb2_is_fading();

// how much of the nebula is there, from 0 to 1; always 1 unless the whole nebula is fading
float neb2_get_fade_amount();

// render the player nebula
void neb2_render_poofs();

struct neb2_poof_type_stats {
	SCP_string name;
	size_t drawn = 0;
	float layers = 0.0f; // the mean number of poofs of this type that are drawn on a pixel
};

struct neb2_poof_stats {
	bool valid = false; // false if no poofs were rendered since the stats were last taken
	size_t total = 0;
	size_t drawn = 0;
	size_t skipped_invisible = 0; // in front of the camera, but too weak to change a pixel
	float layers = 0.0f;          // the mean number of poofs that are drawn on a pixel
	SCP_vector<neb2_poof_type_stats> types;
};

/**
 * @brief Gets the stats of the last poof render and clears them
 *
 * The engine collects these stats only while frame profiling is active.
 */
neb2_poof_stats neb2_take_poof_stats();

// get adjusted near and far fog values (allows mission-specific fog adjustments)
void neb2_get_adjusted_fog_values(float *fnear, float *fdensity = nullptr);

// how much of the stars, background bitmaps and empty sky to show during a fade (0 to 1), on top of what the fog pass does
float neb2_get_fade_background_alpha();

// the distance the skybox is fogged at; during a fade this brings the skybox in or out at the pace of the fade
float neb2_get_fog_skybox_clip_distance();

// given a position, returns 0 - 1 the fog visibility of that position, 0 = completely obscured
// distance_mult will multiply the result, use for things that can be obscured but can 'shine through' the nebula more than normal
// Don't use unless you know what you're doing. Use nebula_handle_alpha instead.
float neb2_get_fog_visibility (const vec3d* pos, float distance_mult);

// should we not render this object because its obscured by the nebula?
int neb2_skip_render(object *objp, float z_depth);

// extend LOD 
float neb2_get_lod_scale(int objnum);

// fogging stuff --------------------------------------------------

void neb2_get_fog_color(ubyte *r, ubyte *g, ubyte *b);

// given a position, multiplies alpha by 0 - 1 based on the visibility of Fullneb2 / Volumetric Fogging if shown in the mission
// distance_mult will multiply the result, use for things that can be obscured but can 'shine through' the nebula more than normal
// returns true if a nebula is shown that could have influence
bool nebula_handle_alpha(float& alpha, const vec3d* pos, float distance_mult);

#endif
