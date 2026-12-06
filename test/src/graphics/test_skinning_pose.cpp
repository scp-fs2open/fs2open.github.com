#include <gtest/gtest.h>

#include "graphics/matrix.h"
#include "graphics/render_queue.h"
#include "model/model.h"
#include "model/modelrender.h"

TEST(SkinningPose, BuildsIndependentPreviousPaletteInVertexBindSpace)
{
	polymodel model;
	model.n_models = 2;
	model.submodel = make_shared<bsp_info[]>(model.n_models);
	model.submodel[1].parent = -1;
	model.submodel[1].offset = vec3d{{{17.0f, 9.0f, -4.0f}}};
	model.submodel[0].parent = 1;
	model.submodel[0].offset = vec3d{{{2.0f, 0.0f, 0.0f}}};

	submodel_instance submodels[2];
	polymodel_instance instance{};
	instance.submodel = submodels;
	const angles quarter_turn{0.0f, PI_2, 0.0f};
	vm_angles_2_matrix(&submodels[1].canonical_orient, &quarter_turn);
	submodels[1].canonical_offset = vec3d{{{0.0f, 3.0f, 0.0f}}};
	submodels[0].canonical_offset = vec3d{{{1.0f, 0.0f, 0.0f}}};
	submodels[0].canonical_prev_offset = vec3d{{{0.0f, 0.0f, 5.0f}}};

	matrix4 current_root, previous_root;
	vec3d current_pos{{{11.0f, 0.0f, 0.0f}}};
	vec3d previous_pos{{{0.0f, 7.0f, 0.0f}}};
	vm_matrix4_set_transform(&current_root, &vmd_identity_matrix, &current_pos);
	vm_matrix4_set_transform(&previous_root, &vmd_identity_matrix, &previous_pos);
	model_init_skin_bind_transforms(&model);

	const auto current = model_build_skin_matrices(&model, &instance, current_root, SCALE_IDENTITY_VECTOR);
	const auto previous = model_build_skin_matrices(&model, &instance, previous_root, SCALE_IDENTITY_VECTOR, true);
	const vec4 bind_point{{{2.0f, 0.0f, 0.0f, 1.0f}}};
	vec4 actual_current{}, actual_previous{};
	vm_vec_transform(&actual_current, &bind_point, &current[0]);
	vm_vec_transform(&actual_previous, &bind_point, &previous[0]);

	vec3d expected_current;
	const vec3d moving_child{{{3.0f, 0.0f, 0.0f}}};
	vm_vec_unrotate(&expected_current, &moving_child, &submodels[1].canonical_orient);
	vm_vec_add2(&expected_current, &submodels[1].canonical_offset);
	vm_vec_add2(&expected_current, &current_pos);
	for (int i = 0; i < 3; ++i) {
		EXPECT_NEAR(actual_current.a1d[i], expected_current.a1d[i], 1e-4f);
	}
	EXPECT_NEAR(actual_previous.xyzw.x, 2.0f, 1e-4f);
	EXPECT_NEAR(actual_previous.xyzw.y, 7.0f, 1e-4f);
	EXPECT_NEAR(actual_previous.xyzw.z, 5.0f, 1e-4f);
}

TEST(SkinningPose, ReusesScratchAcrossReversedAndSmallerHierarchies)
{
	auto set_chain = [](polymodel& model, int bones) {
		model.n_models = bones;
		model.submodel = make_shared<bsp_info[]>(bones);
		for (int i = 0; i < bones; ++i) {
			model.submodel[i].parent = (i + 1 < bones) ? i + 1 : -1;
			model.submodel[i].offset = vec3d{{{1.0f, 0.0f, 0.0f}}};
		}
		model_init_skin_bind_transforms(&model);
	};

	polymodel deep, small;
	set_chain(deep, 257);
	set_chain(small, 2);

	matrix4 root;
	vec3d shift{{{2.0f, 3.0f, 4.0f}}};
	vm_matrix4_set_transform(&root, &vmd_identity_matrix, &shift);
	const auto deep_palette = model_build_skin_matrices(&deep, nullptr, root, SCALE_IDENTITY_VECTOR);
	const auto small_palette = model_build_skin_matrices(&small, nullptr, root, SCALE_IDENTITY_VECTOR);
	SCP_vector<submodel_instance> deep_instances(deep.n_models);
	deep_instances.back().canonical_prev_offset = vec3d{{{1.0f, -2.0f, 0.5f}}};
	polymodel_instance instance{};
	instance.submodel = deep_instances.data();
	const auto deep_previous = model_build_skin_matrices(&deep, &instance, root, SCALE_IDENTITY_VECTOR, true);
	const auto deep_again = model_build_skin_matrices(&deep, &instance, root, SCALE_IDENTITY_VECTOR);
	ASSERT_EQ(deep_palette.size(), 257u);
	ASSERT_EQ(small_palette.size(), 2u);
	ASSERT_EQ(deep_again.size(), deep_palette.size());
	const vec4 point{{{1.0f, 2.0f, 3.0f, 1.0f}}};
	for (const auto* palette : {&deep_palette, &small_palette, &deep_again}) {
		for (const auto& transform : *palette) {
			vec4 result{};
			vm_vec_transform(&result, &point, &transform);
			EXPECT_NEAR(result.xyzw.x, 3.0f, 1e-4f);
			EXPECT_NEAR(result.xyzw.y, 5.0f, 1e-4f);
			EXPECT_NEAR(result.xyzw.z, 7.0f, 1e-4f);
		}
	}
	ASSERT_EQ(deep_previous.size(), deep_palette.size());
	for (const auto& transform : deep_previous) {
		vec4 result{};
		vm_vec_transform(&result, &point, &transform);
		EXPECT_NEAR(result.xyzw.x, 4.0f, 1e-4f);
		EXPECT_NEAR(result.xyzw.y, 3.0f, 1e-4f);
		EXPECT_NEAR(result.xyzw.z, 7.5f, 1e-4f);
	}
}

