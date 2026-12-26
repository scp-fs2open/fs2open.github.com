#include "util/FSTestFixture.h"

#include <gtest/gtest.h>
#include <libs/ffmpeg/FFmpeg.h>
#include <sound/ffmpeg/FFmpegWaveFile.h>

#include <algorithm>

class FFmpegSeekTest : public test::FSTestFixture {
  public:
	FFmpegSeekTest() : test::FSTestFixture(INIT_CFILE)
	{
		pushModDir("sound");
		pushModDir("seek");
	}

  protected:
	void SetUp() override
	{
		test::FSTestFixture::SetUp();
		libs::ffmpeg::initialize();
	}

	static SCP_vector<uint8_t> read(sound::ffmpeg::FFmpegWaveFile& file, size_t max_bytes)
	{
		SCP_vector<uint8_t> out;
		uint8_t buffer[4096];
		for (int i = 0; i < 10000 && out.size() < max_bytes; ++i) {
			const int got = file.Read(buffer, sizeof(buffer));
			if (got < 0) {
				break;
			}
			out.insert(out.end(), buffer, buffer + got);
		}
		if (out.size() > max_bytes) {
			out.resize(max_bytes);
		}
		return out;
	}

	static void expectSeekMatchesStraightRead(const char* filename, const int tolerance)
	{
		sound::ffmpeg::FFmpegWaveFile straight;
		ASSERT_TRUE(straight.Open(filename));
		const auto props = straight.getFileProperties();
		const auto frame = static_cast<size_t>(props.bytes_per_sample * props.num_channels);
		const auto all = read(straight, SIZE_MAX);
		ASSERT_GT(all.size(), frame * props.sample_rate);
		ASSERT_EQ(props.bytes_per_sample, static_cast<int>(sizeof(int16_t)));

		sound::ffmpeg::FFmpegWaveFile sought;
		ASSERT_TRUE(sought.Open(filename));
		// forward, to a time that is not on a packet boundary, then backward
		for (const double target : {1.25, 0.5137, 0.0}) {
			SCOPED_TRACE(target);
			ASSERT_TRUE(sought.Seek(target));
			const auto offset = static_cast<size_t>(target * props.sample_rate) * frame;
			ASSERT_LT(offset, all.size());
			const auto got = read(sought, 8192);
			ASSERT_EQ(got.size(), std::min<size_t>(8192, all.size() - offset));
			for (size_t i = 0; i + sizeof(int16_t) <= got.size(); i += sizeof(int16_t)) {
				int16_t sample = 0;
				int16_t expected = 0;
				memcpy(&sample, &got[i], sizeof(sample));
				memcpy(&expected, &all[offset + i], sizeof(expected));
				ASSERT_NEAR(sample, expected, tolerance) << "at byte " << i;
			}
		}
	}
};

TEST_F(FFmpegSeekTest, wav_seek_reads_the_same_samples_as_a_straight_read)
{
	expectSeekMatchesStraightRead("seek.wav", 0);
}

// decoding alone, so a failure here is not mistaken for one in seeking
TEST_F(FFmpegSeekTest, ogg_reads_the_whole_file)
{
	sound::ffmpeg::FFmpegWaveFile file;
	ASSERT_TRUE(file.Open("seek.ogg"));
	const auto props = file.getFileProperties();
	const auto frame = static_cast<size_t>(props.bytes_per_sample * props.num_channels);
	EXPECT_GT(read(file, SIZE_MAX).size(), frame * props.sample_rate);
}

TEST_F(FFmpegSeekTest, ogg_seek_reads_the_same_samples_as_a_straight_read)
{
	// on ARM a decoded sample can differ by 1 from the straight read
	expectSeekMatchesStraightRead("seek.ogg", 1);
}
