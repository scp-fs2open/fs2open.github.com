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

// the renderers tell 16 bpp layouts apart only by file type: gray and alpha for a PNG, A1R5G5B5 for everything else
TEST_F(HudTextureTest, sixteen_bit_tga_uses_the_layout_the_renderers_read) {
	int handle = bm_load_duplicate("hudred16");
	ASSERT_GE(handle, 0);
	bitmap* bmp = bm_lock(handle, 8, BMP_AABITMAP, true);
	ASSERT_NE(nullptr, bmp);

	EXPECT_FALSE(bm_is_gray_alpha(handle));
	EXPECT_EQ(0xfc00, *reinterpret_cast<const ushort*>(bmp->data));

	bm_unlock(handle);
	bm_release(handle);
}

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