class SkinningBatch : public testing::Test {
protected:
	void TearDown() override
	{
		gr_screen.gf_get_property = std::move(_get_property);
		gr_screen.gf_update_transform_buffer = std::move(_update_transform_buffer);
		Gr_motion_vectors_active = _motion_vectors;
	}

private:
	decltype(gr_screen.gf_get_property) _get_property = gr_screen.gf_get_property;
	decltype(gr_screen.gf_update_transform_buffer) _update_transform_buffer = gr_screen.gf_update_transform_buffer;
	bool _motion_vectors = Gr_motion_vectors_active;
};

TEST_F(SkinningBatch, RejectsWholeOverflowingInstanceWithoutTruncatingEarlierPalettes)
{
	gr_screen.gf_get_property = [](gr_property property, void* result) {
		if (property != gr_property::MAX_TEXTURE_BUFFER_TEXELS) {
			return false;
		}
		*static_cast<int*>(result) = 20; // five complete matrices
		return true;
	};
	Gr_motion_vectors_active = true;
	SCP_vector<float> uploaded_translations;
	gr_screen.gf_update_transform_buffer = [&uploaded_translations](void* data, size_t size) {
		const auto* matrices = static_cast<const matrix4*>(data);
		for (size_t i = 0; i < size / sizeof(matrix4); ++i) {
			uploaded_translations.push_back(matrices[i].a1d[12]);
		}
	};

	const auto translation = [](float x) {
		matrix4 m;
		vm_matrix4_set_identity(&m);
		m.a1d[12] = x;
		return m;
	};

	model_batch_buffer buffer;
	ASSERT_TRUE(buffer.set_num_models(1, true, true));
	buffer.set_model_transform(translation(11.0f), 0);
	buffer.set_prev_model_transform(translation(99.0f), 0); // no previous rigid slot
	buffer.add_skin_matrices({translation(21.0f)}, {translation(31.0f)});
	EXPECT_EQ(buffer.get_prev_stride(), 0);
	EXPECT_EQ(buffer.get_skin_matrix_base(), 1u);
	EXPECT_EQ(buffer.get_prev_skin_matrix_base(), 2);

	EXPECT_FALSE(buffer.set_num_models(1, true, true)); // three more would exceed capacity
	EXPECT_FALSE(buffer.set_num_models(1 << 30, true, true)); // would overflow a 32-bit matrix product
	EXPECT_EQ(buffer.get_buffer_offset(), 0u);
	EXPECT_EQ(buffer.get_prev_skin_matrix_base(), 2);

	ASSERT_TRUE(buffer.set_num_models(1, false, true)); // fills remaining two matrices exactly
	EXPECT_EQ(buffer.get_buffer_offset(), 3u);
	EXPECT_EQ(buffer.get_prev_stride(), 1);
	EXPECT_EQ(buffer.get_prev_skin_matrix_base(), -1);
	buffer.set_model_transform(translation(41.0f), 0);
	buffer.set_prev_model_transform(translation(51.0f), 0);
	EXPECT_FALSE(buffer.set_num_models(1, false, false));
	buffer.submit_buffer_data();
	EXPECT_EQ(uploaded_translations, (SCP_vector<float>{11.0f, 21.0f, 31.0f, 41.0f, 51.0f}));
}
