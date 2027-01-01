#include "bmpman/bmpman.h"
#include "io/timer.h"
#include "math/curve.h"
#include "mission/missionparse.h"
#include "missioneditor/sexp_tree_model.h"
#include "model/modelmaterial.h"
#include "osapi/dialogs.h"
#include "parse/sexp.h"
#include "scripting/ade_args.h"
#include "scripting/api/objs/modelinstance.h"
#include "scripting/api/objs/texture.h"
#include "ship/ship.h"
#include "starfield/starfield.h"
#include "util/test_util.h"

// this header must be last, because it makes the name "scripting" ambiguous
#include "scripting/ScriptingTestFixture.h"

extern polymodel* Polygon_models[MAX_POLYGON_MODELS];

namespace {

// Timestamps change only at the start of a frame
void advanceTime(float seconds)
{
	timestamp_adjust_seconds(seconds, TIMER_DIRECTION::FORWARD);
	timer_start_frame();
}

// Makes an instance of a model that has one texture and no submodels
class ModelInstanceTexturesTest : public test::scripting::ScriptingTestFixture {
  public:
	ModelInstanceTexturesTest() : test::scripting::ScriptingTestFixture(INIT_CFILE | INIT_GRAPHICS)
	{
		pushModDir("model_instance");
	}

  protected:
	std::unique_ptr<polymodel> _model;
	int _instance = -1;

	void SetUp() override
	{
		ScriptingTestFixture::SetUp();

		_model = std::make_unique<polymodel>();
		_model->id = 0;
		_model->n_textures = 1;
		_model->maps[0].name = "hull";
		_model->maps[0].mat_name = "hull";
		ASSERT_EQ(Polygon_models[0], nullptr);
		Polygon_models[0] = _model.get();
		_instance = model_create_instance(-1, 0);

		// the model has a glow map
		_model->maps[0].textures[TM_GLOW_TYPE].LoadColor(vmd_y_vector);
		ASSERT_GE(_model->maps[0].textures[TM_GLOW_TYPE].GetTexture(), 0);

		curves_init();
		texture_material_init();
		init_sexp();
		// the time zero is not a valid start time
		advanceTime(10.0f);

		auto L = _state->GetLuaSession();
		::scripting::ade_set_args(L, "o", ::scripting::api::l_ModelInstance.Set(::scripting::api::modelinstance_h(_instance)));
		lua_setglobal(L, "instance");
		eval("hull = instance.TextureMaps[1]");
	}

	void TearDown() override
	{
		Curves.clear();
		Nmodel_instance_num = -1;
		Ship_registry.clear();
		Ship_registry_map.clear();
		Ships[0].model_instance_num = -1;
		Parse_objects.clear();
		Ship_info.clear();

		if (_instance >= 0)
			model_delete_instance(_instance);
		if (_model != nullptr) {
			_model->maps[0].PageOut(true);
			if (Polygon_models[0] == _model.get())
				Polygon_models[0] = nullptr;
		}

		ScriptingTestFixture::TearDown();
	}

	// Apply a material that has a diffuse color and a reflectance color, but no glow map
	model_texture_replace& applyMaterial() const
	{
		texture_material_def def;
		def.name = "test";
		def.maps[TM_BASE_TYPE].has_color = true;
		def.maps[TM_BASE_TYPE].color = vmd_x_vector;
		def.maps[TM_SPEC_GLOSS_TYPE].has_color = true;
		def.maps[TM_SPEC_GLOSS_TYPE].color = vmd_z_vector;

		auto pmi = model_get_instance(_instance);
		pmi->texture_replace = std::make_shared<model_texture_replace>();
		for (int type = 0; type < TM_NUM_TYPES; type++)
			texture_material_apply_slot(*pmi->texture_replace, 0, type, def);
		return *pmi->texture_replace;
	}

	// Get the animation time of the texture, for an object that is one minute old
	int animationTime() const
	{
		const auto& replace = model_get_instance(_instance)->texture_replace;
		return replace != nullptr ? replace->GetAnimationTime(0, OBJECT_TIME) : OBJECT_TIME;
	}

	// Get the color of a slot of the instance. Returns -1 for each value if the slot has no color.
	std::array<float, 4> slotColor(int type) const
	{
		vec3d rgb;
		float alpha;
		const auto& replace = model_get_instance(_instance)->texture_replace;
		if (replace == nullptr || !model_get_bitmap_color((*replace)[type], &rgb, &alpha))
			return { -1.0f, -1.0f, -1.0f, -1.0f };
		return { rgb.xyz.x, rgb.xyz.y, rgb.xyz.z, alpha };
	}

	// Get the scalar of the replaced diffuse map, as the renderer does
	float baseScalar() const
	{
		const auto& replace = *model_get_instance(_instance)->texture_replace;
		return replace.scalars[TM_BASE_TYPE].Evaluate(animationTime(), replace.animation_triggered[0]);
	}

