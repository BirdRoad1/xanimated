#include <X11/Xlib.h>
#include <GL/glew.h>
#include <GL/gl.h>
#include <thread>
#include <chrono>
#include <X11/Xlib.h>
#include <X11/extensions/Xrandr.h>
#include "shaders.h"
#include <va/va.h>
#include <va/va_drm.h>
#include <va/va_x11.h>
#include <va/va_drmcommon.h>
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <fcntl.h>
#include <libdrm/drm_fourcc.h>
typedef uint32_t __u32;

extern "C"
{
#include <libavformat/avformat.h>
#include <libavcodec/avcodec.h>
#include <libavcodec/vaapi_decode.h>
#include <libswscale/swscale.h>
#include <libavutil/pixdesc.h>
#include <libavfilter/avfilter.h>
}

#include "av_err2str_fix.h"

#define SPEED_FACTOR 1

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

void load_and_render_video(EGLDisplay display, EGLContext eglContext, const EGLSurface &surface, const char *wallpaperFile, int width, int height)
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

	// auto stream = context->streams[video_stream];
	AVStream *stream = context->streams[video_stream];
	if (stream == nullptr)
	{
		printf("No stream\n");
		return;
	}

	auto *origin_par = stream->codecpar;

	const AVCodec *codec;
	// find decoder
	AVBufferRef *hw_device_ctx;
	int deviceResult = av_hwdevice_ctx_create(&hw_device_ctx, AV_HWDEVICE_TYPE_VAAPI, NULL, NULL, 0);
	if (deviceResult < 0)
	{
		printf("Failed to create VAAPI device %s\n", av_err2str(deviceResult));
		// Fallback to software
		codec = avcodec_find_decoder(origin_par->codec_id);
	}
	else
	{
		// Try VAAPI decoder
		if (origin_par->codec_id == AV_CODEC_ID_H264)
		{
			codec = avcodec_find_decoder_by_name("h264");
			printf("Using vaapi h264!\n");
		}
		else if (origin_par->codec_id == AV_CODEC_ID_HEVC)
		{
			codec = avcodec_find_decoder_by_name("hevc");
			printf("Using vaapi hevc!\n");
		}
	}

	if (codec == NULL || codec->id == AV_CODEC_ID_NONE)
	{
		printf("Failed to find suitable decoder\n");
		return;
	}

	const char *codecName = avcodec_get_name(codec->id);
	printf("Trying to use codec: %s\n", codecName);

	auto codecCtx = avcodec_alloc_context3(codec);
	codecCtx->hw_device_ctx = av_buffer_ref(hw_device_ctx);
	codecCtx->get_format = get_hw_format;
	if (avcodec_parameters_to_context(codecCtx, origin_par) < 0)
	{
		printf("Failed to copy codec parameters to decoder context\n");
		return;
	}

	codecCtx->thread_count = 1;

	AVDictionary *opts = NULL;
	if (avcodec_open2(codecCtx, codec, &opts) != 0)
	{
		printf("Failed to open codec\n");
		return;
	}

	double fps = av_q2d(context->streams[video_stream]->r_frame_rate);
	fps *= SPEED_FACTOR;
	printf("FPS: %.2f\n", fps);

	// OpenGL requires a VAO
	GLuint VAO;
	glGenVertexArrays(1, &VAO);
	glBindVertexArray(VAO);

	Shaders shaders;
	auto shadersProgram = shaders.getProgram();

	// Get uniform locations once
	GLint rgbLoc = glGetUniformLocation(shadersProgram, "rgb");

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

	while (true)
	{

		time_t start = time(NULL);

		AVPacket packet = {0};
		int readResult = 0;
		int packetsCnt = 0;
		// TODO: separate thread for rendering and decoding

		do
		{
			std::this_thread::sleep_for(std::chrono::milliseconds((int)(1000.0 / fps)));

			auto *frame = av_frame_alloc();

			auto *swFrame = av_frame_alloc();
			auto *rgbFrame = av_frame_alloc();

			rgbFrame->format = AV_PIX_FMT_RGB24;
			rgbFrame->width = width;
			rgbFrame->height = height;
			av_frame_get_buffer(rgbFrame, 32);

			++packetsCnt;
			readResult = av_read_frame(context, &packet);
			if (readResult != 0)
			{
				av_packet_unref(&packet);
				av_frame_free(&frame);
				av_frame_free(&rgbFrame);
				break;
			}

			if (packet.stream_index != video_stream)
			{
				av_packet_unref(&packet);
				av_frame_free(&frame);
				av_frame_free(&rgbFrame);
				continue;
			}

			if (avcodec_send_packet(codecCtx, &packet) != 0)
			{
				printf("Failed to send packet!\n");
				av_packet_unref(&packet);
				av_frame_free(&frame);
				av_frame_free(&rgbFrame);
				return;
			}

			int frameRes;
			if ((frameRes = avcodec_receive_frame(codecCtx, frame)) != 0)
			{
				av_packet_unref(&packet);
				av_frame_free(&frame);
				av_frame_free(&rgbFrame);
				if (frameRes == AVERROR(EAGAIN))
				{
					continue;
				}
				printf("Failed to receive frame! %d\n", frameRes);
				return;
			}

			VASurfaceID surfaceID = (VASurfaceID)(uintptr_t)frame->data[3];

			VAImage image;
			auto createImageStatus = vaCreateImage(vaDisplay, &format_list[0], width, height, &image);
			if (createImageStatus != VA_STATUS_SUCCESS)
			{
				printf("Failed to create image: %d\n", createImageStatus);
				return;
			}
			auto getImageStatus = vaGetImage(vaDisplay, surfaceID, 0, 0, codecCtx->width, codecCtx->height, image.image_id);
			if (getImageStatus != VA_STATUS_SUCCESS)
			{
				printf("Failed to get image status: %d\n", getImageStatus);
				return;
			}

			// We have a VAImage. Copy it to an opengl texture?
			VADRMPRIMESurfaceDescriptor prime_desc;
			vaExportSurfaceHandle(vaDisplay, surfaceID,
								  VA_SURFACE_ATTRIB_MEM_TYPE_DRM_PRIME_2,
								  VA_EXPORT_SURFACE_READ_ONLY,
								  &prime_desc);

			EGLAttrib img_attrs[] = {
				EGL_WIDTH, width,
				EGL_HEIGHT, height,
				EGL_LINUX_DRM_FOURCC_EXT, (EGLAttrib)prime_desc.layers[0].drm_format,
				EGL_DMA_BUF_PLANE0_FD_EXT, prime_desc.objects[0].fd,
				EGL_DMA_BUF_PLANE0_OFFSET_EXT, prime_desc.layers[0].object_index[0],
				EGL_DMA_BUF_PLANE0_PITCH_EXT, prime_desc.layers[0].pitch[0],
				// Add more planes if needed for planar formats
				EGL_NONE};

			EGLImage egl_image = eglCreateImage(display, EGL_NO_CONTEXT,
												EGL_LINUX_DMA_BUF_EXT, NULL, img_attrs);

			// 3. Create OpenGL texture from EGL image

			GLuint texture;
			glGenTextures(1, &texture);
			glBindTexture(GL_TEXTURE_2D, texture);

			glEGLImageTargetTexture2DOES(GL_TEXTURE_2D, egl_image);

			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

			glUseProgram(shadersProgram);
			glActiveTexture(GL_TEXTURE0);
			glBindTexture(GL_TEXTURE_2D, texture);

			glUniform1i(rgbLoc, 0);
			glDrawArrays(GL_TRIANGLES, 0, 3);
			eglSwapBuffers(display, surface);

			av_packet_unref(&packet);
			av_frame_free(&swFrame);
			av_frame_free(&frame);
			av_frame_free(&rgbFrame);

		} while (readResult == 0);

		av_seek_frame(context, -1, 0, AVSEEK_FLAG_BACKWARD);
	}

	avformat_close_input(&context);
}

