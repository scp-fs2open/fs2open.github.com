#include <gtest/gtest.h>
#include <cfile/cfile.h>
#include <model/model.h>
#include <model/modelrender.h>
#include <model/modelsinc.h>

#include "util/FSTestFixture.h"

extern bool model_attach_skin_sections(polymodel* pm, SCP_vector<model_skin_section>& sections);
extern bool model_parse_skin_chunk(CFILE* fp, int payload_length, SCP_vector<model_skin_section>& sections);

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
		pm->n_models = 3;
		pm->id = 1;
		pmi->model_num = pm->id;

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

TEST_F(SubmodelLocalizeTest, zero_weight_skin_fallback_matches_rigid_submodel_transform) {
	model_init_skin_bind_transforms(pm);

	matrix4 rootTransform;
	vm_matrix4_set_identity(&rootTransform);
	const auto skinMatrices = model_build_skin_matrices(pm, pmi, rootTransform, SCALE_IDENTITY_VECTOR);

	const vec3d local{ {{0.0f, 1.0f, 0.0f}} };
	vec3d rootBind;
	model_local_to_global_point(&rootBind, &local, pm, 2);

	const vec4 rootBind4{ {{rootBind.xyz.x, rootBind.xyz.y, rootBind.xyz.z, 1.0f}} };
	vec4 skinned4;
	vm_vec_transform(&skinned4, &rootBind4, &skinMatrices[2]);
	vec3d skinned{ {{skinned4.xyzw.x, skinned4.xyzw.y, skinned4.xyzw.z}} };

	vec3d rigid;
	model_instance_local_to_global_point(&rigid, &local, pm, pmi, 2);
	EXPECT_VECMAT_NEAR(skinned, rigid);
}

class SkinSectionValidationTest : public testing::Test {
protected:
	void SetUp() override {
		pm.n_models = 2;
		pm.submodel = make_shared<bsp_info[]>(2);
		pm.submodel[0].bsp_data_size = 12;
		pm.submodel[0].bsp_data = make_shared<ubyte[]>(12);
		const int opcode = OP_DEFPOINTS;
		const uint vertex_count = 1;
		memcpy(pm.submodel[0].bsp_data.get(), &opcode, sizeof(opcode));
		memcpy(pm.submodel[0].bsp_data.get() + 8, &vertex_count, sizeof(vertex_count));

		model_skin_section section;
		section.mesh_submodel = 0;
		section.vertices.resize(1);
		section.vertices[0].bone_indices[0] = 1;
		section.vertices[0].weights[0] = 2.0f;
		sections.push_back(section);
	}

	polymodel pm;
	SCP_vector<model_skin_section> sections;
};

TEST_F(SkinSectionValidationTest, empty_chunk_does_not_enable_skinning) {
	sections.clear();
	EXPECT_TRUE(model_attach_skin_sections(&pm, sections));
	EXPECT_EQ(pm.flags & PM_FLAG_SKINNED, 0);
}

TEST_F(SkinSectionValidationTest, accepts_exact_vertex_count_and_normalizes_weights) {
	EXPECT_TRUE(model_attach_skin_sections(&pm, sections));
	EXPECT_EQ(pm.flags & PM_FLAG_SKINNED, PM_FLAG_SKINNED);
	EXPECT_EQ(pm.submodel[0].skin_vertex_count, 1u);
	EXPECT_FLOAT_EQ(pm.submodel[0].skin_vertices[0].weights[0], 1.0f);
}

TEST_F(SkinSectionValidationTest, rejects_short_and_oversized_sections) {
	sections[0].vertices.clear();
	EXPECT_FALSE(model_attach_skin_sections(&pm, sections));
	EXPECT_EQ(pm.flags & PM_FLAG_SKINNED, 0);

	sections[0].vertices.resize(2);
	EXPECT_FALSE(model_attach_skin_sections(&pm, sections));
	EXPECT_EQ(pm.flags & PM_FLAG_SKINNED, 0);
}

TEST_F(SkinSectionValidationTest, rejects_zero_non_finite_and_out_of_range_influences) {
	sections[0].vertices[0].weights[0] = 0.0f;
	EXPECT_FALSE(model_attach_skin_sections(&pm, sections));

	sections[0].vertices[0].weights[0] = std::numeric_limits<float>::infinity();
	EXPECT_FALSE(model_attach_skin_sections(&pm, sections));

	sections[0].vertices[0].weights[0] = 1.0f;
	sections[0].vertices[0].bone_indices[0] = 2;
	EXPECT_FALSE(model_attach_skin_sections(&pm, sections));
}

TEST_F(SkinSectionValidationTest, rejects_a_duplicate_without_attaching_any_sections) {
	const auto duplicate = sections.front();
	sections.push_back(duplicate);
	EXPECT_FALSE(model_attach_skin_sections(&pm, sections));
	EXPECT_EQ(pm.flags & PM_FLAG_SKINNED, 0);
	EXPECT_EQ(pm.submodel[0].skin_vertices, nullptr);
}