	static constexpr int OBJECT_TIME = 60000;

	void eval(const char* code)
	{
		if (!_state->EvalString(code, code))
			FAIL() << lua_tostring(_state->GetLuaSession(), -1);
	}
};

} // namespace

TEST_F(ModelInstanceTexturesTest, removed_map_reads_as_invisible)
{
	// without a replacement, the read gives the map of the model
	eval("assert(instance.Textures[2]:isValid())");

	auto& replace = applyMaterial();
	ASSERT_EQ(replace[TM_GLOW_TYPE], REPLACE_WITH_INVISIBLE);
	eval("assert(instance.Textures[1]:isValid())");
	eval("assert(instance.Textures[2]:isInvisible())");
	eval("assert(instance.TextureMaps[1].GlowMap:isInvisible())");
}

TEST_F(ModelInstanceTexturesTest, reset_to_model_removes_settings)
{
	eval("assert(hull:setGlow(2.5))");
	eval("assert(hull:setPattern('Glow', 'az', 1))");
	eval("assert(hull:triggerAnimation())");
	eval("assert(instance.TextureMaps[1]:resetToModel())");

	const auto& replace = *model_get_instance(_instance)->texture_replace;
	EXPECT_EQ(replace[TM_GLOW_TYPE], -1);
	EXPECT_FLOAT_EQ(replace.glow_params[TM_GLOW_TYPE].intensity, 1.5f);
	EXPECT_FALSE(replace.scalars[TM_GLOW_TYPE].IsActive());
	EXPECT_FALSE(replace.from_material[TM_GLOW_TYPE]);
	EXPECT_FALSE(replace.animation_triggered[TM_GLOW_TYPE]);
	EXPECT_EQ(animationTime(), OBJECT_TIME);
}

TEST_F(ModelInstanceTexturesTest, changed_model_texture_keeps_its_name)
{
	// a script can change the shared model, but the name still refers to the original texture
	eval("instance:getModel().TextureMaps[1].GlowMap = nil");
	EXPECT_LT(_model->maps[0].textures[TM_GLOW_TYPE].GetTexture(), 0);
	EXPECT_EQ(_model->maps[0].FindTexture("hull-glow"), -1);
	EXPECT_EQ(_model->maps[0].FindOriginalTexture("hull-glow"), TM_GLOW_TYPE);
	eval("assert(instance.TextureMaps['hull-glow'] == hull)");

	Ships[0].model_instance_num = _instance;
	ship_registry_entry entry("Alpha 1");
	entry.status = ShipStatus::PRESENT;
	entry.shipnum = 0;
	Ship_registry.push_back(entry);
	Ship_registry_map["Alpha 1"] = 0;
	run_sexp("( set-ship-material-glow !hull-glow! 200 100 !Alpha 1! )");
	EXPECT_FLOAT_EQ(model_get_instance(_instance)->texture_replace->glow_params[TM_GLOW_TYPE].intensity, 2.0f);
}

TEST_F(ModelInstanceTexturesTest, new_base_map_changes_one_slot)
{
	// both arrays have the same rules
	for (const char* code : { "instance.Textures[1] = plain", "hull.BaseMap = plain" }) {
		const auto& replace = applyMaterial();
		const int old_reflect = replace[TM_SPEC_GLOSS_TYPE];
		eval("assert(hull:setPattern('Diffuse', 'az', 1))");

		const int plain = model_create_color_bitmap(vmd_zero_vector);
		ASSERT_GE(plain, 0);
		auto L = _state->GetLuaSession();
		::scripting::ade_set_args(L, "o", ::scripting::api::l_Texture.Set(::scripting::api::texture_h(plain)));
		lua_setglobal(L, "plain");

		eval(code);
		EXPECT_EQ(replace[TM_BASE_TYPE], plain);
		EXPECT_EQ(replace.scalars[TM_BASE_TYPE].pattern, "az");
		EXPECT_EQ(replace[TM_GLOW_TYPE], REPLACE_WITH_INVISIBLE);
		EXPECT_EQ(replace[TM_SPEC_GLOSS_TYPE], old_reflect);

		// nil shows the map of the model again, without the settings
		eval("hull.BaseMap = nil");
		EXPECT_EQ(replace[TM_BASE_TYPE], -1);
		EXPECT_FALSE(replace.scalars[TM_BASE_TYPE].IsActive());
		EXPECT_EQ(replace[TM_SPEC_GLOSS_TYPE], old_reflect);
	}
}

TEST_F(ModelInstanceTexturesTest, new_map_keeps_settings_of_model)
{
	texture_glow_params glow;
	glow.intensity = 4.0f;
	_model->maps[0].textures[TM_GLOW_TYPE].SetGlowParams(glow);

	eval("hull.GlowMap = hull.GlowMap");
	const auto& replace = *model_get_instance(_instance)->texture_replace;
	EXPECT_GE(replace[TM_GLOW_TYPE], 0);
	EXPECT_FLOAT_EQ(replace.glow_params[TM_GLOW_TYPE].intensity, 4.0f);
}

