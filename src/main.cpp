#include <X11/Xlib.h>
#include <GL/glew.h>
#include <GL/glx.h>
#include <GL/gl.h>
#include <thread>
#include <chrono>
#include <X11/Xlib.h>
#include <X11/extensions/Xrandr.h>
#include "shaders.h"
#include <fcntl.h>
#include <va/va.h>
#include <va/va_drm.h>
#include <va/va_x11.h>
#include <va/va_drmcommon.h>
#include "codec.h"

extern "C"
{
#include <libavformat/avformat.h>
#include <libavcodec/avcodec.h>
#include <libavcodec/vaapi_decode.h>
#include <libswscale/swscale.h>
#include <libavutil/pixdesc.h>
}

#include "av_err2str_fix.h"

#define SPEED_FACTOR 1

enum AVPixelFormat vaFormatToAV(uint32_t fourcc)
{
	enum AVPixelFormat src_format;
	switch (fourcc)
	{
	case VA_FOURCC_NV12:
		src_format = AV_PIX_FMT_NV12;
		break;
	case VA_FOURCC_I420:
		src_format = AV_PIX_FMT_YUV420P;
		break;
	case VA_FOURCC_P010:
		src_format = AV_PIX_FMT_P010LE;
		break;
	default:
		printf("Unknown VA format: 0x%x\n", fourcc);
	}

	return src_format;
}

