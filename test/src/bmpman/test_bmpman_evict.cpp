#ifdef WITH_OPENGL

#include <util/FSTestFixture.h>

#include <bmpman/bmpman.h>
#include <bmpman/bm_internal.h>
#include <globalincs/systemvars.h>
#include <graphics/2d.h>
#include <graphics/opengl/gropenglbmpman.h>
#include <graphics/opengl/gropengltexture.h>

#include <algorithm>

namespace {

class BmpmanEvictTest : public test::FSTestFixture {
 public:
	BmpmanEvictTest() : test::FSTestFixture(INIT_CFILE | INIT_GRAPHICS | INIT_MOD_TABLE) {}

 protected:
	SCP_vector<int> freed;

	// what OpenGL's loader leaves behind for each frame, which the stub renderer doesn't do
	static void mark_uploaded(int handle, int nframes = 1) {
		for (int i = handle; i < handle + nframes; i++) {
			auto slot = bm_get_slot(i);
			if (slot->gr_info == nullptr)
				slot->gr_info = new tcache_slot_opengl;
			bm_get_gr_info<tcache_slot_opengl>(i)->used = true;
		}
	}

	void SetUp() override {
		test::FSTestFixture::SetUp();

		// the fixture runs as a standalone server, where bm_load substitutes placeholder images
		saved_standalone = Is_standalone;
		Is_standalone = 0;

		// OpenGL's hooks on the stub renderer, with the frees recorded instead of made
		saved_start = gr_screen.gf_bm_page_in_start;
		gr_screen.gf_bm_page_in_start = gr_opengl_bm_page_in_start;
		saved_prepare = gr_screen.gf_bm_page_in_prepare;
		gr_screen.gf_bm_page_in_prepare = gr_opengl_bm_page_in_prepare;

		saved_free = gr_screen.gf_bm_free_data;
		gr_screen.gf_bm_free_data = [this](bitmap_slot* slot, bool release) {
			// loading a bitmap also calls this with release=false, to drop stale data
			if (release && slot->gr_info != nullptr) {
				freed.push_back(slot->entry.handle);
				static_cast<tcache_slot_opengl*>(slot->gr_info)->reset();
			}
		};
	}

	void TearDown() override {
		gr_screen.gf_bm_free_data = saved_free;
		gr_screen.gf_bm_page_in_prepare = saved_prepare;
		gr_screen.gf_bm_page_in_start = saved_start;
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
	std::function<void()> saved_start;
	std::function<void()> saved_prepare;
	std::function<void(bitmap_slot*, bool)> saved_free;
};

// the frames of an animation share one texture array, so they go together and any wanted frame keeps them all
TEST_F(BmpmanEvictTest, animation_is_freed_whole_and_kept_by_any_frame) {
	int nframes = 0;
	int handle = load_anim(&nframes);
	mark_uploaded(handle, nframes);

	bm_page_in_start();
	bm_page_in_stop();
	EXPECT_EQ(nframes, count_freed(handle, nframes));

	freed.clear();
	mark_uploaded(handle, nframes);
	bm_page_in_start();
	bm_page_in_texture(handle + 1, 1);
	bm_page_in_stop();
	EXPECT_EQ(0, count_freed(handle, nframes));

	// used after the load started, as the loading screen is
	bm_page_in_start();
	bm_get_gr_info<tcache_slot_opengl>(handle + 1)->pending_page_out = false;
	bm_page_in_stop();
	EXPECT_EQ(0, count_freed(handle, nframes));

	ASSERT_NE(nullptr, bm_lock(handle + 1, 16, BMP_TEX_OTHER));
	bm_page_in_start();
	bm_page_in_stop();
	EXPECT_EQ(0, count_freed(handle, nframes));
	bm_unlock(handle + 1);

	// a frame that never uploaded does not keep the others
	auto failed_frame = bm_get_gr_info<tcache_slot_opengl>(handle + 1);
	failed_frame->used = false;
	failed_frame->texture_id = 1;
	bm_page_in_start();
	bm_page_in_stop();
	EXPECT_EQ(nframes - 1, count_freed(handle, nframes));
	EXPECT_EQ(0u, failed_frame->texture_id);
}

// no file holds their pixels, so nothing could bring back what was last uploaded
TEST_F(BmpmanEvictTest, bitmaps_without_a_file_are_kept) {
	ubyte pixels[4 * 4 * 4 * 4] = {0};
	int user = bm_create(32, 4, 4, pixels);
	int volume = bm_create_3d(32, 4, 4, 4, pixels);
	ASSERT_GE(user, 0);
	ASSERT_GE(volume, 0);
	mark_uploaded(user);
	mark_uploaded(volume);

	bm_page_in_start();
	bm_page_in_stop();
	EXPECT_EQ(0, count_freed(user));
	EXPECT_EQ(0, count_freed(volume));

	bm_release(user);
	bm_release(volume);
}

} // namespace

#endif // WITH_OPENGL