TEST_F(ModelInstanceTexturesTest, new_glow_map_keeps_material)
{
	auto& replace = applyMaterial();
	const int plain = model_create_color_bitmap(vmd_zero_vector);
	ASSERT_GE(plain, 0);

	auto L = _state->GetLuaSession();
	::scripting::ade_set_args(L, "o", ::scripting::api::l_Texture.Set(::scripting::api::texture_h(plain)));
	lua_setglobal(L, "plain");

	eval("instance.Textures[2] = plain");
	EXPECT_EQ(replace[TM_GLOW_TYPE], plain);
	EXPECT_GE(replace[TM_BASE_TYPE], 0);
	EXPECT_GE(replace[TM_SPEC_GLOSS_TYPE], 0);
	EXPECT_TRUE(replace.from_material[TM_BASE_TYPE]);
}

TEST_F(ModelInstanceTexturesTest, lua_applies_material_by_name)
{
	eval("assert(hull:applyMaterial('pulse'))");

	auto& replace = *model_get_instance(_instance)->texture_replace;
	EXPECT_GE(replace[TM_BASE_TYPE], 0);
	EXPECT_EQ(replace[TM_GLOW_TYPE], REPLACE_WITH_INVISIBLE);
	EXPECT_FALSE(replace.scalars[TM_BASE_TYPE].loop);
	EXPECT_LT(animationTime(), 1000);

	// a standalone server loads a placeholder for each image, and the tests run in this mode
	const auto standalone = Is_standalone;
	Is_standalone = 0;
	const bool rejected = _state->EvalString("assert(not hull:applyMaterial('no_such_image'))", "test");
	Is_standalone = standalone;
	EXPECT_TRUE(rejected);
	EXPECT_GE(replace[TM_BASE_TYPE], 0);
	EXPECT_FALSE(replace.scalars[TM_BASE_TYPE].loop);
}

TEST_F(ModelInstanceTexturesTest, lua_triggers_animation)
{
	// the trigger also works on a material of the model, and it replaces no map
	EXPECT_EQ(animationTime(), OBJECT_TIME);
	eval("assert(hull:triggerAnimation())");
	EXPECT_LT(animationTime(), 1000);
	EXPECT_EQ((*model_get_instance(_instance)->texture_replace)[TM_BASE_TYPE], -1);

	advanceTime(5.0f);
	EXPECT_GE(animationTime(), 5000);
	eval("assert(hull:triggerAnimation())");
	EXPECT_LT(animationTime(), 1000);
}

TEST_F(ModelInstanceTexturesTest, skybox_sexp_triggers_animation)
{
	// without a skybox, the sexp does nothing
	run_sexp("( trigger-skybox-material-anim !hull! )");
	EXPECT_EQ(animationTime(), OBJECT_TIME);

	Nmodel_instance_num = _instance;
	run_sexp("( trigger-skybox-material-anim !hull! )");
	EXPECT_LT(animationTime(), 1000);
}

TEST_F(ModelInstanceTexturesTest, ship_sexp_triggers_animation)
{
	Ships[0].model_instance_num = _instance;
	ship_registry_entry entry("Alpha 1");
	entry.status = ShipStatus::PRESENT;
	entry.shipnum = 0;
	Ship_registry.push_back(entry);
	Ship_registry_map["Alpha 1"] = 0;

	run_sexp("( trigger-material-animation !hull! !Alpha 1! )");
	EXPECT_LT(animationTime(), 1000);

	// the material of a replacement starts immediately, and the trigger starts it again with the original name
	run_sexp("( replace-texture !hull! !pulse! !Alpha 1! )");
	advanceTime(5.0f);
	EXPECT_GE(animationTime(), 5000);
	run_sexp("( trigger-material-animation !hull! !Alpha 1! )");
	EXPECT_LT(animationTime(), 1000);
	EXPECT_FALSE(model_get_instance(_instance)->texture_replace->scalars[TM_BASE_TYPE].loop);
}

TEST_F(ModelInstanceTexturesTest, material_without_autostart_waits_for_trigger)
{
	// the pattern goes from 'a' to 'm' in 1.2 seconds, and then it holds 'm'
	eval("assert(hull:applyMaterial('pulse_wait'))");
	EXPECT_FALSE(model_get_instance(_instance)->texture_replace->scalars[TM_BASE_TYPE].autostart);
	EXPECT_FLOAT_EQ(baseScalar(), 0.0f);
	advanceTime(5.0f);
	EXPECT_FLOAT_EQ(baseScalar(), 0.0f);

	eval("assert(hull:triggerAnimation())");
	advanceTime(5.0f);
	EXPECT_FLOAT_EQ(baseScalar(), 1.0f);

	// a new application of the material waits again
	eval("assert(hull:applyMaterial('pulse_wait'))");
	advanceTime(5.0f);
	EXPECT_FLOAT_EQ(baseScalar(), 0.0f);

	// a material with autostart does not wait
	eval("assert(hull:applyMaterial('pulse'))");
	advanceTime(5.0f);
	EXPECT_FLOAT_EQ(baseScalar(), 1.0f);
}

