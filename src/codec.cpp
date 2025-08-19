#include "codec.h"
#include "av_err2str_fix.h"

static enum AVPixelFormat get_hw_format(AVCodecContext *ctx, const enum AVPixelFormat *pix_fmts)
{
	const enum AVPixelFormat *p;
	for (p = pix_fmts; *p != -1; p++)
	{
		if (*p == AV_PIX_FMT_VAAPI)
		{
			return *p;
		}
	}
	fprintf(stderr, "Failed to get HW surface format.\n");
	return AV_PIX_FMT_NONE;
}

Codec::~Codec()
{
	printf("Codec destroyed\n");
	avcodec_free_context(&codecCtx);
	av_buffer_unref(&hw_device_ctx);
	av_dict_free(&opts);
}

Codec::Codec(AVCodecParameters *codecpar)
{
	int deviceResult = av_hwdevice_ctx_create(&hw_device_ctx, AV_HWDEVICE_TYPE_VAAPI, NULL, NULL, 0);
	if (deviceResult == 0)
	{
		// Try VAAPI decoder
		if (codecpar->codec_id == AV_CODEC_ID_H264)
		{
			codec = avcodec_find_decoder_by_name("h264");
			printf("Using vaapi h264!\n");
			this->vaapi = true;
		}
	}
	else
	{
		printf("Failed to create VAAPI device %s\n", av_err2str(deviceResult));
		codec = avcodec_find_decoder(codecpar->codec_id);
	}

	printf("Using codec: %s\n", codec->name);

	if (codec == NULL || codec->id == AV_CODEC_ID_NONE)
	{
		printf("Failed to find suitable decoder\n");
		return;
	}

	codecCtx = avcodec_alloc_context3(codec);
	if (hw_device_ctx != NULL)
	{
		codecCtx->hw_device_ctx = av_buffer_ref(hw_device_ctx);
		codecCtx->get_format = get_hw_format;
	}
	codecCtx->delay = 0;
	codecCtx->thread_count = 1;

	if (avcodec_parameters_to_context(codecCtx, codecpar) < 0)
	{
		printf("Failed to copy codec parameters to decoder context\n");
		return;
	}

	opts = NULL;
	if (avcodec_open2(codecCtx, codec, &opts) != 0)
	{
		printf("Failed to open codec\n");
		return;
	}
}

const AVCodec *Codec::getCodec()
{
	return this->codec;
}

AVCodecContext *Codec::getCtx()
{
	return this->codecCtx;
}

bool Codec::isVAAPI()
{
	return this->vaapi;
}