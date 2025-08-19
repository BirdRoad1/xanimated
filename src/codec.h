extern "C"
{
#include "libavcodec/avcodec.h"
}

class Codec
{
private:
	const AVCodec *codec;
	AVCodecContext *codecCtx;
	AVBufferRef *hw_device_ctx;
	AVDictionary *opts;

public:
	Codec(AVCodecParameters *codecpar);
	~Codec();
	const AVCodec *getCodec();
	AVCodecContext *getCtx();
};