TEST_F(SkinSectionValidationTest, normalizes_multiple_finite_float_maximum_weights) {
	sections[0].vertices[0].weights[0] = std::numeric_limits<float>::max();
	sections[0].vertices[0].weights[1] = std::numeric_limits<float>::max();
	ASSERT_TRUE(model_attach_skin_sections(&pm, sections));
	ASSERT_NE(pm.submodel[0].skin_vertices, nullptr);
	EXPECT_FLOAT_EQ(pm.submodel[0].skin_vertices[0].weights[0], 0.5f);
	EXPECT_FLOAT_EQ(pm.submodel[0].skin_vertices[0].weights[1], 0.5f);
}

TEST_F(SkinSectionValidationTest, rejects_a_cycle_in_the_bind_hierarchy) {
	pm.submodel[0].parent = 1;
	pm.submodel[1].parent = 0;
	EXPECT_FALSE(model_attach_skin_sections(&pm, sections));
	EXPECT_EQ(pm.flags & PM_FLAG_SKINNED, 0);
	EXPECT_EQ(pm.submodel[0].skin_vertices, nullptr);
}

class SkinChunkParseTest : public test::FSTestFixture {
public:
	SkinChunkParseTest() : test::FSTestFixture(INIT_CFILE) {}

protected:
	void SetUp() override {
		test::FSTestFixture::SetUp();
		file = ctmpfile();
		ASSERT_NE(file, nullptr);
	}

	void TearDown() override {
		if (file != nullptr) {
			cfclose(file);
		}
		test::FSTestFixture::TearDown();
	}

	void write_valid_payload() {
		cfwrite_int(1, file);
		cfwrite_int(1, file);
		cfwrite_int(0, file);
		cfwrite_int(1, file);
		for (int bone = 0; bone < 4; ++bone) {
			cfwrite_int(bone, file);
		}
		cfwrite_float(1.0f, file);
		cfwrite_float(0.0f, file);
		cfwrite_float(0.0f, file);
		cfwrite_float(0.0f, file);
	}

	bool parse(int payload_length, int offset = 0) {
		sections.clear();
		EXPECT_EQ(cfseek(file, offset, SEEK_SET), 0);
		return model_parse_skin_chunk(file, payload_length, sections);
	}

	CFILE* file = nullptr;
	SCP_vector<model_skin_section> sections;
};

TEST_F(SkinChunkParseTest, accepts_trailing_payload_bytes) {
	write_valid_payload();
	cfwrite_char(0, file);

	EXPECT_FALSE(parse(47));
	EXPECT_TRUE(parse(48));
	ASSERT_EQ(sections.size(), 1u);
	EXPECT_EQ(sections[0].vertices.size(), 1u);
	EXPECT_TRUE(parse(49));
	EXPECT_FALSE(parse(50)); // The declared payload cannot extend past physical EOF.
	EXPECT_TRUE(sections.empty());
}

TEST_F(SkinChunkParseTest, rejects_impossible_counts_without_allocating) {
	cfwrite_int(1, file);
	cfwrite_int(-1, file);

	EXPECT_FALSE(parse(8));
	EXPECT_TRUE(sections.empty());

	const int vertex_payload = cftell(file);
	cfwrite_int(1, file);
	cfwrite_int(1, file);
	cfwrite_int(0, file);
	cfwrite_int(-1, file);
	EXPECT_FALSE(parse(16, vertex_payload));
	EXPECT_TRUE(sections.empty());
}

TEST_F(SkinChunkParseTest, malformed_second_section_does_not_publish_first_section) {
	cfwrite_int(1, file);
	cfwrite_int(2, file);
	cfwrite_int(0, file);
	cfwrite_int(1, file);
	for (int i = 0; i < 8; ++i) {
		cfwrite_int(0, file);
	}
	cfwrite_int(1, file);
	cfwrite_int(1, file); // Second section has no weight data.

	sections.resize(1);
	sections[0].mesh_submodel = 7;
	ASSERT_EQ(cfseek(file, 0, SEEK_SET), 0);
	EXPECT_FALSE(model_parse_skin_chunk(file, 56, sections));
	ASSERT_EQ(sections.size(), 1u);
	EXPECT_EQ(sections[0].mesh_submodel, 7);
}

TEST_F(SkinChunkParseTest, unknown_payload_version_leaves_existing_sections_unchanged) {
	cfwrite_int(2, file);
	cfwrite_int(0, file);

	sections.resize(1);
	sections[0].mesh_submodel = 7;
	ASSERT_EQ(cfseek(file, 0, SEEK_SET), 0);
	EXPECT_FALSE(model_parse_skin_chunk(file, 8, sections));
	ASSERT_EQ(sections.size(), 1u);
	EXPECT_EQ(sections[0].mesh_submodel, 7);
}

TEST_F(SkinChunkParseTest, rejects_payload_end_integer_overflow_before_reading) {
	cfwrite_char(0, file);
	write_valid_payload();

	EXPECT_FALSE(parse(INT_MAX, 1));
	EXPECT_EQ(cftell(file), 1);
}
