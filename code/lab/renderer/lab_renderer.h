#pragma once

#include "globalincs/pstypes.h"
#include "globalincs/flagset.h"
#include "graphics/2d.h"
#include "graphics/shadows.h"
#include "graphics/ssao.h"
#include "lighting/lighting_profiles.h"
#include "camera/camera.h"
#include "cmdline/cmdline.h"
#include "lab/renderer/lab_cameras.h"
#include "globalincs/systemvars.h"
#include "starfield/starfield.h"
#include "graphics/light.h"
#include "graphics/post_processing.h"
#include "globalincs/alphacolors.h"

FLAG_LIST(LabRenderFlag) {
	ModelRotationEnabled,
	ShowInsignia,
	ShowDamageLightning,
	MoveSubsystems,
	HidePostProcessing,
	NoDiffuseMap,
	NoGlowMap,
	NoSpecularMap,
	NoReflectMap,
	NoEnvMap,
	NoNormalMap,
	NoHeightMap,
	NoAOMap,
	NoMiscMap,
	NoGlowpoints,
	NoLighting,
	ShowWireframe,
	ShowFullDetail,
	ShowThrusters,
	ShowWeapons,
	ShowEmissiveLighting,
	ShowAfterburners,
	TimeStopped,
	NoParticles,
	UseOrthographicProjection,

	NUM_VALUES
};

enum class TextureQuality {
	Minimum = 0,
	Low,
	Medium,
	High,
	Maximum
};

enum class TextureChannel {
	DiffuseRed,
	DiffuseGreen,
	DiffuseBlue,
	GlowRed,
	GlowGreen,
	GlowBlue,
	SpecularRed,
	SpecularGreen,
	SpecularBlue,
	SpecularGloss
};

enum class TextureOverride {
	Diffuse,
	Glow,
	Specular
};


namespace ltp = lighting_profiles;

struct gfx_options {
	int bloom_level;
	float ambient_factor;
	float light_factor;
	float emissive_factor;
	float exposure_level;
	ltp::piecewise_power_curve_values ppcv;
	AntiAliasMode aa_mode;
	ltp::TonemapperAlgorithm tonemapper;
};

constexpr auto LAB_MISSION_NONE_STRING = "None";
constexpr auto LAB_TEAM_COLOR_NONE = "<none>";

class LabRenderer {
public:
	LabRenderer() {
		bloomLevel = gr_bloom_intensity();
		textureQuality = TextureQuality::Maximum;
		cameraDistance = 100.0f;
		currentTeamColor = LAB_TEAM_COLOR_NONE;
		useBackground(LAB_MISSION_NONE_STRING);

		labCamera.reset(new OrbitCamera());

		Viewer_mode |= VM_FREECAMERA;

		Motion_debris_override = true;
		Lightshafts_override = false;
		Lightshafts_forced = false;
		Num_stars = 0;

		gr_set_clear_color(0, 0, 0);
	}

	void onFrame(float frametime);

	static void close() {
		Viewer_mode &= ~VM_FREECAMERA;

		// Without this, the fog also shows on the models in the tech room
		closeNebula();
	}

	void useBackground(const SCP_string& mission_name);

	SCP_string currentMissionBackground;

	// Turns the full nebula on or off for any background. The fog, poof and storm settings do not change.
	static void setFullNebula(bool enabled);


	static void setAAMode(AntiAliasMode mode) {
		Gr_aa_mode = mode;

		Motion_debris_override = false;
	}

	// Session-only override, same as setAAMode -- does not touch the persisted
	// Shadow Method option. Only meaningful when the caller has already checked
	// gr_is_capable(CAPABILITY_RAYTRACED_SHADOWS).
	static void setShadowRenderMethod(ShadowRenderMethod method) {
		Shadow_render_method = method;
	}

	// Session-only override, same as setShadowRenderMethod -- does not touch the
	// persisted Raytraced Shadow Quality option. Safe to change at any time: the
	// only thing it gates is whether local lights are picked as shadow casters
	// while filling the light uniforms, which happens fresh every frame, so
	// nothing has to be rebuilt for the switch to take effect.
	static void setRtShadowQuality(RTShadowQuality quality) {
		Rt_shadow_quality = quality;
	}

	// Session-only override, same as setShadowRenderMethod -- does not touch the
	// persisted Max Raytraced Shadow Lights option.
	static void setMaxRtShadowLights(int count) {
		Max_rt_shadow_lights = count;
	}

	// Session-only override, same as setMaxRtShadowLights -- does not touch the persisted
	// Max Raytraced Local Shadow Lights option. Only consulted at RTShadowQuality::High.
	static void setMaxRtShadowLocalLights(int count) {
		Max_rt_shadow_local_lights = count;
	}

	// Session-only overrides, same as setMaxRtShadowLights -- do not touch the
	// persisted Min/Max Raytraced Shadow Bias options. See Rt_shadow_bias_min/max
	// in shadows.h.
	static void setRtShadowBiasMin(float bias) {
		Rt_shadow_bias_min = bias;
	}