TEST_F(ModelInstanceTexturesTest, lua_changes_material_of_one_instance)
{
	using Color = std::array<float, 4>;
	const int other = model_create_instance(-1, 0);

	// a change of the settings keeps the map of the model
	eval("assert(hull:setGlow(2.5))");
	const auto& replace = *model_get_instance(_instance)->texture_replace;
	EXPECT_EQ(slotColor(TM_GLOW_TYPE), (Color{ 0.0f, 1.0f, 0.0f, 1.0f }));
	EXPECT_FLOAT_EQ(replace.glow_params[TM_GLOW_TYPE].intensity, 2.5f);
	EXPECT_FLOAT_EQ(replace.glow_params[TM_GLOW_TYPE].srgb_multiplier, 3.0f);

	// a new color keeps the settings, and the other slots do not change
	eval("assert(hull:setColor('glow', 1, 0, 0))");
	EXPECT_EQ(slotColor(TM_GLOW_TYPE), (Color{ 1.0f, 0.0f, 0.0f, 1.0f }));
	EXPECT_FLOAT_EQ(replace.glow_params[TM_GLOW_TYPE].intensity, 2.5f);
	EXPECT_EQ(replace[TM_BASE_TYPE], -1);
	EXPECT_EQ(replace[TM_SPEC_GLOSS_TYPE], -1);

	// the alpha is the opacity or the gloss
	eval("assert(hull:setColor('Diffuse', 1, 1, 1, 0.2))");
	EXPECT_TRUE(model_is_transparent_color(replace[TM_BASE_TYPE]));
	eval("assert(hull:setColor('Reflect', 1, 1, 1))");
	EXPECT_FLOAT_EQ(slotColor(TM_SPEC_GLOSS_TYPE)[3], 0.6f);

	eval("hull.GlowMap = gr.loadTexture('invisible')");
	EXPECT_EQ(replace[TM_GLOW_TYPE], REPLACE_WITH_INVISIBLE);

	// the model and the other instance do not change
	vec3d rgb;
	ASSERT_TRUE(model_get_bitmap_color(_model->maps[0].textures[TM_GLOW_TYPE].GetTexture(), &rgb));
	EXPECT_FLOAT_EQ(rgb.xyz.y, 1.0f);
	EXPECT_FLOAT_EQ(_model->maps[0].textures[TM_GLOW_TYPE].GetGlowParams().intensity, 1.5f);
	EXPECT_EQ(model_get_instance(other)->texture_replace, nullptr);
	model_delete_instance(other);
}

TEST_F(ModelInstanceTexturesTest, lua_changes_pattern)
{
	eval("assert(hull:applyMaterial('pulse'))");
	advanceTime(5.0f);
	EXPECT_FLOAT_EQ(baseScalar(), 1.0f);

	// the new pattern starts now, and the patterns of the other slots do not start again
	const auto& replace = *model_get_instance(_instance)->texture_replace;
	eval("assert(hull:setPattern('Diffuse', 'AZ', 1, false))");
	EXPECT_EQ(replace.scalars[TM_BASE_TYPE].pattern, "az");
	EXPECT_TRUE(replace.scalars[TM_BASE_TYPE].autostart);
	EXPECT_FLOAT_EQ(baseScalar(), 0.0f);
	EXPECT_GE(replace.GetAnimationTime(TM_GLOW_TYPE, 0), 5000);

	eval("assert(hull:setPattern('Diffuse', 'mz', 1, false, false))");
	advanceTime(5.0f);
	EXPECT_FLOAT_EQ(baseScalar(), 1.0f);
	eval("assert(hull:triggerAnimation())");
	advanceTime(5.0f);
	EXPECT_GT(baseScalar(), 2.0f);

	// a pattern replaces a curve, because a slot cannot have both
	eval("assert(hull:setCurve('Diffuse', 'EaseInQuad'))");
	eval("assert(hull:setPattern('Diffuse', 'mz'))");
	EXPECT_FALSE(replace.scalars[TM_BASE_TYPE].IsCurve());
	EXPECT_EQ(replace.scalars[TM_BASE_TYPE].pattern, "mz");

	eval("assert(hull:setPattern('Diffuse', ''))");
	EXPECT_FALSE(replace.scalars[TM_BASE_TYPE].IsActive());
	EXPECT_TRUE(slotColor(TM_BASE_TYPE)[0] == 1.0f);
}

