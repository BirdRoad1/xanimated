# xanimated

A lightweight animated wallpaper program for X11 on Linux.

Tested on Debian 12 using i3 WM.

## Setup

### Dependencies

```bash
sudo apt install libx11-dev libavformat-dev libglew-dev libswscale-dev libxrandr-dev libgtkmm-3.0-dev libgtk-3-dev
```

### Compiling ffmpeg

```bash
chmod +x compile_ffmpeg.sh && ./compile_ffmpeg.sh
```

### Compiling

```
cmake . && make
```

## Usage

```bash
./xanimated FILE [monitor]
```
