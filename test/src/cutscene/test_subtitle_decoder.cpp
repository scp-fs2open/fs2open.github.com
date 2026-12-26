#include <gtest/gtest.h>

#include <cutscene/ffmpeg/SubtitleDecoder.h>

// The line FFmpeg returns has one field fewer in front of the text since 5.0.
static SCP_string subtitle_text(const char* line)
{
	SCP_string ass = line;
	AVSubtitleRect rect{};
	rect.type = SUBTITLE_ASS;
	rect.ass = ass.data();
	AVSubtitleRect* rects[] = {&rect};

	AVSubtitle subtitle{};
	subtitle.format = 1;
	subtitle.num_rects = 1;
	subtitle.rects = rects;
	subtitle.pts = 0;

	AVStream stream{};
	stream.time_base = av_make_q(1, 1000);
	cutscene::ffmpeg::DecoderStatus status;
	status.subtitleStream = &stream;

	AVPacket packet{};
	cutscene::ffmpeg::SubtitleDecoder decoder(&status);
	decoder.pushSubtitleFrame(&packet, &subtitle);
	const auto frame = decoder.getFrame();
	return (frame != nullptr) ? frame->text : SCP_string();
}

TEST(SubtitleDecoder, text_keeps_its_commas_in_both_ffmpeg_line_formats)
{
	EXPECT_EQ(subtitle_text("0,0,Default,,0,0,0,,Well, pilot,\\Ntwo lines"), "Well, pilot,\ntwo lines");
	EXPECT_EQ(subtitle_text("Dialogue: 0,0:00:01.00,0:00:04.00,Default,,0,0,0,,Well, pilot,\\Ntwo lines"),
		"Well, pilot,\ntwo lines");
}