TEST_F(ModelInstanceTexturesTest, lua_changes_curve)
{
	eval("assert(hull:applyMaterial('pulse'))");
	advanceTime(5.0f);

	// the curve replaces the pattern and starts now
	const auto& replace = *model_get_instance(_instance)->texture_replace;
	const auto& scalar = replace.scalars[TM_BASE_TYPE];
	eval("assert(hull:setCurve('Diffuse', 'EaseInQuad', 10, false))");
	EXPECT_EQ(scalar.curve, curve_get_by_name("EaseInQuad"));
	EXPECT_TRUE(scalar.pattern.empty());
	EXPECT_TRUE(scalar.autostart);
	EXPECT_FLOAT_EQ(baseScalar(), 0.0f);
	advanceTime(5.0f);
	EXPECT_NEAR(baseScalar(), 0.25f, 0.01f);
	advanceTime(10.0f);
	EXPECT_FLOAT_EQ(baseScalar(), 1.0f);

	// without autostart, the curve waits for the trigger
	eval("assert(hull:setCurve('Diffuse', 'EaseInQuad', 1, false, false))");
	advanceTime(5.0f);
	EXPECT_FLOAT_EQ(baseScalar(), 0.0f);
	eval("assert(hull:triggerAnimation())");
	advanceTime(5.0f);
	EXPECT_FLOAT_EQ(baseScalar(), 1.0f);

	// an invalid change keeps the old curve
	eval("assert(not hull:setCurve('Diffuse', 'NoSuchCurve'))");
	eval("assert(not hull:setCurve('Diffuse', 'EaseOutQuad', 0))");
	eval("assert(not hull:setCurve('Diffuse', 'EaseOutQuad', 1/0))");
	eval("assert(not hull:setCurve('NoSlot', 'EaseOutQuad'))");
	EXPECT_EQ(scalar.curve, curve_get_by_name("EaseInQuad"));

	eval("assert(hull:setCurve('Diffuse', ''))");
	EXPECT_FALSE(scalar.IsActive());
}

TEST_F(ModelInstanceTexturesTest, invalid_change_changes_nothing)
{
	eval("assert(not hull:setColor(0, 1, 0, 0))");
	eval("assert(not hull:setColor(9, 1, 0, 0))");
	eval("assert(not hull:setColor('NoSlot', 1, 0, 0))");
	eval("assert(not hull:setColor('Normal', 0.5, 0.5, 1))");
	eval("assert(not hull:setPattern('Glow', 'a1'))");
	eval("assert(not hull:setPattern('Glow', 'az', 0))");

	// values that are not finite
	eval("assert(not hull:setGlow(0/0))");
	eval("assert(not hull:setGlow(1, 1/0))");
	eval("assert(not hull:setColor('Glow', 0/0, 0, 0))");
	eval("assert(not hull:setColor('Diffuse', 1, 0, 0, 1/0))");
	eval("assert(not hull:setPattern('Glow', 'az', 1/0))");

	EXPECT_EQ(model_get_instance(_instance)->texture_replace, nullptr);
}

TEST_F(ModelInstanceTexturesTest, change_frees_old_color)
{
	eval("assert(hull:setColor('Glow', 1, 0, 0))");
	const auto& replace = *model_get_instance(_instance)->texture_replace;
	const int old_handle = replace[TM_GLOW_TYPE];
	eval("assert(hull:setColor('Glow', 0, 0, 1))");
	ASSERT_NE(replace[TM_GLOW_TYPE], old_handle);
	// queued draws can still use the old color until the end of the frame
	EXPECT_TRUE(model_get_bitmap_color(old_handle));
	bm_flush_deferred_releases();
	EXPECT_FALSE(bm_is_valid(old_handle));
}

TEST_F(ModelInstanceTexturesTest, plain_replacement_removes_changes)
{
	eval("assert(hull:setColor('Glow', 1, 0, 0))");
	auto& replace = *model_get_instance(_instance)->texture_replace;
	const int plain = model_create_color_bitmap(vmd_zero_vector);
	texture_material_apply_replacement(replace, 0, TM_BASE_TYPE, "hull", plain);
	EXPECT_EQ(replace[TM_GLOW_TYPE], -1);
}

