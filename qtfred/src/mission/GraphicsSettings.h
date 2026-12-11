#pragma once

#include <graphics/2d.h>
#include <graphics/shadows.h>

namespace fso::fred {

/**
 * @brief qtFRED's Preferences > Graphics settings.
 *
 * Single owner of these values: the QSettings keys, their defaults, and the rules for when each
 * one can be applied all live here. Two very different callers need them -- management.cpp before
 * gr_init(), and EditorViewport once the editor is up -- and previously each read QSettings with
 * its own copy of the key strings and default values.
 *
 * The settings split by *when* they can take effect, which is what the two apply functions below
 * encode:
 *
 *  - applyLive() settings can be changed at any time and are re-applied whenever the user hits
 *    Apply in Preferences.
 *  - applyBeforeGrInit() settings are baked into GPU resources during gr_init() and cannot be
 *    changed afterwards, so they are read straight out of QSettings before the editor exists.
 *    Shadow quality is the sharpest example: shadow_cascade_params_init() only runs during
 *    gr_init(), and only if Shadow_quality is already non-Disabled, so setting it later leaves the
 *    cascade buffers unsized and crashes the next frame that renders shadows.
 */
struct GraphicsSettings {
	// Texture filtering and anisotropy reach the engine through the options system, whose defaults
	// are better informed than anything qtFRED could hardcode -- the user's existing config for
	// one, the hardware maximum for the other. Both therefore carry a sentinel meaning "the user
	// has not chosen one", and applyBeforeGrInit() overrides only once there is a real choice.
	static constexpr int NO_TEXTURE_FILTER_CHOICE = -1;
	static constexpr float NO_ANISOTROPY_CHOICE = 0.0f;

	/**
	 * @brief Run the viewport through the game's HDR scene-texture + post-processing pipeline.
	 *
	 * Off by default so missions keep looking exactly as they do today unless a user opts in.
	 * The AA is only visible in the viewport while this is on. The shadows, the contact hardening,
	 * the texture filter and the anisotropy apply also without post-processing. The gamma does not
	 * depend on it either, but OpenGL applies the gamma only in the -window_res mode, which qtFRED
	 * does not use. Thus the gamma has no visible effect on OpenGL.
	 */
	bool enablePostProcessing = false;

	ShadowQuality shadowQuality = ShadowQuality::Disabled;
	//! Size each shadow's penumbra from the distance to its occluder. Same default as the game.
	bool shadowContactHardening = true;
	AntiAliasMode aaMode = AntiAliasMode::None;

	// Like the sentinels above: false until the user selects a value in the dialog, or a saved value is
	// loaded. Without a choice, shadowQuality and aaMode only show the values of the engine
	// (-enable_shadows, -aa, or the $Shadow Quality Default: of a mod), and save() does not write them.
	// Then the command line and each mod keep their values.
	bool shadowQualityChosen = false;
	bool aaModeChosen = false;

	//! The range of the Gamma spin box in the Preferences dialog
	static constexpr float MIN_GAMMA = 0.1f;
	static constexpr float MAX_GAMMA = 5.0f;

	float gamma = 3.0f;  //!< matches the brightness qtFRED has always launched with

	int textureFilter = NO_TEXTURE_FILTER_CHOICE; //!< 0 = bilinear, 1 = trilinear
	float anisotropy = NO_ANISOTROPY_CHOICE;      //!< 1.0 = off, otherwise a power of two

	bool operator==(const GraphicsSettings& rhs) const;
	bool operator!=(const GraphicsSettings& rhs) const { return !(*this == rhs); }

	static GraphicsSettings load();
	void save() const;

	/**
	 * @brief Push the settings that can be changed without a restart into the engine.
	 */
	void applyLive() const;

	/**
	 * @brief Load and apply the settings that must be in place before gr_init() runs.
	 *
	 * The engine reads texture filtering and anisotropy through the options system, so those are
	 * pushed as in-memory-only overrides rather than written out -- qtFRED must never rewrite the
	 * config file the game reads its own graphics settings from.
	 *
	 * @return the settings that were loaded, so the caller can applyLive() them once gr_init() has
	 *         returned and there is a renderer to apply them to.
	 */
	static GraphicsSettings applyBeforeGrInit();
};

} // namespace fso::fred
