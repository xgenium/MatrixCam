#include <SDL3/SDL_pixels.h>
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <fcntl.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <linux/videodev2.h>
#include <stdbool.h>
#include <SDL3/SDL.h>

#include "ascii_cam.h"

#define STB_TRUETYPE_IMPLEMENTATION
#include "stb_truetype.h"

bool running = true;

const int img_width = 640;
const int img_height = 480;

// if float size is too large, rendered glyphs can be
// larger than block size
const float font_size = 12.0f;

// block size of pixels for 1 character
const int block_w = 6;
const int block_h = 12; // account for tall text

const char *ramp = " .:-=+*#%@"; // 10 characters from light to dark
const int num_chars = 10;

const int ascii_rows = img_width / block_w;
const int ascii_cols = img_height / block_h;

unsigned char font_bitmap[512 * 512]; // a big sheet of all characters
stbtt_bakedchar baked_chars[96]; // metadata for ASCII 32...126

void init_font(const char *font_path, float font_size)
{
    FILE* f = fopen(font_path, "rb");
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    unsigned char* ttf_buffer = malloc(size);
    fread(ttf_buffer, 1, size, f);
    fclose(f);

    stbtt_BakeFontBitmap(ttf_buffer, 0, font_size, font_bitmap, 512, 512, 32, 96, baked_chars);

    free(ttf_buffer);
}

void draw_char(unsigned char *video_buf, int buf_w, int buf_h, char c, int x, int y)
{
    if (c < 32 || c > 127) return; // only handle printable ASCII

    stbtt_bakedchar *b = &baked_chars[c - 32];

    for (int j = 0; j < (b->y1 - b->y0); j++) {
        for (int i = 0; i < (b->x1 - b->x0); i++) {
            unsigned char pixel = font_bitmap[(b->y0 + j) * 512 + (b->x0 + i)];

            // destination pixel in the video frame
            int out_x = x + i + b->xoff;
            int out_y = y + j + b->yoff;

            if (out_x >= 0 && out_x < buf_w && out_y >= 0 && out_y < buf_h) {
                // MULTIPLY BY 3 FOR RGB
                int pos = (out_y * buf_w + out_x) * 3;
                video_buf[pos] = pixel;
                video_buf[pos+1] = pixel;
                video_buf[pos+2] = pixel;
            }
        }
    }
}

static void flip_uints(unsigned char *a, unsigned char *b)
{
    *a ^= *b;
    *b ^= *a;
    *a ^= *b;
}

static unsigned char clamp(unsigned char val, unsigned char min, unsigned char max)
{
    if (val < min) val = min;
    if (val > max) val = max;
    return val;
}

void setup_v4l2_fmt(int width, int height, struct v4l2_format *fmt)
{
    fmt->fmt.pix.width = width;
    fmt->fmt.pix.height = height;
    fmt->fmt.pix.pixelformat = V4L2_PIX_FMT_YUYV;
    fmt->type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
}

void setup_v4l2_reqbuf(int count, struct v4l2_requestbuffers *reqbuf)
{
    reqbuf->type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    reqbuf->memory = V4L2_MEMORY_MMAP;
    reqbuf->count = count;
}

// setup v4l2 buffers and mmap them to local buffers
void setup_v4l2_buffers(int cam_fd, int reqbuf_count, enum v4l2_buf_type buf_type, struct buffer *buffers)
{
    for (int i = 0; i < reqbuf_count; i++) {
        struct v4l2_buffer buf = {0};

        buf.type = buf_type;
        buf.memory = V4L2_MEMORY_MMAP;
        buf.index = i;

        if (-1 == ioctl(cam_fd, VIDIOC_QUERYBUF, &buf)) {
            perror("VIDIOC_QUERYBUF");
            exit(EXIT_FAILURE);
        }

        buffers[i].length = buf.length;

        buffers[i].start = mmap(NULL, buf.length,
                PROT_READ | PROT_WRITE,
                MAP_SHARED,
                cam_fd, buf.m.offset);

        if (buffers[i].start == MAP_FAILED) {
            perror("mmap");
            exit(EXIT_FAILURE);

        }

        if (ioctl(cam_fd, VIDIOC_QBUF, &buf) == -1) {
            perror("VIDIOC_QBUF in setup");
            exit(EXIT_FAILURE);
        }
    }
}

char brightness_to_ascii(int brightness)
{
    return ramp[brightness * (num_chars - 1) / 255];
}