TEST_F(ModelInstanceTexturesTest, sexps_change_material_of_present_ship)
{
	using Color = std::array<float, 4>;
	Ships[0].model_instance_num = _instance;
	ship_registry_entry entry("Alpha 1");
	entry.status = ShipStatus::PRESENT;
	entry.shipnum = 0;
	Ship_registry.push_back(entry);
	Ship_registry_map["Alpha 1"] = 0;

	run_sexp("( set-ship-material-color !hull! !Reflect! 255 0 255 51 !Alpha 1! )");
	EXPECT_EQ(slotColor(TM_SPEC_GLOSS_TYPE), (Color{ 1.0f, 0.0f, 1.0f, 0.2f }));

	run_sexp("( set-ship-material-scalar !hull! !Reflect! !AZ! 10 ( false ) ( false ) !Alpha 1! )");
	const auto& replace = *model_get_instance(_instance)->texture_replace;
	const auto& scalar = replace.scalars[TM_SPEC_GLOSS_TYPE];
	EXPECT_EQ(scalar.pattern, "az");
	EXPECT_FLOAT_EQ(scalar.fps, 10.0f);
	EXPECT_FALSE(scalar.loop);
	EXPECT_FALSE(scalar.autostart);
	run_sexp("( set-ship-material-scalar !hull! !Reflect! !<none>! 60 ( true ) ( true ) !Alpha 1! )");
	EXPECT_FALSE(scalar.IsActive());

	// a curve replaces a pattern, and a pattern replaces a curve
	run_sexp("( set-ship-material-scalar !hull! !Reflect! !az! 10 ( true ) ( true ) !Alpha 1! )");
	run_sexp("( set-ship-material-curve !hull! !Reflect! !EaseInQuad! 2500 ( false ) ( false ) !Alpha 1! )");
	EXPECT_EQ(scalar.curve, curve_get_by_name("EaseInQuad"));
	EXPECT_TRUE(scalar.pattern.empty());
	EXPECT_FLOAT_EQ(scalar.duration, 2.5f);
	EXPECT_FALSE(scalar.loop);
	EXPECT_FALSE(scalar.autostart);
	run_sexp("( set-ship-material-scalar !hull! !Reflect! !az! 10 ( true ) ( true ) !Alpha 1! )");
	EXPECT_FALSE(scalar.IsCurve());
	EXPECT_EQ(scalar.pattern, "az");
	run_sexp("( set-ship-material-curve !hull! !Reflect! !<none>! 1000 ( true ) ( true ) !Alpha 1! )");
	EXPECT_FALSE(scalar.IsActive());

	run_sexp("( set-ship-material-glow !hull! 200 100 !Alpha 1! )");
	EXPECT_FLOAT_EQ(replace.glow_params[TM_GLOW_TYPE].intensity, 2.0f);
	EXPECT_FLOAT_EQ(replace.glow_params[TM_GLOW_TYPE].srgb_multiplier, 1.0f);

	run_sexp("( set-ship-material-map !hull! !Glow! !invisible! !Alpha 1! )");
	EXPECT_EQ(replace[TM_GLOW_TYPE], REPLACE_WITH_INVISIBLE);
}

TEST_F(ModelInstanceTexturesTest, sexp_with_unknown_curve_gives_a_warning)
{
	DEBUG_TEST();

	EXPECT_THROW(run_sexp("( set-ship-material-curve !hull! !Glow! !NoSuchCurve! 1000 ( true ) ( true ) !Alpha 1! )"), os::dialogs::WarningException);
	EXPECT_EQ(model_get_instance(_instance)->texture_replace, nullptr);
}

TEST_F(ModelInstanceTexturesTest, sexps_change_material_of_later_ship)
{
	using Color = std::array<float, 4>;
	Parse_objects.emplace_back();
	ship_registry_entry entry("Beta 1");
	entry.status = ShipStatus::NOT_YET_PRESENT;
	entry.pobj_num = 0;
	Ship_registry.push_back(entry);
	Ship_registry_map["Beta 1"] = 0;

	// the replacement removes the first change, but not the second change
	run_sexp("( set-ship-material-color !hull! !Glow! 255 0 0 255 !Beta 1! )");
	run_sexp("( replace-texture !hull! !pulse! !Beta 1! )");
	run_sexp("( set-ship-material-color !hull! !Reflect! 0 0 255 255 !Beta 1! )");
	const auto& pobj = Parse_objects[0];
	ASSERT_EQ(pobj.material_changes.size(), 2u);

	// the ship arrives
	Ship_info.emplace_back();
	Ship_info[0].model_num = 0;
	Ships[0].ship_info_index = 0;
	Ships[0].model_instance_num = _instance;
	Ships[0].replacement_textures = pobj.replacement_textures;
	Ships[0].material_changes = pobj.material_changes;
	ship_apply_replacement_textures(&Ships[0], 0);

	EXPECT_EQ(slotColor(TM_BASE_TYPE), (Color{ 1.0f, 0.0f, 0.0f, 1.0f }));
	EXPECT_EQ((*model_get_instance(_instance)->texture_replace)[TM_GLOW_TYPE], REPLACE_WITH_INVISIBLE);
	EXPECT_EQ(slotColor(TM_SPEC_GLOSS_TYPE), (Color{ 0.0f, 0.0f, 1.0f, 1.0f }));
}