void load_and_render_video(Display *display, const Window &window, const char *wallpaperFile, int width, int height)
{
	AVFormatContext *context = NULL;
	AVDictionary *options = NULL;

	int result = avformat_open_input(&context, wallpaperFile, nullptr, &options);

	if (result != 0)
	{
		printf("Failed to load file %s: %s\n", wallpaperFile, av_err2str(result));
		return;
	}

	if (avformat_find_stream_info(context, NULL) < 0)
	{
		printf("Failed to find stream info\n");
		return;
	}

	auto video_stream = av_find_best_stream(context, AVMEDIA_TYPE_VIDEO, -1, -1, NULL, 0);
	if (video_stream < 0)
	{
		printf("Failed to find video stream\n");
		return;
	}

	auto stream = context->streams[video_stream];
	if (stream == nullptr)
	{
		printf("No stream\n");
		return;
	}

	auto *origin_par = stream->codecpar;

	Codec codecWrapper(origin_par);
	AVCodecContext *codecCtx = codecWrapper.getCtx();
	const AVCodec* codec = codecWrapper.getCodec();

	if (codecCtx == nullptr)
	{
		return;
	}

	double fps = av_q2d(context->streams[video_stream]->r_frame_rate);
	fps *= SPEED_FACTOR;
	printf("FPS: %.2f\n", fps);

	// OpenGL requires a VAO
	GLuint VAO;
	glGenVertexArrays(1, &VAO);
	glBindVertexArray(VAO);

	// OpenGL stuff
	GLuint rgbTexture;
	glGenTextures(1, &rgbTexture);

	Shaders shaders;
	auto shadersProgram = shaders.getProgram();

	// Open DRM device for VAAPI (usually /dev/dri/renderD128)
	int drm_fd = open("/dev/dri/renderD128", O_RDWR);
	if (drm_fd < 0)
	{
		fprintf(stderr, "Failed to open DRM device\n");
		return;
	}

	AVHWDeviceContext *hw_device_ctx1 = (AVHWDeviceContext *)codecCtx->hw_device_ctx->data;
	AVVAAPIDeviceContext *vaapi_ctx = (AVVAAPIDeviceContext *)hw_device_ctx1->hwctx;
	VADisplay vaDisplay = vaapi_ctx->display;

	VAImageFormat format_list[1000];
	int num_formats;
	VAStatus status = vaQueryImageFormats(vaDisplay, format_list, &num_formats);

	if (status != VA_STATUS_SUCCESS)
	{
		printf("Can't even query formats! Driver issue. %d\n", status);
		return;
	}

	printf("Your driver supports %d image formats:\n", num_formats);
	for (int i = 0; i < num_formats; i++)
	{
		printf("Format %d: FourCC=0x%08x, bpp=%d\n",
			   i, format_list[i].fourcc, format_list[i].bits_per_pixel);
	}

	// Setup Y texture
	glBindTexture(GL_TEXTURE_2D, rgbTexture);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

	glBindTexture(GL_TEXTURE_2D, rgbTexture);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB8, width, height, 0, GL_RGB, GL_UNSIGNED_BYTE, NULL);

	// Get uniform locations once
	GLint yLoc = glGetUniformLocation(shadersProgram, "rgb");
	SwsContext *swsContext = NULL;

	enum AVPixelFormat outputFormat = AV_PIX_FMT_RGB24;

	glUseProgram(shadersProgram);
	glPixelStorei(GL_UNPACK_ALIGNMENT, 4);

	glClearColor(0.15, 0.15, 0.15, 1.0);
	glClear(GL_COLOR_BUFFER_BIT);

	while (true)
	{
		time_t start = time(NULL);

		AVPacket packet = {0};
		int readResult = 0;
		int packetsCnt = 0;
		auto *frame = av_frame_alloc();

		do
		{
			std::this_thread::sleep_for(std::chrono::milliseconds((int)(1000.0 / fps)));

			auto *rgbFrame = av_frame_alloc();

			rgbFrame->format = outputFormat;
			rgbFrame->width = width;
			rgbFrame->height = height;
			av_frame_get_buffer(rgbFrame, 32);

			++packetsCnt;
			readResult = av_read_frame(context, &packet);
			if (readResult != 0)
			{
				av_packet_unref(&packet);
				av_frame_free(&rgbFrame);
				break;
			}

			if (packet.stream_index != video_stream)
			{
				av_packet_unref(&packet);
				av_frame_free(&rgbFrame);
				break;
			}

			if (avcodec_send_packet(codecCtx, &packet) != 0)
			{
				printf("Failed to send packet!\n");
				av_packet_unref(&packet);
				av_frame_free(&rgbFrame);
				break;
			}

			int frameRes;
			if ((frameRes = avcodec_receive_frame(codecCtx, frame)) != 0)
			{
				av_packet_unref(&packet);
				av_frame_free(&rgbFrame);
				if (frameRes == AVERROR(EAGAIN))
				{
					continue;
				}
				printf("Failed to receive frame! %d\n", frameRes);
				break;
			}

			VAImageFormat format = format_list[0];
			VASurfaceID surfaceID = (VASurfaceID)(uintptr_t)frame->data[3];

			VAImage image;
			VAStatus createStatus = vaCreateImage(vaDisplay, &format, frame->width, frame->height, &image);
			if (createStatus != VA_STATUS_SUCCESS)
			{
				printf("Failed to create VA image: %d\n", createStatus);
				break;
			}

			VAStatus deriveStatus = vaGetImage(vaDisplay, surfaceID, 0, 0, frame->width, frame->height, image.image_id);
			if (deriveStatus != VA_STATUS_SUCCESS)
			{
				printf("Failed to derive VAAPI image: %d - %s\n", deriveStatus, vaErrorStr(deriveStatus));
				break;
			}

			void *buffer;
			status = vaMapBuffer(vaDisplay, image.buf, &buffer);
			if (status != VA_STATUS_SUCCESS)
			{
				printf("Failed to map VAAPI image to buffer: %d - %s\n", deriveStatus, vaErrorStr(deriveStatus));
				break;
			}

			uint8_t *src_data[4] = {0};
			int src_linesize[4] = {0};
			src_data[0] = (uint8_t *)buffer + image.offsets[0]; // Y plane
			src_data[1] = (uint8_t *)buffer + image.offsets[1]; // UV plane
			src_linesize[0] = image.pitches[0];
			src_linesize[1] = image.pitches[1];

			swsContext = sws_getCachedContext(swsContext, codecCtx->width, codecCtx->height, vaFormatToAV(image.format.fourcc), width, height, outputFormat, SWS_FAST_BILINEAR, NULL, NULL, NULL);

			int height = sws_scale(swsContext, src_data, src_linesize, 0, codecCtx->height,
								   rgbFrame->data, rgbFrame->linesize);

			uint8_t *rgbArr = rgbFrame->data[0];
			glActiveTexture(GL_TEXTURE0);
			glBindTexture(GL_TEXTURE_2D, rgbTexture);
			glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, width, height, GL_RGB, GL_UNSIGNED_BYTE, rgbArr);

			glDrawArrays(GL_TRIANGLES, 0, 3);
			glXSwapBuffers(display, window);

			vaUnmapBuffer(vaDisplay, image.buf);
			vaDestroyImage(vaDisplay, image.image_id);
			av_frame_free(&rgbFrame);
			av_packet_unref(&packet);
		} while (readResult == 0);

		av_frame_free(&frame);
		av_seek_frame(context, -1, 0, AVSEEK_FLAG_BACKWARD);
	}

	glDeleteTextures(1, &rgbTexture);
	glDeleteVertexArrays(1, &VAO);

	sws_freeContext(swsContext);
	avformat_close_input(&context);
	av_dict_free(&options);
	close(drm_fd);
}

