#include "bmpman/bmpman.h"
#include "io/timer.h"
#include "model/modelmaterial.h"
#include "parse/sexp.h"
#include "scripting/ade_args.h"
#include "scripting/api/objs/modelinstance.h"
#include "scripting/api/objs/texture.h"
#include "ship/ship.h"
#include "starfield/starfield.h"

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
		_model->maps[0].mat_name = "hull";
		ASSERT_EQ(Polygon_models[0], nullptr);
		Polygon_models[0] = _model.get();
		_instance = model_create_instance(-1, 0);

		// the model has a glow map
		_model->maps[0].textures[TM_GLOW_TYPE].LoadColor(vmd_y_vector);
		ASSERT_GE(_model->maps[0].textures[TM_GLOW_TYPE].GetTexture(), 0);

		texture_material_init();
		init_sexp();
		// the time zero is not a valid start time
		advanceTime(10.0f);

		auto L = _state->GetLuaSession();
		::scripting::ade_set_args(L, "o", ::scripting::api::l_ModelInstance.Set(::scripting::api::modelinstance_h(_instance)));
		lua_setglobal(L, "instance");
	}

	void TearDown() override
	{
		Nmodel_instance_num = -1;
		Ship_registry.clear();
		Ship_registry_map.clear();
		Ships[0].model_instance_num = -1;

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

	// Get the scalar of the replaced diffuse map, as the renderer does
	float baseScalar() const
	{
		const auto& replace = *model_get_instance(_instance)->texture_replace;
		return replace.scalars[TM_BASE_TYPE].Evaluate(animationTime(), replace.animation_triggered[0]);
	}

	static constexpr int OBJECT_TIME = 60000;

	void eval(const char* code)
	{
		if (!_state->EvalString(code, "test"))
			FAIL() << lua_tostring(_state->GetLuaSession(), -1);
	}
};

} // namespace

TEST_F(ModelInstanceTexturesTest, removed_map_reads_as_invalid)
{
	// without a replacement, the read gives the map of the model
	eval("assert(instance.Textures[2]:isValid())");

	auto& replace = applyMaterial();
	ASSERT_EQ(replace[TM_GLOW_TYPE], REPLACE_WITH_NO_MAP);
	eval("assert(instance.Textures[1]:isValid())");
	eval("assert(not instance.Textures[2]:isValid())");
}

TEST_F(ModelInstanceTexturesTest, new_base_map_removes_material)
{
	auto& replace = applyMaterial();
	const int plain = model_create_color_bitmap(vmd_zero_vector);
	ASSERT_GE(plain, 0);

	auto L = _state->GetLuaSession();
	::scripting::ade_set_args(L, "o", ::scripting::api::l_Texture.Set(::scripting::api::texture_h(plain)));
	lua_setglobal(L, "plain");

	eval("instance.Textures[1] = plain");
	EXPECT_EQ(replace[TM_BASE_TYPE], plain);
	EXPECT_EQ(replace[TM_GLOW_TYPE], -1);
	EXPECT_EQ(replace[TM_SPEC_GLOSS_TYPE], -1);
	eval("assert(instance.Textures[2]:isValid())");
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
	eval("assert(instance:replaceTexture('hull', 'pulse'))");

	auto& replace = *model_get_instance(_instance)->texture_replace;
	EXPECT_GE(replace[TM_BASE_TYPE], 0);
	EXPECT_EQ(replace[TM_GLOW_TYPE], REPLACE_WITH_NO_MAP);
	EXPECT_FALSE(replace.scalars[TM_BASE_TYPE].loop);
	EXPECT_LT(animationTime(), 1000);

	eval("assert(not instance:replaceTexture('no_such_texture', 'pulse'))");
}

TEST_F(ModelInstanceTexturesTest, lua_triggers_animation)
{
	// the trigger also works on a material of the model, and it replaces no map
	EXPECT_EQ(animationTime(), OBJECT_TIME);
	eval("assert(instance:triggerMaterialAnimation('hull'))");
	EXPECT_LT(animationTime(), 1000);
	EXPECT_EQ((*model_get_instance(_instance)->texture_replace)[TM_BASE_TYPE], -1);

	advanceTime(5.0f);
	EXPECT_GE(animationTime(), 5000);
	eval("assert(instance:triggerMaterialAnimation('hull'))");
	EXPECT_LT(animationTime(), 1000);

	eval("assert(not instance:triggerMaterialAnimation('no_such_texture'))");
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
	eval("assert(instance:replaceTexture('hull', 'pulse_wait'))");
	EXPECT_FALSE(model_get_instance(_instance)->texture_replace->scalars[TM_BASE_TYPE].autostart);
	EXPECT_FLOAT_EQ(baseScalar(), 0.0f);
	advanceTime(5.0f);
	EXPECT_FLOAT_EQ(baseScalar(), 0.0f);

	eval("assert(instance:triggerMaterialAnimation('hull'))");
	advanceTime(5.0f);
	EXPECT_FLOAT_EQ(baseScalar(), 1.0f);

	// a new application of the material waits again
	eval("assert(instance:replaceTexture('hull', 'pulse_wait'))");
	advanceTime(5.0f);
	EXPECT_FLOAT_EQ(baseScalar(), 0.0f);

	// a material with autostart does not wait
	eval("assert(instance:replaceTexture('hull', 'pulse'))");
	advanceTime(5.0f);
	EXPECT_FLOAT_EQ(baseScalar(), 1.0f);
}
