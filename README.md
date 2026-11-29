# MatrixCam
MatrixCam is a Linux V4L2 “ASCII-art camera” program written in C. It reads frames from a real webcam device, converts each block of pixels into an ASCII character based on brightness, then renders those characters (using stb_truetype.h) back into a green, text-looking video frame and writes it to a V4L2 output device (a virtual camera) made with v4l2loopback. It's named "MatrixCam" because green colour and 1 and 0 gives off matrix vibes.

## Demo
https://github.com/user-attachments/assets/c0fc4ea5-4c9a-4351-930a-ad4a576e32b2

## Build and Run
On Fedora: ensure v4l-utils and v4l2loopback-utils are installed

### Quick start (with make)

```bash
make run     # builds, creates the virtual webcam (/dev/video10), starts matrix_cam
make play    # preview the virtual camera with ffplay
```

Your virtual camera will also show up in apps like Discord.

| Command           | What it does                                                         |
|-------------------|----------------------------------------------------------------------|
| `make`            | Builds `matrix_cam`                                                  |
| `make load`       | Loads v4l2loopback and creates the virtual webcam (skips if present) |
| `make run`        | Builds, runs `make load`, then starts `matrix_cam`                   |
| `make play`       | Previews the virtual camera with `ffplay`                            |
| `make list`       | Lists v4l2loopback devices                                           |
| `make unload`     | Unloads the v4l2loopback module                                      |
| `make bench`      | Builds `matrix_cam_bench` with benchmarking enabled                  |
| `make run-bench`  | Builds the benchmark binary, loads the module, and runs it           |
| `make clean`      | Removes the built binaries                                           |

The `load`, `unload` and `list` targets use `sudo`.

Settings can be overridden on the command line:

```bash
make load VIDEO_NR=12 CARD_LABEL="my cam"
make play VIDEO_NR=12 VIDEO_SIZE=1280x720 FPS=60
```

### Manual setup

If you'd rather run the steps yourself, create a virtual webcam device (`/dev/video10`) using v4l2loopback and run the program:

```bash
sudo modprobe v4l2loopback devices=1 video_nr=10 card_label="matrix cam" exclusive_caps=1
./matrix_cam
```

Then you can find your virtual camera in apps like Discord or test it out using ffplay:

```bash
ffplay -f v4l2 -framerate 30 -video_size 920x720 /dev/video10
```

### Troubleshooting

If no virtual camera appeared, check which ones exist (`make list`):

```bash
sudo v4l2loopback-ctl list
```

If you see something like OBS Virtual Camera, close it by unloading the module (`make unload`):

```bash
sudo modprobe -r v4l2loopback
```

Then try everything again (if something else doesn't work, then this is your challenge to find out how to fix it).

## Optional: Benchmarking

The program can optionally measure its own performance. This is off by default
and enabled by defining `BENCHMARK` at compile time. `make bench` does this for
you and builds a separate `matrix_cam_bench` binary:

```bash
make bench
./matrix_cam_bench    # or: make run-bench
```

When enabled, it measures:

- FPS
- avg/min/max frame time
- p50/p95/p99
- Setup time

You can also build it manually:

```bash
cc -DBENCHMARK=1 -o matrix_cam_bench matrix_cam.c framestats.c -lm
```

Have fun!
