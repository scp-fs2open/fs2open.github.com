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
TEST_F(HudTextureTest, sixteen_bit_layouts_match_what_the_renderers_assume) {
	struct {
		const char* file;
		bool gray_alpha;
		ushort first_pixel;
	} const files[] = {
		{"hudred16", false, 0xfc00},       // TGA, red
		{"streamdds16_0000", false, 0xfc00}, // DDS, red
		{"streamgraya_0000", true, 0xff64}, // PNG, gray 100 and alpha 255
	};

	for (const auto& f : files) {
		int handle = bm_load_duplicate(f.file);
		ASSERT_GE(handle, 0) << f.file;
		bitmap* bmp = bm_lock(handle, 8, BMP_AABITMAP, true);
		ASSERT_NE(nullptr, bmp) << f.file;

		EXPECT_EQ(16, bmp->bpp) << f.file;
		EXPECT_EQ(f.gray_alpha, bm_is_gray_alpha(handle)) << f.file;
		EXPECT_EQ(f.first_pixel, *reinterpret_cast<const ushort*>(bmp->data)) << f.file;

		bm_unlock(handle);
		bm_release(handle);
	}
}
