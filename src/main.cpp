#include <X11/Xlib.h>
#include <GL/glew.h>
#include <GL/glx.h>
#include <GL/gl.h>
#include <thread>
#include <chrono>
#include <X11/Xlib.h>
#include <X11/extensions/Xrandr.h>

extern "C"
{
#include <libavformat/avformat.h>
#include <libavcodec/avcodec.h>
#include <libswscale/swscale.h>
#include <libavutil/pixdesc.h>
}

#include "av_err2str_fix.h"

#define SPEED_FACTOR 1

// TODO: rebuild ffmpeg and strip unused stuff for lower RAM usage

void load_and_render_video(Display *display, const Window &window, int width, int height)
{
	AVFormatContext *context = NULL;
	AVDictionary *options = NULL;

	int result = avformat_open_input(&context, "./wallpaper.mp4", nullptr, &options);

	if (result != 0)
	{
		printf("Failed to load file: %s\n", av_err2str(result));
	}

	if (avformat_find_stream_info(context, NULL) < 0)
	{
		printf("Failed to find stream info\n");
		return;
	}

	auto video_stream = av_find_best_stream(context, AVMEDIA_TYPE_VIDEO, -1, -1, NULL, 0);
	auto stream = context->streams[video_stream];

	auto origin_par = context->streams[video_stream]->codecpar;
	auto codec = avcodec_find_decoder(origin_par->codec_id);
	auto codecCtx = avcodec_alloc_context3(codec);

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
	printf("FPS: %f\n", fps);

	// OpenGL requires a VAO
	GLuint VAO;
	glGenVertexArrays(1, &VAO);
	glBindVertexArray(VAO);

	// OpenGL stuff
	GLuint rgbTexture;
	glGenTextures(1, &rgbTexture);

	const char *vertexShaderSource = R"hlsl(
#version 330 core

void main()
{
	if (gl_VertexID == 1) {
		gl_Position = vec4(-4, 4, 0, 1.0);
		} else if (gl_VertexID == 2) {
		gl_Position = vec4(-4, -4, 0, 1.0);
	} else {
		gl_Position = vec4(4, 0, 0, 1.0);
	}
}
	)hlsl";

	unsigned int vertexShader;
	vertexShader = glCreateShader(GL_VERTEX_SHADER);

	glShaderSource(vertexShader, 1, &vertexShaderSource, NULL);
	glCompileShader(vertexShader);

	// fragment shader
	const char *fragShaderSource = R"hlsl(
#version 400

uniform sampler2D rgb;

void main()
{
	ivec2 size = textureSize(rgb, 0);
 	ivec2 ij = ivec2(gl_FragCoord.x, size.y - gl_FragCoord.y);
 	vec4 pixelRGB = texelFetch(rgb, clamp(ij, ivec2(0), size), 0);

	gl_FragColor = vec4(pixelRGB.x, pixelRGB.y, pixelRGB.z, 1.0);
}

)hlsl";

	unsigned int fragShader;
	fragShader = glCreateShader(GL_FRAGMENT_SHADER);

	glShaderSource(fragShader, 1, &fragShaderSource, NULL);
	glCompileShader(fragShader);

	int program = glCreateProgram();
	glAttachShader(program, vertexShader);
	glAttachShader(program, fragShader);
	glLinkProgram(program);

	glDeleteShader(vertexShader);
	glDeleteShader(fragShader);

	// Setup Y texture
	glBindTexture(GL_TEXTURE_2D, rgbTexture);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

	glBindTexture(GL_TEXTURE_2D, rgbTexture);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB8, width, height, 0, GL_RGB, GL_UNSIGNED_BYTE, NULL);

	// Get uniform locations once
	GLint yLoc = glGetUniformLocation(program, "rgb");

	while (true)
	{

		time_t start = time(NULL);

		AVPacket packet = {0};
		int readResult = 0;
		int packetsCnt = 0;
		// TODO: separate thread for rendering and decoding

		do
		{
			auto *frame = av_frame_alloc();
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

			// render the frame
			enum AVPixelFormat pix_fmt = AV_PIX_FMT_RGB24;
			// TODO: dynamic height/width
			// TODO: multi-monitor support
			auto *swsContext = sws_getContext(codecCtx->width, codecCtx->height, codecCtx->pix_fmt, width, height, AV_PIX_FMT_RGB24, SWS_BICUBIC, NULL, NULL, NULL);
			int height = sws_scale(swsContext, frame->data, frame->linesize, 0, codecCtx->height,
								   rgbFrame->data, rgbFrame->linesize);

			uint8_t *rgbArr = rgbFrame->data[0];
			sws_freeContext(swsContext);

			glActiveTexture(GL_TEXTURE0);
			glBindTexture(GL_TEXTURE_2D, rgbTexture);
			glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, width, height, GL_RGB, GL_UNSIGNED_BYTE, rgbArr);

			glUseProgram(program);

			glDrawArrays(GL_TRIANGLES, 0, 3);
			glXSwapBuffers(display, window);

			av_packet_unref(&packet);
			av_frame_free(&frame);
			av_frame_free(&rgbFrame);

			std::this_thread::sleep_for(std::chrono::milliseconds((int)(1000.0 / fps)));
		} while (readResult == 0);

		av_seek_frame(context, -1, 0, AVSEEK_FLAG_BACKWARD);
	}

	avformat_close_input(&context);
	avcodec_close(codecCtx);
}

int main(int argc, char *argv[])
{
	int iMonitor = 0;
	if (argc > 1)
	{
		// First arg is monitor index
		iMonitor = atoi(argv[1]);
	}

	printf("Using monitor %d\n", iMonitor);

	Display *display = XOpenDisplay(NULL);
	if (display == NULL)
	{
		fprintf(stderr, "Failed to initialize display");
		return EXIT_FAILURE;
	}

	int screen = DefaultScreen(display);
	int width = DisplayWidth(display, screen);
	int height = DisplayHeight(display, screen);

	Window rootWindow = DefaultRootWindow(display);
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

	XSetWindowAttributes attrs = {};
	attrs.override_redirect = true;

	Window window = XCreateWindow(display, rootWindow, monitorInfo.x, monitorInfo.y, monitorInfo.width, monitorInfo.height, 0, CopyFromParent, InputOutput, CopyFromParent, CWOverrideRedirect, &attrs);

	XStoreName(display, window, "xanimated");
	XLowerWindow(display, window);
	XMapWindow(display, window);

	int attribs[] = {GLX_RGBA, GLX_DEPTH_SIZE, 24, GLX_DOUBLEBUFFER, None};
	XVisualInfo *visual = glXChooseVisual(display, 0, attribs);

	GLXContext gl_context = glXCreateContext(display, visual, 0, True);
	glXMakeCurrent(display, window, gl_context);
	XFree(visual);

	if (glewInit() != GLEW_OK)
	{
		printf("Failed to init GLEW");
		return 1;
	}

	glClearColor(0.15, 0.15, 0.15, 1.0);
	glClear(GL_COLOR_BUFFER_BIT);
	load_and_render_video(display, window, monitorInfo.width, monitorInfo.height);

	return 0;
}
