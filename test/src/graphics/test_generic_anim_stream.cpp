#include <util/FSTestFixture.h>

#include <bmpman/bm_internal.h>
#include <bmpman/bmpman.h>
#include <globalincs/systemvars.h>
#include <graphics/2d.h>
#include <graphics/generic.h>

#include <cstring>

namespace {

class GenericAnimStreamTest : public test::FSTestFixture {
 public:
	GenericAnimStreamTest() : test::FSTestFixture(INIT_CFILE | INIT_GRAPHICS | INIT_MOD_TABLE) {}

 protected:
	void SetUp() override {
		test::FSTestFixture::SetUp();

		// the fixture runs as a standalone server, where bm_load substitutes placeholder images
		saved_standalone = Is_standalone;
		Is_standalone = 0;

		saved_capable = gr_screen.gf_is_capable;
	}

	void TearDown() override {
		gr_screen.gf_is_capable = saved_capable;
		Is_standalone = saved_standalone;

		test::FSTestFixture::TearDown();
	}

	// the pixels of one frame file, read through the same loader and flags the stream uses; loaded as a private slot so
	// the helper can never adopt a live stream's renamed next-frame slot
	static SCP_vector<ubyte> frame_pixels(const char* name) {
		SCP_vector<ubyte> out;
		int handle = bm_load_duplicate(name);
		EXPECT_GE(handle, 0);
		if (handle < 0) {
			return out;
		}

		bitmap* bmp = bm_lock(handle, 32, BMP_TEX_NONCOMP, true);
		if (bmp != nullptr && bmp->data != 0) {
			auto* data = reinterpret_cast<const ubyte*>(bmp->data);
			out.assign(data, data + bmp->w * bmp->h * 4);
		}
		bm_unlock(handle);
		bm_release(handle);
		return out;
	}

