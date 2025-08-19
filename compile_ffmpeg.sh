#!/bin/bash
echo "Cloning ffmpeg"
git clone https://git.ffmpeg.org/ffmpeg.git ffmpeg
rm -r ffmpeg/.git
cd ffmpeg
./configure --disable-everything --enable-decoder=h264 \
	--enable-demuxer=mov --enable-demuxer=mp4 --enable-protocol=file \
	--enable-hwaccel=h264_vaapi --enable-vaapi --enable-decoder=h264_vaapi
make -j 12

echo "Done!"