	static void setRtShadowBiasMax(float bias) {
		Rt_shadow_bias_max = bias;
	}

	// Ray count normally follows Shadow_quality (see shadows_rt_sample_count()), which is
	// fixed at startup because the shadow map is sized then. The ray count isn't, so the
	// lab can sweep it live through this session-only override. See
	// Rt_shadow_samples_override in shadows.h.
	static void setRtShadowSamples(int samples) {
		Rt_shadow_samples_override = samples;
	}

	// Session-only override of every sun's $SunAngularSize (degrees of apparent
	// diameter); pass a negative value to return to the stars.tbl values. See
	// Sun_angular_size_override in starfield.h.
	static void setSunAngularSizeOverride(float degrees) {
		Sun_angular_size_override = degrees;
	}

	// Session-only override, same as setRtShadowSamples -- does not touch the persisted
	// Screen-Space Ambient Occlusion option. See Ssao_samples in ssao.h.
	static void setSsaoSamples(int samples) {
		Ssao_samples = samples;
	}

	// Session-only change of the SSAO test settings. See Ssao_settings in ssao.h.
	static void setSsaoSettings(const ssao_settings& settings) {
		Ssao_settings = settings;
	}

	// Session-only override, same as setRtShadowSamples -- does not touch the persisted
	// Shadow Contact Hardening option. See Shadow_contact_hardening_enabled in shadows.h.
	static void setShadowContactHardening(bool enabled) {
		Shadow_contact_hardening_enabled = enabled;
	}

	static void setTonemapper(ltp::TonemapperAlgorithm mode) {
		ltp::lab_set_tonemapper(mode);
	}

	void useNextTeamColorPreset() {
		if (!Team_Colors.empty()) {
			auto color_itr = Team_Colors.find(currentTeamColor);
			auto penultimate = Team_Colors.end();
			penultimate--;

			if (color_itr == Team_Colors.end()) {	// not found
				color_itr = Team_Colors.begin();
			} else if (color_itr == penultimate) {
				color_itr = Team_Colors.begin();
			} else {
				color_itr++;
			}
			currentTeamColor = color_itr->first;
		}
	}

	void usePreviousTeamColorPreset() {
		if (!Team_Colors.empty()) {
			auto color_itr = Team_Colors.find(currentTeamColor);
			auto penultimate = Team_Colors.end();
			penultimate--;

			if (color_itr == Team_Colors.end()) {	// not found
				color_itr = Team_Colors.begin();
			} else if (color_itr == Team_Colors.begin()) {
				color_itr = penultimate;
			} else {
				color_itr--;
			}
			currentTeamColor = color_itr->first;
		}
	}

	void setTeamColor(SCP_string teamColor) {
		currentTeamColor = std::move(teamColor);
	}

	SCP_string getCurrentTeamColor()
	{
		return currentTeamColor;
	}

	void resetView();

	void setRenderFlag(LabRenderFlag flag, bool value) { renderFlags.set(flag, value); }
	void setShowOrientationWidget(bool value) { showOrientationWidget = value; }
	bool getShowOrientationWidget() const { return showOrientationWidget; }

	// Hides all lab windows and the text and widget overlays. The state of each window does not change.
	void setUiHidden(bool value) { uiHidden = value; }
	bool getUiHidden() const { return uiHidden; }

	// True if the widget is on the screen and can receive mouse input
	bool isOrientationWidgetVisible() const { return showOrientationWidget && !uiHidden; }

	static float setAmbientFactor(float factor) { 
		ltp::lab_set_ambient(factor);
		return factor; 
	}

	static float setLightFactor(float factor) {
		ltp::lab_set_light(factor);
		return factor; 
	}

	static float setEmissiveFactor(float factor) { 
		ltp::lab_set_emissive(factor);
		return factor; 
	}

	int setBloomLevel(int level) { 
		bloomLevel = level; 
		gr_set_bloom_intensity(level);
		return level; 
	}

	float setExposureLevel(float level) {
		exposureLevel = level;
		ltp::lab_set_exposure(level);
		return level;
	}
	
	static void setPPCValues(ltp::piecewise_power_curve_values ppcv) {
		ltp::lab_set_ppc(ppcv);
	}

	void setTextureQuality(TextureQuality quality) { textureQuality = quality; }
	TextureQuality getTextureQuality()
	{
		return textureQuality;
	}

	void setTextureOverride(TextureOverride, bool) {};

	void resetTextureOverride() {};

	void resetGraphicsSettings(gfx_options settings);

	std::unique_ptr<LabCamera> &getCurrentCamera();
	void setCurrentCamera(std::unique_ptr<LabCamera> &newcam);

private:
	flagset<LabRenderFlag> renderFlags;
	int bloomLevel;
	float exposureLevel;
	TextureQuality textureQuality;
	SCP_string currentTeamColor;

	std::unique_ptr<LabCamera> labCamera;
	bool showOrientationWidget = true;
	bool uiHidden = false;

	float cameraDistance;

	// Removes all nebula types and sets the nebula settings to their defaults
	static void closeNebula();

	void renderHud(float);
	void renderModel(float frametime);

};