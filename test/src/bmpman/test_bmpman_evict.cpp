#ifdef WITH_OPENGL

#include <util/FSTestFixture.h>

#include <bmpman/bmpman.h>
#include <bmpman/bm_internal.h>
#include <globalincs/systemvars.h>
#include <graphics/2d.h>
#include <graphics/opengl/gropenglbmpman.h>

#include <algorithm>

namespace {

class BmpmanEvictTest : public test::FSTestFixture {
 public:
	BmpmanEvictTest() : test::FSTestFixture(INIT_CFILE | INIT_GRAPHICS | INIT_MOD_TABLE) {}

 protected:
	SCP_vector<int> freed;

	void SetUp() override {
		test::FSTestFixture::SetUp();

		// the fixture runs as a standalone server, where bm_load substitutes placeholder images
		saved_standalone = Is_standalone;
		Is_standalone = 0;

		// OpenGL's hook on the stub renderer, with the frees recorded instead of made
		saved_prepare = gr_screen.gf_bm_page_in_prepare;
		gr_screen.gf_bm_page_in_prepare = gr_opengl_bm_page_in_prepare;

		saved_free = gr_screen.gf_bm_free_data;
		gr_screen.gf_bm_free_data = [this](bitmap_slot* slot, bool release) {
			// loading a bitmap also calls this with release=false, to drop stale data
			if (release)
				freed.push_back(slot->entry.handle);
		};
	}

	void TearDown() override {
		gr_screen.gf_bm_free_data = saved_free;
		gr_screen.gf_bm_page_in_prepare = saved_prepare;
		Is_standalone = saved_standalone;

		test::FSTestFixture::TearDown();
	}

	int count_freed(int handle, int nframes = 1) const {
		return static_cast<int>(std::count_if(freed.begin(), freed.end(), [=](int h) {
			return h >= handle && h < handle + nframes;
		}));
	}

	static int load_anim(int* nframes) {
		int handle = bm_load_animation("CursorWeb", nframes);
		EXPECT_GE(handle, 0);
		EXPECT_GT(*nframes, 1);
		return handle;
	}

 private:
	int saved_standalone = 0;
	std::function<void()> saved_prepare;
	std::function<void(bitmap_slot*, bool)> saved_free;
};

// the frames of an animation share one texture array, so they go together and any wanted frame keeps them all
TEST_F(BmpmanEvictTest, animation_is_freed_whole_and_kept_by_any_frame) {
	int nframes = 0;
	int handle = load_anim(&nframes);

	bm_page_in_start();
	bm_page_in_stop();
	EXPECT_EQ(nframes, count_freed(handle, nframes));

	freed.clear();
	bm_page_in_start();
	bm_page_in_texture(handle + 1, 1);
	bm_page_in_stop();
	EXPECT_EQ(0, count_freed(handle, nframes));

	ASSERT_NE(nullptr, bm_lock(handle + 1, 16, BMP_TEX_OTHER));
	bm_page_in_start();
	bm_page_in_stop();
	EXPECT_EQ(0, count_freed(handle, nframes));
	bm_unlock(handle + 1);
}

// no file holds their pixels, so a freed texture could not come back
TEST_F(BmpmanEvictTest, bitmaps_without_a_file_are_kept) {
	ubyte pixels[4 * 4 * 4 * 4] = {0};
	int user = bm_create(32, 4, 4, pixels);
	int volume = bm_create_3d(32, 4, 4, 4, pixels);
	ASSERT_GE(user, 0);
	ASSERT_GE(volume, 0);

	bm_page_in_start();
	bm_page_in_stop();
	EXPECT_EQ(0, count_freed(user));
	EXPECT_EQ(0, count_freed(volume));

	bm_release(user);
	bm_release(volume);
}

TEST_F(BmpmanEvictTest, freed_bitmap_loads_again_from_its_file) {
	int handle = bm_load("attacker");
	ASSERT_GE(handle, 0);

	bm_page_in_start();
	bm_page_in_stop();
	EXPECT_EQ(1, count_freed(handle));

	ASSERT_NE(nullptr, bm_lock(handle, 16, BMP_TEX_OTHER));
	bm_unlock(handle);
}

} // namespace

#endif // WITH_OPENGL
