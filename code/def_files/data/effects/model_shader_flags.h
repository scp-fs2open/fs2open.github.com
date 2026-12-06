#ifdef MODEL_SDR_FLAG_MODE_CPP
#define SDR_FLAG(name, value, geoshader) constexpr int name = value;
#elif defined MODEL_SDR_FLAG_MODE_CPP_ARRAY
#define SDR_FLAG(name, value, geoshader) {SDR_TYPE_MODEL, geoshader, value, #name, {}, #name},
#elif defined MODEL_SDR_FLAG_MODE_GLSL
#define SDR_FLAG(name, value, geoshader) const int name = value;
#else
#error Make sure to properly define the usage mode for this file!
#endif

SDR_FLAG(MODEL_SDR_FLAG_LIGHT	      , (1 << 0) , false)
SDR_FLAG(MODEL_SDR_FLAG_DEFERRED      , (1 << 1) , false)
SDR_FLAG(MODEL_SDR_FLAG_HDR		      , (1 << 2) , false)
SDR_FLAG(MODEL_SDR_FLAG_DIFFUSE	      , (1 << 3) , false)
SDR_FLAG(MODEL_SDR_FLAG_GLOW	      , (1 << 4) , false)
SDR_FLAG(MODEL_SDR_FLAG_SPEC	      , (1 << 5) , false)
SDR_FLAG(MODEL_SDR_FLAG_NORMAL	      , (1 << 6) , false)
SDR_FLAG(MODEL_SDR_FLAG_AMBIENT	      , (1 << 7) , false)
SDR_FLAG(MODEL_SDR_FLAG_MISC	      , (1 << 8) , false)
SDR_FLAG(MODEL_SDR_FLAG_TEAMCOLOR     , (1 << 9), false)
SDR_FLAG(MODEL_SDR_FLAG_FOG		      , (1 << 10), false)
SDR_FLAG(MODEL_SDR_FLAG_TRANSFORM     , (1 << 11), false)
SDR_FLAG(MODEL_SDR_FLAG_SHADOWS	      , (1 << 12), false)
SDR_FLAG(MODEL_SDR_FLAG_THRUSTER      , (1 << 13), false)
SDR_FLAG(MODEL_SDR_FLAG_ALPHA_MULT    , (1 << 14), false)
#ifndef MODEL_SDR_FLAG_MODE_GLSL
#ifndef MODEL_SDR_FLAG_MODE_CPP_ARRAY
// A genuine compile-time flag even for large shaders: only skinned vertex layouts
// provide the extra bone inputs. The variant table also declares those inputs.
SDR_FLAG(MODEL_SDR_FLAG_SKINNING      , (1 << 15), false)
#endif

//The following ones are used ONLY as compile-time flags, but they still need to be defined here to ensure no conflict occurs
//But since these are checked with ifdefs even for the large shader, they must never be available in GLSL mode
SDR_FLAG(MODEL_SDR_FLAG_THICK_OUTLINES, (1 << 16), true)

// Like MODEL_SDR_FLAG_THICK_OUTLINES above, this must stay a genuine compile-time
// ifdef check (not the runtime flag-branch macros used for ordinary MODEL_SDR_FLAG_*
// bits): the GL_EXT_ray_query extension and its types must not appear at all in a
// shader compiled for hardware that doesn't support it, so the usage can't be left
// in the code and skipped via a runtime `flags` branch the way large-shader mode
// handles the ordinary bits.
SDR_FLAG(MODEL_SDR_FLAG_RT_SHADOWS    , (1 << 17), true)

#endif