TEST_F(ModelInstanceTexturesTest, second_replacement_of_later_ship_removes_changes)
{
	Parse_objects.emplace_back();
	ship_registry_entry entry("Beta 1");
	entry.status = ShipStatus::NOT_YET_PRESENT;
	entry.pobj_num = 0;
	Ship_registry.push_back(entry);
	Ship_registry_map["Beta 1"] = 0;

	// the list has at most one replacement for each texture, but the change is older than the second replacement
	run_sexp("( replace-texture !hull! !pulse! !Beta 1! )");
	run_sexp("( set-ship-material-color !hull! !Reflect! 0 0 255 255 !Beta 1! )");
	run_sexp("( replace-texture !hull! !pulse_wait! !Beta 1! )");
	const auto& pobj = Parse_objects[0];
	ASSERT_EQ(pobj.replacement_textures.size(), 1u);
	ASSERT_EQ(pobj.material_changes.size(), 1u);

	Ship_info.emplace_back();
	Ship_info[0].model_num = 0;
	Ships[0].ship_info_index = 0;
	Ships[0].model_instance_num = _instance;
	Ships[0].replacement_textures = pobj.replacement_textures;
	Ships[0].material_changes = pobj.material_changes;
	ship_apply_replacement_textures(&Ships[0], 0);

	const auto& replace = *model_get_instance(_instance)->texture_replace;
	EXPECT_FALSE(replace.scalars[TM_BASE_TYPE].autostart);
	EXPECT_EQ(replace[TM_SPEC_GLOSS_TYPE], REPLACE_WITH_INVISIBLE);
}

TEST_F(ModelInstanceTexturesTest, sexp_does_not_affect_shared_table)
{
	using Color = std::array<float, 4>;
	Ships[0].model_instance_num = _instance;
	ship_registry_entry entry("Alpha 1");
	entry.status = ShipStatus::PRESENT;
	entry.shipnum = 0;
	Ship_registry.push_back(entry);
	Ship_registry_map["Alpha 1"] = 0;

	eval("assert(hull:setColor('Glow', 1, 0, 0))");
	eval("hull.ReflectanceMap = gr.loadTexture('invisible')");
	const int other = model_create_instance(-1, 0);
	auto& shared = model_get_instance(other)->texture_replace;
	shared = model_get_instance(_instance)->texture_replace;
	const auto old_start = shared->animation_start[TM_BASE_TYPE];

	run_sexp("( set-ship-material-glow !hull! 250 300 !Alpha 1! )");
	const auto& own = model_get_instance(_instance)->texture_replace;
	ASSERT_NE(own, shared);
	EXPECT_FLOAT_EQ(own->glow_params[TM_GLOW_TYPE].intensity, 2.5f);
	EXPECT_FLOAT_EQ(shared->glow_params[TM_GLOW_TYPE].intensity, 1.5f);

	// the copy has the earlier changes, and it stays valid without the shared table
	shared = own;
	run_sexp("( trigger-material-animation !hull! !Alpha 1! )");
	ASSERT_NE(own, shared);
	EXPECT_TRUE(own->animation_triggered[TM_BASE_TYPE]);
	EXPECT_FALSE(shared->animation_triggered[TM_BASE_TYPE]);
	EXPECT_EQ(shared->animation_start[TM_BASE_TYPE].value(), old_start.value());
	model_delete_instance(other);
	EXPECT_EQ(slotColor(TM_GLOW_TYPE), (Color{ 1.0f, 0.0f, 0.0f, 1.0f }));
	EXPECT_EQ((*own)[TM_SPEC_GLOSS_TYPE], REPLACE_WITH_INVISIBLE);

	// an instance with a table of its own keeps it
	const auto* table = own.get();
	run_sexp("( set-ship-material-glow !hull! 100 300 !Alpha 1! )");
	EXPECT_EQ(own.get(), table);
}

TEST_F(ModelInstanceTexturesTest, lua_change_affects_shared_table)
{
	const int other = model_create_instance(-1, 0);
	auto L = _state->GetLuaSession();
	::scripting::ade_set_args(L, "o", ::scripting::api::l_ModelInstance.Set(::scripting::api::modelinstance_h(other)));
	lua_setglobal(L, "other");

	eval("other.TextureMaps = instance.TextureMaps");
	eval("assert(hull:setColor('Glow', 1, 0, 0))");
	eval("assert(hull:setGlow(2.5))");
	eval("assert(hull:triggerAnimation())");
	const auto& shared = model_get_instance(other)->texture_replace;
	EXPECT_EQ(shared, model_get_instance(_instance)->texture_replace);
	EXPECT_TRUE(model_get_bitmap_color((*shared)[TM_GLOW_TYPE]));
	EXPECT_FLOAT_EQ(shared->glow_params[TM_GLOW_TYPE].intensity, 2.5f);
	model_delete_instance(other);
}

