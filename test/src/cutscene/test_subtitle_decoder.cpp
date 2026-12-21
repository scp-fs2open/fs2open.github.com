#include <gtest/gtest.h>

#include <cutscene/ffmpeg/SubtitleDecoder.h>
#include <libs/ffmpeg/FFmpeg.h>

#include <cstring>

// FFmpeg puts a different number of fields in front of the text depending on its version
TEST(SubtitleDecoder, srt_text_keeps_its_commas)
{
	libs::ffmpeg::initialize();

	auto format_ctx = avformat_alloc_context();
	cutscene::ffmpeg::DecoderStatus status;
	status.subtitleStream = avformat_new_stream(format_ctx, nullptr);
	status.subtitleStream->time_base = av_make_q(1, 1000);
	status.subtitleCodec = avcodec_find_decoder(AV_CODEC_ID_SUBRIP);
	ASSERT_NE(status.subtitleCodec, nullptr);
	status.subtitleCodecCtx = avcodec_alloc_context3(status.subtitleCodec);
	ASSERT_EQ(avcodec_open2(status.subtitleCodecCtx, status.subtitleCodec, nullptr), 0);

	const char* text = "Well, pilot, two commas\nand a second line";
	auto packet = av_packet_alloc();
	ASSERT_EQ(av_new_packet(packet, static_cast<int>(strlen(text))), 0);
	memcpy(packet->data, text, strlen(text));
	packet->pts = 1000;
	packet->duration = 2000;

	cutscene::ffmpeg::SubtitleDecoder decoder(&status);
	decoder.decodePacket(packet);
	const auto frame = decoder.getFrame();
	ASSERT_NE(frame, nullptr);
	EXPECT_EQ(frame->text.substr(0, strlen(text)), text);

	av_packet_free(&packet);
	avformat_free_context(format_ctx);
}