Window create_window(Display *display, const Window &rootWindow, const XRRMonitorInfo &monitorInfo)
{
	XSetWindowAttributes attrs = {};
	attrs.override_redirect = true;

	Window window = XCreateWindow(display, rootWindow, monitorInfo.x, monitorInfo.y, monitorInfo.width, monitorInfo.height, 0, CopyFromParent, InputOutput, CopyFromParent, CWOverrideRedirect, &attrs);

	XStoreName(display, window, "xanimated");
	XLowerWindow(display, window);
	XMapWindow(display, window);

	return window;
}

int main(int argc, char *argv[])
{
	if (argc < 2)
	{
		printf("Usage: xanimated FILE [monitor]\n");
		return EXIT_FAILURE;
	}

	const char *wallpaperFile = argv[1];
	int iMonitor = 0;

	if (argc >= 3)
	{
		iMonitor = atoi(argv[2]);
	}

	printf("Using monitor %d\n", iMonitor);

	Display *display = XOpenDisplay(NULL);
	if (display == NULL)
	{
		fprintf(stderr, "Failed to initialize display");
		return EXIT_FAILURE;
	}

	const Window &rootWindow = DefaultRootWindow(display);
	if (rootWindow == None)
	{
		fprintf(stderr, "No root window found");
		XCloseDisplay(display);
		return EXIT_FAILURE;
	}

	int nmonitors;
	XRRMonitorInfo *monitors = XRRGetMonitors(display, rootWindow, True, &nmonitors);

	if (iMonitor > nmonitors - 1)
	{
		printf("Monitor %d unavailable. Available monitors: %d\n", iMonitor, nmonitors);
		return EXIT_FAILURE;
	}

	const XRRMonitorInfo &monitorInfo = monitors[iMonitor];

	Window window = create_window(display, rootWindow, monitorInfo);

	int attribs[] = {GLX_RGBA, GLX_DEPTH_SIZE, 12, GLX_DOUBLEBUFFER, None};
	XVisualInfo *visual = glXChooseVisual(display, 0, attribs);

	GLXContext gl_context = glXCreateContext(display, visual, 0, True);
	glXMakeCurrent(display, window, gl_context);
	XFree(visual);

	if (glewInit() != GLEW_OK)
	{
		printf("Failed to init GLEW");
		return 1;
	}

	load_and_render_video(display, window, wallpaperFile, monitorInfo.width, monitorInfo.height);

	return 0;
}