TEST_F(ModelInstanceTexturesTest, slot_can_be_number_or_name)
{
	using Color = std::array<float, 4>;
	eval("assert(hull:setColor(2, 1, 0, 0))");
	EXPECT_EQ(slotColor(TM_GLOW_TYPE), (Color{ 1.0f, 0.0f, 0.0f, 1.0f }));
	eval("assert(hull:setColor('Reflect', 0, 1, 0, 1))");
	EXPECT_EQ(slotColor(TM_SPEC_GLOSS_TYPE), (Color{ 0.0f, 1.0f, 0.0f, 1.0f }));
	eval("assert(hull:setColor(8, 0, 0, 1))");
	EXPECT_EQ(slotColor(TM_AMBIENT_TYPE), (Color{ 0.0f, 0.0f, 1.0f, 1.0f }));
}

TEST_F(ModelInstanceTexturesTest, name_stays_after_replacement)
{
	eval("assert(hull:applyMaterial('pulse'))");
	eval("assert(hull.Name == 'hull')");
}

TEST_F(ModelInstanceTexturesTest, model_level_handle_rejects_material_changes)
{
	eval("model_hull = instance:getModel().TextureMaps[1]");
	eval("assert(model_hull.Name == 'hull')");
	eval("assert(not model_hull:applyMaterial('pulse'))");
	eval("assert(not model_hull:setColor('Glow', 1, 0, 0))");
	eval("assert(not model_hull:setPattern('Glow', 'az'))");
	eval("assert(not model_hull:setCurve('Glow', 'EaseInQuad'))");
	eval("assert(not model_hull:setGlow(2))");
	eval("assert(not model_hull:triggerAnimation())");
	EXPECT_EQ(model_get_instance(_instance)->texture_replace, nullptr);
}

TEST_F(ModelInstanceTexturesTest, editor_checks_pattern_and_curve)
{
	auto check_op = [](const char* op, const char* pattern_or_curve, const char* number) {
		SCP_string text = SCP_string("( ") + op + " \"hull\" \"Glow\" \"" + pattern_or_curve + "\" " + number + " ( true ) ( true ) \"Alpha 1\" )";
		// the parser changes the text
		SCP_vector<char> buffer(text.begin(), text.end());
		buffer.push_back('\0');
		Mp = buffer.data();
		const int node = get_sexp_main();
		const int result = check_sexp_syntax(node, OPR_NULL);
		free_sexp2(node);
		return result;
	};
	auto check = [&](const char* pattern, const char* fps) { return check_op("set-ship-material-scalar", pattern, fps); };
	auto check_curve = [&](const char* curve, const char* duration) { return check_op("set-ship-material-curve", curve, duration); };

	EXPECT_EQ(check("a1", "10"), SEXP_CHECK_INVALID_MATERIAL_PATTERN);
	EXPECT_EQ(check("az", "0"), SEXP_CHECK_INVALID_MATERIAL_FPS);
	EXPECT_EQ(check("az", "-1"), SEXP_CHECK_NEGATIVE_NUM);

	// the ship does not exist, so this is the first error of a valid pattern
	const int valid = check("AZ", "10");
	EXPECT_NE(valid, SEXP_CHECK_INVALID_MATERIAL_PATTERN);
	EXPECT_NE(valid, SEXP_CHECK_INVALID_MATERIAL_FPS);
	EXPECT_EQ(check("<none>", "10"), valid);

	EXPECT_EQ(check_curve("NoSuchCurve", "1000"), SEXP_CHECK_INVALID_CURVE);
	EXPECT_EQ(check_curve("EaseInQuad", "0"), SEXP_CHECK_INVALID_MATERIAL_DURATION);
	EXPECT_EQ(check_curve("EaseInQuad", "1000"), valid);
	EXPECT_EQ(check_curve("<none>", "1000"), valid);
}

TEST_F(ModelInstanceTexturesTest, editor_defaults_are_usable)
{
	SexpTreeModel tree;
	const SexpTreeOPF opf(tree);
	auto value = [&](const char* op, int arg) {
		sexp_list_item item;
		opf.get_default_value(&item, get_operator_index(op), arg);
		return item.text;
	};

	EXPECT_EQ(value("set-ship-material-color", 2), "255");
	EXPECT_EQ(value("set-ship-material-color", 5), "255");
	EXPECT_EQ(value("set-ship-material-scalar", 2), SEXP_NONE_STRING);
	EXPECT_EQ(value("set-ship-material-scalar", 3), "60");
	EXPECT_EQ(value("set-ship-material-curve", 2), SEXP_NONE_STRING);
	EXPECT_EQ(value("set-ship-material-curve", 3), "1000");
	EXPECT_EQ(value("set-ship-material-glow", 1), "150");
	EXPECT_EQ(value("set-ship-material-glow", 2), "300");
}
