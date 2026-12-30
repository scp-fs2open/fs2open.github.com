#include <gtest/gtest.h>
#include <model/model.h>
#include <particle/ParticleManager.h>
#include <ship/ship.h>

#include "util/FSTestFixture.h"

#define EXPECT_VECMAT_NEAR(global,vector) EXPECT_NEAR(error(&global,vector), 0.0f, 0.001f);

float error(vec3d* val, vec3d target) {
	float totalError = 0;
	for (int i = 0; i < 3; i++) {
		float diff = val->a1d[i] - target.a1d[i];
		totalError += diff * diff;
	}
	return totalError;
}
extern float error(matrix* val, matrix target);

class SubmodelLocalizeTest : public test::FSTestFixture {
public:
	SubmodelLocalizeTest() { pushModDir("model"); }

protected:
	void SetUp() override {
		test::FSTestFixture::SetUp();
		
		pm = new polymodel();
		pmi = new polymodel_instance();

		pm->submodel = make_shared<bsp_info[]>(3);
		pmi->submodel = new submodel_instance[3];

		pm->submodel[0].parent = -1;
		pm->submodel[1].parent = 0;
		pm->submodel[2].parent = 1;

		pm->submodel[0].offset = vec3d{ {{0, 0, 0}} };
		pm->submodel[1].offset = vec3d{ {{0, 1, 0}} };
		pm->submodel[2].offset = vec3d{ {{0, 1, 0}} };

		pm->submodel[0].depth = 1;
		pm->submodel[1].depth = 2;
		pm->submodel[2].depth = 3;

		pmi->submodel[0].canonical_orient = vmd_identity_matrix;
		angles ang{ PI_2, 0.0f, 0.0f };
		vm_angles_2_matrix(&pmi->submodel[1].canonical_orient, &ang);
		ang = angles{ -PI_2, 0.0f, PI_2 };
		vm_angles_2_matrix(&pmi->submodel[2].canonical_orient, &ang);
	}

	void TearDown() override {
		test::FSTestFixture::TearDown();

		pm->submodel.reset();
		delete[] pmi->submodel;
		delete pm;
		delete pmi;
	}

	polymodel *pm;
	polymodel_instance *pmi;
};

TEST_F(SubmodelLocalizeTest, submodel_instance_localize_roundtrip) {

	vec3d global;
	vec3d roundtrip;
	vec3d local{ {{0.0f, 1.0f, 0.0f}} };
	model_instance_local_to_global_point(&global, &local, pm, pmi, 2);
	model_instance_global_to_local_point(&roundtrip, &global, pm, pmi, 2);

	EXPECT_VECMAT_NEAR(global, (vec3d{ {{-1.0f, 1.0f, 1.0f}} }));
	EXPECT_VECMAT_NEAR(roundtrip, local);
}

TEST_F(SubmodelLocalizeTest, submodel_instance_localize_roundtrip_world) {

	vec3d globalPos{ {{0.0f, 5.0f, 0.0f}} };
	matrix globalOrient;
	angles globalRot{ 0.0f, PI_2, 0.0f };
	vm_angles_2_matrix(&globalOrient, &globalRot);

	vec3d global;
	vec3d roundtrip;
	vec3d local{ {{0.0f, 1.0f, 0.0f}} };
	model_instance_local_to_global_point(&global, &local, pm, pmi, 2, &globalOrient, &globalPos);
	model_instance_global_to_local_point(&roundtrip, &global, pm, pmi, 2, &globalOrient, &globalPos);

	EXPECT_VECMAT_NEAR(global, (vec3d{ {{-1.0f, 4.0f, 1.0f}} }));
	EXPECT_VECMAT_NEAR(roundtrip, local);

	matrix globalMat;
	matrix roundtripMat;
	matrix localMat = globalOrient;
	model_instance_local_to_global_point_orient(&global, &globalMat, &local, &localMat, pm, pmi, 2, &globalOrient, &globalPos);
	model_instance_global_to_local_point_orient(&roundtrip, &roundtripMat, &global, &globalMat, pm, pmi, 2, &globalOrient, &globalPos);

	EXPECT_VECMAT_NEAR(global, (vec3d{ {{-1.0f, 4.0f, 1.0f}} }));
	EXPECT_VECMAT_NEAR(roundtrip, local);
	EXPECT_VECMAT_NEAR(roundtripMat, localMat);
}