int main()
{
    // ---- setup camera
    int cam_fd = open("/dev/video0", O_RDWR);

    init_font("./CourierPrime-Regular.ttf", font_size);

    // ---- setup v4l2 format
    struct v4l2_format fmt = {0};
    setup_v4l2_fmt(img_width, img_height, &fmt);

    if (-1 == ioctl(cam_fd, VIDIOC_S_FMT, &fmt)) {
        perror("VIDIOC_S_FMT");
        exit(EXIT_FAILURE);
    }

    // ---- setup v4l2 request buffers
    struct v4l2_requestbuffers reqbuf = {0};
    setup_v4l2_reqbuf(10, &reqbuf);

    if (-1 == ioctl(cam_fd, VIDIOC_REQBUFS, &reqbuf)) {
        perror("VIDIOC_REQBUFS");
        exit(EXIT_FAILURE);
    }

    // ioctl can change buffer count
    if (reqbuf.count < 5) {
        printf("Not enough buffer memory\n");
        exit(EXIT_FAILURE);
    }

    // buffers for frames
    struct buffer *buffers;

    buffers = calloc(reqbuf.count, sizeof(*buffers));
    assert(buffers != NULL);

    // ---- setup v4l2 buffers and mmap local buffers with them
    setup_v4l2_buffers(cam_fd, reqbuf.count, reqbuf.type, buffers);

    // ---- start streaming
    enum v4l2_buf_type type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    if (ioctl(cam_fd, VIDIOC_STREAMON, &type) == -1) {
        perror("VIDIOC_STREAMON");
        exit(EXIT_FAILURE);
    }

    // ---- init output video buffer
    size_t video_buffer_size = img_width * img_height * 3; // 3 bytes for rgb
    unsigned char *video_buffer = (unsigned char*)malloc(video_buffer_size);
    assert(video_buffer != NULL);

    // ---- init ascii frame
    int cols = img_width / block_w;
    int rows = img_height / block_h;
    size_t ascii_frame_size = rows * cols;
    unsigned char *ascii_frame = (unsigned char*)malloc(ascii_frame_size);
    assert(ascii_frame != NULL);

    // ---- init SDL window
    SDL_Window *window, *orig_window; // remove second window later
    SDL_Renderer *renderer, *orig_renderer;
    SDL_Texture *screenTexture, *orig_texture;

    SDL_Init(SDL_INIT_VIDEO);

    if (!SDL_CreateWindowAndRenderer("webcam view", img_width, img_height, SDL_WINDOW_RESIZABLE, &window, &renderer)) {
        SDL_LogError(SDL_LOG_CATEGORY_ERROR, "failed to create window: %s\n", SDL_GetError());
        return EXIT_FAILURE;
    }

    if (!SDL_CreateWindowAndRenderer("webcam view", img_width, img_height, SDL_WINDOW_RESIZABLE, &orig_window, &orig_renderer)) {
        SDL_LogError(SDL_LOG_CATEGORY_ERROR, "failed to create window: %s\n", SDL_GetError());
        return EXIT_FAILURE;
    }

    screenTexture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGB24,
                                SDL_TEXTUREACCESS_STREAMING, img_width, img_height);
    orig_texture = SDL_CreateTexture(orig_renderer, SDL_PIXELFORMAT_YUY2,
                                SDL_TEXTUREACCESS_STREAMING, img_width, img_height);

    // ---- main loop
    while (running) {
        struct v4l2_buffer buf = {0};
        buf.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
        buf.memory = V4L2_MEMORY_MMAP;

        if (ioctl(cam_fd, VIDIOC_DQBUF, &buf) == -1) {
            perror("VIDIOC_DQBUF");
            exit(EXIT_FAILURE);
        }

        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_EVENT_QUIT) {
                running = false;
            }
        }

        void *frame_data = buffers[buf.index].start;
        unsigned char *pixel = (unsigned char*) frame_data;

        memset(video_buffer, 0, video_buffer_size);
        memset(ascii_frame, 0, ascii_frame_size);

        for (int r = 0; r < rows; r++) {
            for (int c = 0; c < cols; c++) {

                int sum = 0;
                // average all Y values in this block
                for (int yy = 0; yy < block_h; yy++) {
                    for (int xx = 0; xx < block_w; xx++) {
                        int px_x = c * block_w + xx;
                        int px_y = r * block_h + yy;
                        // formula to find Y byte in YUYV:
                        // (y + yy) * pitch + (x + xx) * 2
                        sum += pixel[px_y * fmt.fmt.pix.bytesperline + px_x * 2];
                    }
                }

                int avg_y = sum / (block_w * block_h);
                ascii_frame[c + cols * r] = brightness_to_ascii(avg_y);
            }
        }

        for (int r = 0; r < rows; r++) {
            for (int c = 0; c < cols; c++) {
                char character = ascii_frame[c + cols * r];
                draw_char(video_buffer, img_width, img_height, character,
                        c * block_w, r * block_h);
            }
        }

        SDL_UpdateTexture(screenTexture, NULL, video_buffer, img_width * 3);
        SDL_RenderTexture(renderer, screenTexture, NULL, NULL);
        SDL_RenderPresent(renderer);

        SDL_UpdateTexture(orig_texture, NULL, frame_data, fmt.fmt.pix.bytesperline);
        SDL_RenderTexture(orig_renderer, orig_texture, NULL, NULL);
        SDL_RenderPresent(orig_renderer);

        if (ioctl(cam_fd, VIDIOC_QBUF, &buf) == -1) {
            perror("VIDIOC_QBUF");
            exit(EXIT_FAILURE);
        }
    }

    free(video_buffer);
    free(ascii_frame);

    SDL_DestroyWindow(window);
    SDL_Quit();

    return 0;
}