Window create_window(Display *display, const Window &rootWindow, const XRRMonitorInfo &monitorInfo)
{
	XSetWindowAttributes attrs = {};
	attrs.override_redirect = true;
	// TODO: CWOverrideRedirect
	Window window = XCreateWindow(display, rootWindow, monitorInfo.x, monitorInfo.y, monitorInfo.width, monitorInfo.height, 0, CopyFromParent, InputOutput, CopyFromParent, 0, &attrs);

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

	EGLDisplay egl_display = eglGetDisplay((EGLNativeDisplayType)display);
	if (egl_display == EGL_NO_DISPLAY)
	{
		fprintf(stderr, "Failed to get EGL display\n");
		return -1;
	}

	EGLint major, minor;
	if (!eglInitialize(egl_display, &major, &minor))
	{
		fprintf(stderr, "Failed to initialize EGL\n");
		return -1;
	}

	EGLint config_attribs[] = {
		EGL_SURFACE_TYPE, EGL_WINDOW_BIT,
		EGL_RENDERABLE_TYPE, EGL_OPENGL_BIT,
		EGL_RED_SIZE, 8,
		EGL_GREEN_SIZE, 8,
		EGL_BLUE_SIZE, 8,
		EGL_DEPTH_SIZE, 16,
		EGL_NONE};

	EGLConfig config;
	EGLint num_configs;
	if (!eglChooseConfig(egl_display, config_attribs, &config, 1, &num_configs))
	{
		fprintf(stderr, "Failed to choose EGL config\n");
		return -1;
	}

	EGLSurface egl_surface = eglCreateWindowSurface(egl_display, config,
													(EGLNativeWindowType)window, NULL);
	if (egl_surface == EGL_NO_SURFACE)
	{
		fprintf(stderr, "Failed to create EGL surface\n");
		return -1;
	}

	eglBindAPI(EGL_OPENGL_API);

	EGLint context_attribs[] = {
		EGL_CONTEXT_MAJOR_VERSION, 3,
		EGL_CONTEXT_MINOR_VERSION, 3,
		EGL_NONE};

	EGLContext egl_context = eglCreateContext(egl_display, config, EGL_NO_CONTEXT, context_attribs);
	if (egl_context == EGL_NO_CONTEXT)
	{
		fprintf(stderr, "Failed to create EGL context\n");
		return -1;
	}

	// Make context current
	if (!eglMakeCurrent(egl_display, egl_surface, egl_surface, egl_context))
	{
		fprintf(stderr, "Failed to make EGL context current\n");
		return -1;
	}

	// Add this check
	EGLContext current = eglGetCurrentContext();
	if (current != egl_context)
	{
		fprintf(stderr, "Context not current!\n");
		return -1;
	}

	glewExperimental = GL_TRUE;
	int glewStatus = glewInit();
	if (glewStatus != GLEW_OK)
	{
		printf("Failed to init GLEW %s\n", glewGetErrorString(glewStatus));
		// return 1;
	}

	// while (true)
	// {
	glClearColor(0.15, 0.15, 0.15, 1.0);
	glClear(GL_COLOR_BUFFER_BIT);
	eglSwapBuffers(egl_display, egl_surface);

	load_and_render_video(egl_display, egl_context, egl_surface, wallpaperFile, monitorInfo.width, monitorInfo.height);

	return 0;
}