 private:
	int saved_standalone = 0;
	std::function<bool(gr_capability)> saved_capable;
};

TEST_F(GenericAnimStreamTest, eff_stream_owns_a_user_bitmap_holding_frame_zero) {
	generic_anim ga;
	generic_anim_init(&ga, "streamtest");
	ASSERT_EQ(0, generic_anim_stream(&ga));

	EXPECT_EQ(BM_TYPE_EFF, ga.type);
	EXPECT_EQ(3, ga.num_frames);
	ASSERT_GE(ga.bitmap_id, 0);
	EXPECT_EQ(BM_TYPE_USER, bm_get_type(ga.bitmap_id));
	ASSERT_NE(nullptr, ga.buffer);

	auto frame0 = frame_pixels("streamtest_0000");
	ASSERT_EQ(static_cast<size_t>(ga.width * ga.height * 4), frame0.size());
	EXPECT_EQ(0, memcmp(ga.buffer, frame0.data(), frame0.size()));

	generic_anim_unload(&ga);
}

TEST_F(GenericAnimStreamTest, eff_stream_buffer_follows_the_current_frame) {
	generic_anim ga;
	generic_anim_init(&ga, "streamtest");
	ASSERT_EQ(0, generic_anim_stream(&ga));
	ASSERT_NE(nullptr, ga.buffer);

	// three frames over 0.3 s: 0.15 s of play lands on frame 1
	generic_anim_render(&ga, 0.15f, 0, 0);
	EXPECT_EQ(1, ga.current_frame);

	auto frame1 = frame_pixels("streamtest_0001");
	EXPECT_TRUE(bm_is_valid(ga.eff.next_frame)) << "the comparison read must not take the stream's slot";
	ASSERT_EQ(static_cast<size_t>(ga.width * ga.height * 4), frame1.size());
	EXPECT_EQ(0, memcmp(ga.buffer, frame1.data(), frame1.size()));

	generic_anim_unload(&ga);
}

TEST_F(GenericAnimStreamTest, eff_stream_skips_compressed_frames_and_keeps_the_buffer) {
	// with S3TC reported as supported the loader keeps DXT frames compressed instead of converting them to 32 bit
	gr_screen.gf_is_capable = [](gr_capability capability) { return capability == gr_capability::CAPABILITY_S3TC; };

	generic_anim ga;
	generic_anim_init(&ga, "streamdxt");
	ASSERT_EQ(0, generic_anim_stream(&ga));
	ASSERT_NE(nullptr, ga.buffer);
	EXPECT_EQ(BM_TYPE_USER, bm_get_type(ga.bitmap_id));

	// the loader hands DXT frames back still compressed, so neither frame can be copied
	size_t bytes = static_cast<size_t>(ga.width) * ga.height * (ga.eff.bpp / 8);
	SCP_vector<ubyte> zeros(bytes, 0);
	EXPECT_EQ(0, memcmp(ga.buffer, zeros.data(), bytes));

	generic_anim_render(&ga, 0.15f, 0, 0);
	EXPECT_EQ(1, ga.current_frame);
	EXPECT_EQ(0, memcmp(ga.buffer, zeros.data(), bytes));

	generic_anim_unload(&ga);
}

// locks a frame file at 32 bpp and returns its bytes as the loader delivered them; bpp_out receives the loader's depth,
// which for PNG is the file's channel count times eight regardless of the depth asked for
SCP_vector<ubyte> frame_raw(const char* name, int* bpp_out) {
	int handle = bm_load_duplicate(name);
	EXPECT_TRUE(handle >= 0) << name;
	if (handle < 0) {
		return {};
	}
	bitmap* bmp = bm_lock(handle, 32, BMP_TEX_NONCOMP, true);
	EXPECT_NE(nullptr, bmp);
	if (bmp == nullptr) {
		return {};
	}
	*bpp_out = bmp->bpp;
	auto bytes = reinterpret_cast<const ubyte*>(bmp->data);
	SCP_vector<ubyte> out(bytes, bytes + static_cast<size_t>(bmp->w) * bmp->h * (bmp->bpp / 8));
	bm_unlock(handle);
	bm_release(handle);
	return out;
}

// A faded animation blends additively unless its bitmap is 32 bpp, and mods rely on that for frames without an alpha
// channel, so the stream's bitmap must not be deeper than its frames call for.
TEST_F(GenericAnimStreamTest, eff_stream_keeps_the_depth_that_picks_its_blend_mode) {
	struct frame {
		const char* file;
		int file_bpp;
		// the fixtures are 4x4; each half of a frame is one color, given as the stream's buffer holds it
		SCP_vector<ubyte> pixel[2];
		ubyte luminance[2];
	};
	struct stream {
		const char* name;
		int stream_bpp;
		bool has_alpha;
		frame frames[2];
	};
	const stream streams[] = {
		{"streamhud", 32, true, {{"streamhud_0000", 32, {{0, 0, 255, 128}, {0, 0, 255, 128}}, {42, 42}},
									{"streamhud_0001", 32, {{255, 255, 255, 128}, {255, 255, 255, 128}}, {128, 128}}}},
		{"streamdds16", 16, false, {{"streamdds16_0000", 16, {{0x00, 0xfc}, {0x00, 0xfc}}, {85, 85}},
									   {"streamdds16_0001", 16, {{0x1f, 0x80}, {0x1f, 0xfc}}, {85, 170}}}},
		{"streamgray", 24, false, {{"streamgray_0000", 8, {{64, 64, 64}, {64, 64, 64}}, {64, 64}},
									  {"streamgray_0001", 8, {{200, 200, 200}, {200, 200, 200}}, {200, 200}}}},
		{"streamgraya", 32, true, {{"streamgraya_0000", 16, {{100, 100, 100, 255}, {100, 100, 100, 255}}, {100, 100}},
									  {"streamgraya_0001", 16, {{200, 200, 200, 128}, {200, 200, 200, 128}}, {100, 100}}}},
	};

	for (const auto& s : streams) {
		for (bool hud_color : {false, true}) {
			generic_anim ga;
			generic_anim_init(&ga, s.name);
			ga.use_hud_color = hud_color;
			ASSERT_EQ(0, generic_anim_stream(&ga)) << s.name;
			ASSERT_EQ(hud_color ? 8 : s.stream_bpp, ga.eff.bpp) << s.name;
			if (!hud_color) {
				EXPECT_EQ(s.has_alpha, bm_has_alpha_channel(ga.bitmap_id)) << s.name;
			}

			for (int i = 0; i < 2; i++) {
				if (i == 1) {
					generic_anim_render(&ga, 0.15f, 0, 0);
					ASSERT_EQ(1, ga.current_frame);
				}
				int bpp = 0;
				frame_raw(s.frames[i].file, &bpp);
				ASSERT_EQ(s.frames[i].file_bpp, bpp) << s.frames[i].file;
				ASSERT_EQ(16, ga.width * ga.height) << s.name;
				for (int px = 0; px < 16; px++) {
					int half = px / 8;
					if (hud_color) {
						EXPECT_EQ(s.frames[i].luminance[half], ga.buffer[px]) << s.frames[i].file << " pixel " << px;
					} else {
						const auto& expected = s.frames[i].pixel[half];
						EXPECT_EQ(0, memcmp(&ga.buffer[px * expected.size()], expected.data(), expected.size()))
							<< s.frames[i].file << " pixel " << px;
					}
				}
			}
			generic_anim_unload(&ga);
		}
	}
}

TEST_F(GenericAnimStreamTest, eff_stream_keeps_rgb_frames_at_24_bit) {
	generic_anim ga;
	generic_anim_init(&ga, "streamrgb");
	ASSERT_EQ(0, generic_anim_stream(&ga));
	ASSERT_EQ(24, ga.eff.bpp);
	EXPECT_FALSE(bm_has_alpha_channel(ga.bitmap_id));

	for (int frame = 0; frame < 2; frame++) {
		if (frame == 1) {
			generic_anim_render(&ga, 0.15f, 0, 0);
			ASSERT_EQ(1, ga.current_frame);
		}
		int bpp = 0;
		auto raw = frame_raw(frame == 0 ? "streamrgb_0000" : "streamrgb_0001", &bpp);
		ASSERT_EQ(24, bpp);
		ASSERT_EQ(static_cast<size_t>(ga.width * ga.height * 3), raw.size());
		EXPECT_EQ(0, memcmp(ga.buffer, raw.data(), raw.size())) << "frame " << frame;
	}

	generic_anim_unload(&ga);
}

TEST_F(GenericAnimStreamTest, eff_stream_restart_uploads_frame_zero_to_the_kept_bitmap) {
	static int uploads = 0;
	auto saved_update = gr_screen.gf_update_texture;
	gr_screen.gf_update_texture = [](int, int, const ubyte*, int, int) { uploads++; };

	generic_anim ga;
	generic_anim_init(&ga, "streamtest");
	ASSERT_EQ(0, generic_anim_stream(&ga));
	generic_anim_render(&ga, 0.15f, 0, 0);

	uploads = 0;
	ASSERT_EQ(0, generic_anim_stream(&ga));
	EXPECT_EQ(1, uploads);

	generic_anim_unload(&ga);
	gr_screen.gf_update_texture = saved_update;
}

// the talking-head code streams the same generic_anim again without unloading it when the head file has not changed
TEST_F(GenericAnimStreamTest, eff_stream_restream_reuses_its_bitmap_and_buffer) {
	generic_anim ga;
	generic_anim_init(&ga, "streamtest");
	ASSERT_EQ(0, generic_anim_stream(&ga));
	int first_bitmap = ga.bitmap_id;
	ASSERT_TRUE(first_bitmap >= 0);
	ASSERT_NE(nullptr, ga.buffer);
	// a released slot can be handed out again under the same handle, so the entry's signature (unique per creation)
	// is what shows the bitmap was kept rather than remade
	int first_signature = bm_get_entry(first_bitmap)->signature;

	generic_anim_render(&ga, 0.15f, 0, 0);
	ASSERT_EQ(1, ga.current_frame);

	ASSERT_EQ(0, generic_anim_stream(&ga));
	EXPECT_EQ(first_bitmap, ga.bitmap_id);
	EXPECT_EQ(first_signature, bm_get_entry(ga.bitmap_id)->signature);
	auto frame0 = frame_pixels("streamtest_0000");
	EXPECT_EQ(0, memcmp(ga.buffer, frame0.data(), frame0.size()));

	generic_anim_unload(&ga);
	EXPECT_EQ(nullptr, ga.buffer);
	EXPECT_FALSE(bm_is_valid(first_bitmap));
}

// streambad_0000.png has a valid header and truncated image data, so it loads but cannot be locked
TEST_F(GenericAnimStreamTest, eff_stream_fails_cleanly_when_frame_zero_is_corrupt) {
	generic_anim ga;
	generic_anim_init(&ga, "streambad");
	EXPECT_EQ(-1, generic_anim_stream(&ga));
	EXPECT_EQ(nullptr, ga.buffer);
	EXPECT_TRUE(ga.bitmap_id < 0);

	// the frame file's load count is balanced: a fresh load gets a handle that can be released normally
	int handle = bm_load("streambad_0000");
	ASSERT_TRUE(handle >= 0);
	EXPECT_TRUE(bm_release(handle));
	EXPECT_FALSE(bm_is_valid(handle));
}

// streamsize_0001.png is 4x4 where frame 0 is 8x8: a frame of another size is not copied into the 8x8 buffer
TEST_F(GenericAnimStreamTest, eff_stream_skips_a_frame_of_another_size) {
	generic_anim ga;
	generic_anim_init(&ga, "streamsize");
	ASSERT_EQ(0, generic_anim_stream(&ga));
	ASSERT_EQ(8, ga.width);
	ASSERT_EQ(8, ga.height);

	auto frame0 = frame_pixels("streamsize_0000");
	generic_anim_render(&ga, 0.15f, 0, 0);
	EXPECT_EQ(1, ga.current_frame);
	EXPECT_EQ(0, memcmp(ga.buffer, frame0.data(), frame0.size()));

	generic_anim_unload(&ga);
}

// without S3TC the loader decodes DXT frames to 32 bpp on read; those are plain pixels and are copied like any other
TEST_F(GenericAnimStreamTest, eff_stream_copies_dxt_frames_the_loader_has_decoded) {
	gr_screen.gf_is_capable = [](gr_capability) { return false; };

	generic_anim ga;
	generic_anim_init(&ga, "streamdxt");
	ASSERT_EQ(0, generic_anim_stream(&ga));
	ASSERT_NE(nullptr, ga.buffer);

	for (int frame = 0; frame < 2; frame++) {
		if (frame == 1) {
			generic_anim_render(&ga, 0.15f, 0, 0);
			ASSERT_EQ(1, ga.current_frame);
		}
		int bpp = 0;
		auto decoded = frame_raw(frame == 0 ? "streamdxt_0000" : "streamdxt_0001", &bpp);
		ASSERT_EQ(32, bpp);
		ASSERT_EQ(static_cast<size_t>(ga.width * ga.height * 4), decoded.size());
		EXPECT_NE(0, decoded[0] + decoded[1] + decoded[2]) << "a decoded red block has color";
		EXPECT_EQ(0, memcmp(ga.buffer, decoded.data(), decoded.size())) << "frame " << frame;
	}

	generic_anim_unload(&ga);
}

// a re-stream loads the next-frame file again; the previous load is released first, so the count does not climb
TEST_F(GenericAnimStreamTest, eff_stream_restream_balances_the_next_frame_load) {
	generic_anim ga;
	generic_anim_init(&ga, "streamtest");
	ASSERT_EQ(0, generic_anim_stream(&ga));
	ASSERT_TRUE(ga.eff.next_frame >= 0);
	EXPECT_EQ(1, bm_get_entry(ga.eff.next_frame)->load_count);

	ASSERT_EQ(0, generic_anim_stream(&ga));
	ASSERT_TRUE(ga.eff.next_frame >= 0);
	EXPECT_EQ(1, bm_get_entry(ga.eff.next_frame)->load_count);

	generic_anim_unload(&ga);
}

// a failed stream must leave the struct in a state generic_anim_unload accepts (the Lua object unloads unconditionally)
TEST_F(GenericAnimStreamTest, eff_stream_failure_leaves_a_struct_unload_accepts) {
	generic_anim ga;
	generic_anim_init(&ga, "streambad");
	ASSERT_EQ(-1, generic_anim_stream(&ga));
	EXPECT_EQ(0, ga.num_frames);
	generic_anim_unload(&ga);

	// streammissing.eff exists but has no streammissing_0000 image: the first-frame-not-found exit
	generic_anim missing;
	generic_anim_init(&missing, "streammissing");
	EXPECT_EQ(-1, generic_anim_stream(&missing));
	EXPECT_EQ(0, missing.num_frames);
	EXPECT_EQ(nullptr, missing.buffer);
	generic_anim_unload(&missing);

	// the same exit on a struct that owns a previous EFF run releases that run's pair
	generic_anim owner;
	generic_anim_init(&owner, "streamtest");
	ASSERT_EQ(0, generic_anim_stream(&owner));
	int owned_bitmap = owner.bitmap_id;
	int owned_next = owner.eff.next_frame;
	strcpy_s(owner.filename, "streammissing");
	EXPECT_EQ(-1, generic_anim_stream(&owner));
	EXPECT_FALSE(bm_is_valid(owned_bitmap));
	EXPECT_FALSE(bm_is_valid(owned_next));
	EXPECT_EQ(nullptr, owner.buffer);
	generic_anim_unload(&owner);
}

// bm_reload renames a stream's next-frame slot to the frame it holds, and bm_load finds slots by name: a second
// stream of the same file must not take, copy and release the first stream's slot when that one sits on frame 0
TEST_F(GenericAnimStreamTest, eff_stream_frame_zero_load_never_takes_another_streams_slot) {
	generic_anim first;
	generic_anim_init(&first, "streamtest");
	ASSERT_EQ(0, generic_anim_stream(&first));
	generic_anim_render(&first, 0.15f, 0, 0);
	generic_anim_render(&first, 0.1f, 0, 0);
	generic_anim_render(&first, 0.1f, 0, 0);
	ASSERT_EQ(0, first.current_frame) << "three advances on a looping three-frame stream wrap to frame 0";
	int slot = first.eff.next_frame;
	ASSERT_TRUE(bm_is_valid(slot));

	generic_anim second;
	generic_anim_init(&second, "streamtest");
	ASSERT_EQ(0, generic_anim_stream(&second));
	EXPECT_TRUE(bm_is_valid(slot)) << "the first stream's next-frame slot survives the second stream's start";

	auto frame1 = frame_pixels("streamtest_0001");
	generic_anim_render(&first, 0.1f, 0, 0);
	EXPECT_EQ(1, first.current_frame);
	EXPECT_EQ(0, memcmp(first.buffer, frame1.data(), frame1.size())) << "the first stream still advances";

	generic_anim_unload(&second);
	generic_anim_unload(&first);
}

// on a fresh struct eff.next_frame is whatever the union held (0 after init, often a live bitmap); a failure exit must
// not release a handle this stream never loaded
TEST_F(GenericAnimStreamTest, eff_stream_failure_never_releases_a_handle_it_did_not_load) {
	int bystander = bm_load("streamtest_0002");
	ASSERT_TRUE(bystander >= 0);

	generic_anim ga;
	generic_anim_init(&ga, "streambad");
	ga.eff.next_frame = bystander;
	EXPECT_EQ(-1, generic_anim_stream(&ga));

	EXPECT_TRUE(bm_is_valid(bystander));
	EXPECT_EQ(1, bm_get_entry(bystander)->load_count);
	EXPECT_TRUE(bm_release(bystander));
	generic_anim_unload(&ga);
}

// two streams of one EFF must not share a next-frame slot: the first stream's unload would free it and freeze the second
TEST_F(GenericAnimStreamTest, eff_stream_next_frame_slot_is_private_to_each_stream) {
	generic_anim first;
	generic_anim_init(&first, "streamtest");
	ASSERT_EQ(0, generic_anim_stream(&first));
	generic_anim second;
	generic_anim_init(&second, "streamtest");
	ASSERT_EQ(0, generic_anim_stream(&second));
	EXPECT_NE(first.eff.next_frame, second.eff.next_frame);

	generic_anim_render(&first, 0.15f, 0, 0);
	generic_anim_render(&second, 0.15f, 0, 0);
	ASSERT_EQ(1, first.current_frame);
	ASSERT_EQ(1, second.current_frame);

	generic_anim_unload(&first);
	EXPECT_TRUE(bm_is_valid(second.eff.next_frame)) << "the second stream's slot survives the first stream's unload";

	auto frame2 = frame_pixels("streamtest_0002");
	generic_anim_render(&second, 0.1f, 0, 0);
	EXPECT_EQ(2, second.current_frame);
	EXPECT_EQ(0, memcmp(second.buffer, frame2.data(), frame2.size())) << "the second stream still advances";
	generic_anim_unload(&second);
}

} // namespace
