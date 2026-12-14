#include <util/FSTestFixture.h>

#include <bmpman/bmpman.h>
#include <globalincs/systemvars.h>

class HudTextureTest : public test::FSTestFixture {
 public:
	HudTextureTest() : test::FSTestFixture(INIT_CFILE | INIT_GRAPHICS) {}

 protected:
	void SetUp() override {
		test::FSTestFixture::SetUp();

		// a standalone server loads placeholders
		saved_standalone = Is_standalone;
		Is_standalone = 0;
	}

	void TearDown() override {
		Is_standalone = saved_standalone;

		test::FSTestFixture::TearDown();
	}

 private:
	int saved_standalone = 0;
};

// the renderers tell gray and alpha from A1R5G5B5 only by file type, which an EFF keeps in its frames' info
TEST_F(HudTextureTest, gray_alpha_is_recognized_in_an_eff) {
	int num_frames = 0;
	int handle = bm_load_animation("streamgraya", &num_frames);
	ASSERT_GE(handle, 0);
	ASSERT_EQ(BM_TYPE_EFF, bm_get_type(handle));
	ASSERT_NE(nullptr, bm_lock(handle, 8, BMP_AABITMAP, true));

	EXPECT_TRUE(bm_is_gray_alpha(handle));

	bm_unlock(handle);
	bm_release(handle);
}
