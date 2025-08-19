extern "C"
{
#include "libavcodec/avcodec.h"
}

class Codec
{
private:
	const AVCodec *codec = NULL;
	AVCodecContext *codecCtx = NULL;
	AVBufferRef *hw_device_ctx = NULL;
	AVDictionary *opts = NULL;
	bool vaapi = false;

public:
	Codec(AVCodecParameters *codecpar);
	~Codec();
	const AVCodec *getCodec();
	AVCodecContext *getCtx();
	bool isVAAPI();
};