class ModelCopySubsystemsTest : public test::FSTestFixture {
public:
	ModelCopySubsystemsTest() : test::FSTestFixture(INIT_CFILE | INIT_GRAPHICS) {}

protected:
	void SetUp() override {
		test::FSTestFixture::SetUp();
		// ship classes create their default particle effects on construction
		particle::ParticleManager::init();
	}
	void TearDown() override {
		particle::ParticleManager::shutdown();
		test::FSTestFixture::TearDown();
	}

	static void set_subsystems(ship_info &sip, const SCP_vector<model_subsystem> &subsystems) {
		sip.subsystems = subsystems;
		sip.n_subsystems = sz2i(subsystems.size());
	}
};

static model_subsystem make_turret(const char *name, int model_num)
{
	model_subsystem ms;
	strcpy_s(ms.subobj_name, name);
	ms.type = SUBSYSTEM_TURRET;
	ms.model_num = model_num;
	return ms;
}

// the class that loads the model may or may not be the one with ships.tbl overrides, and neither may affect the other
TEST_F(ModelCopySubsystemsTest, fov_overrides_stay_with_their_class)
{
	auto tabled = make_turret("turret01", -1);
	tabled.flags.set(Model::Subsystem_Flags::Turret_barrel_fov_overridden);
	tabled.turret_fov = 0.25f;

	auto plain = make_turret("turret01", -1);

	auto set_pof_values = [](model_subsystem &ms)
	{
		ms.model_num = 1;
		ms.pof_turret_fov = 0.5f;
		ms.pof_turret_base_fov = 0.6f;
		ms.pof_turret_max_fov = 0.7f;
	};

	{
		ship_info source, dest;
		set_subsystems(source, { tabled });
		set_subsystems(dest, { plain });
		set_pof_values(source.subsystems[0]);

		model_copy_subsystems(&dest, &source);

		EXPECT_FLOAT_EQ(dest.subsystems[0].turret_fov, 0.5f);
		EXPECT_FLOAT_EQ(dest.subsystems[0].turret_base_fov, 0.6f);
		EXPECT_FLOAT_EQ(dest.subsystems[0].turret_max_fov, 0.7f);
	}

	{
		ship_info source, dest;
		set_subsystems(source, { plain });
		set_subsystems(dest, { tabled });
		set_pof_values(source.subsystems[0]);

		model_copy_subsystems(&dest, &source);

		EXPECT_FLOAT_EQ(dest.subsystems[0].turret_fov, 0.25f);
		EXPECT_FLOAT_EQ(dest.subsystems[0].turret_base_fov, 0.6f);
		EXPECT_FLOAT_EQ(dest.subsystems[0].turret_max_fov, 0.7f);
	}
}

// a partly linked class can be used as a source, so its unlinked subsystems must not undo links the destination has
TEST_F(ModelCopySubsystemsTest, unlinked_source_keeps_destination_linked)
{
	ship_info source, dest;
	set_subsystems(source, { make_turret("turret01", 1), make_turret("turret02", -1) });
	source.subsystems[0].subobj_num = 10;
	source.subsystems[1].subobj_num = 99;

	set_subsystems(dest, { make_turret("turret02", 1), make_turret("turret01", -1) });
	dest.subsystems[0].subobj_num = 20;

	model_copy_subsystems(&dest, &source);

	EXPECT_EQ(dest.subsystems[0].model_num, 1);
	EXPECT_EQ(dest.subsystems[0].subobj_num, 20);
	EXPECT_EQ(dest.subsystems[1].model_num, 1);
	EXPECT_EQ(dest.subsystems[1].subobj_num, 10);
}
