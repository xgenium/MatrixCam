#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <fcntl.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <linux/videodev2.h>
#include <stdbool.h>
#include <unistd.h>

#ifdef BENCHMARK
#include "framestats.h"
#endif

#include "matrix_cam.h"

#define STB_TRUETYPE_IMPLEMENTATION
#include "stb_truetype.h"

bool running = true;

const int img_width = 920;
const int img_height = 720;

// if font size is too large, rendered glyphs can be
// larger than block size
const float font_size = 10.0f;

// block size of pixels for 1 character
const int block_w = 5;
const int block_h = 10; // account for tall text

const char *ramp = " .:-=+*10#";
const int num_chars = 10;

unsigned char font_bitmap[512 * 512]; // a big sheet of all characters
stbtt_bakedchar baked_chars[96]; // metadata for ASCII 32...126

void cleanup(void *ascii_frame, void *frame_buff, void *mmaped_buffers, int reqbuf_count)
{
    struct buffer *buffers = (struct buffer*) mmaped_buffers;
    free(frame_buff);
    free(ascii_frame);
    for (int i = 0; i < reqbuf_count; i++) {
        munmap(buffers[i].start, buffers[i].length);
    }
}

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
                video_buf[pos] = 0;
                video_buf[pos+1] = pixel;
                video_buf[pos+2] = 0;
            }
        }
    }
}

void setup_v4l2_fmt(int width, int height, struct v4l2_format *fmt,
        enum v4l2_buf_type buf_type, unsigned long img_format)
{
    fmt->fmt.pix.width = width;
    fmt->fmt.pix.height = height;
    fmt->fmt.pix.pixelformat = img_format;
    fmt->type = buf_type;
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


static int read_num_from_input(int *n)
{
    const int size = 50;
    char input_buff[size];
    if (fgets(input_buff, size, stdin) == NULL) {
        fprintf(stderr, "Failed to read input\n");
        return -1;
    }

    if (sscanf(input_buff, "%d", n) == 0) {
        fprintf(stderr, "Failed to parse number from input\n");
        return -1;
    }

    return 0;
}

int main()
{
#ifdef BENCHMARK
    FrameStats fs;
    fs_init(&fs, 300);
    size_t fs_res_line_len = 256;
    char fs_res_line[fs_res_line_len];
    double time_ms_now;
    double last_fstats_compute_time_ms = 0;
    double compute_interval_ms = 1 * 1000; // 1s

    // setup time
    double start_time_ms = fs_ns_to_ms(fs_now_ns());
#endif

    int phys_cam_n = 1, virt_cam_n = 10; // default

    printf("Enter physical camera (for input) number (default %d): ", phys_cam_n);
    if (read_num_from_input(&phys_cam_n) == -1) {
        exit(EXIT_FAILURE);
    }

    printf("Enter virtual camera (for output) number (default %d): ", virt_cam_n);
    if (read_num_from_input(&virt_cam_n) == -1) {
        exit(EXIT_FAILURE);
    }

    // ---- setup camera
    const int dev_name_size = 100;
    char dev_name[dev_name_size];

    snprintf(dev_name, dev_name_size, "/dev/video%d", phys_cam_n);
    int cam_fd = open(dev_name, O_RDWR);
    if (cam_fd == -1) {
        perror("cam_fd");
        exit(EXIT_FAILURE);
    }

    snprintf(dev_name, dev_name_size, "/dev/video%d", virt_cam_n);
    printf("%s\n", dev_name);
    int output_cam_fd = open(dev_name, O_WRONLY);
    if (output_cam_fd == -1) {
        perror("output_cam_fd");
        exit(EXIT_FAILURE);
    }

    init_font("./CourierPrime-Regular.ttf", font_size);

    // ---- setup v4l2 format
    struct v4l2_format fmt_input = {0};
    setup_v4l2_fmt(img_width, img_height, &fmt_input, V4L2_BUF_TYPE_VIDEO_CAPTURE,
            V4L2_PIX_FMT_YUYV);

    struct v4l2_format fmt_output = {0};
    setup_v4l2_fmt(img_width, img_height, &fmt_output, V4L2_BUF_TYPE_VIDEO_OUTPUT,
            V4L2_PIX_FMT_RGB24);

    if (-1 == ioctl(cam_fd, VIDIOC_S_FMT, &fmt_input)) {
        perror("VIDIOC_S_FMT input_cam");
        exit(EXIT_FAILURE);
    }

    if (-1 == ioctl(output_cam_fd, VIDIOC_S_FMT, &fmt_output)) {
        perror("VIDIOC_S_FMT output_cam");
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

#ifdef BENCHMARK
    printf("Setup time: %.2f\n", fs_ns_to_ms(fs_now_ns()) - start_time_ms);
#endif

    // ---- main loop
    while (running) {
        struct v4l2_buffer buf = {0};
        buf.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
        buf.memory = V4L2_MEMORY_MMAP;

        if (ioctl(cam_fd, VIDIOC_DQBUF, &buf) == -1) {
            perror("VIDIOC_DQBUF");
            exit(EXIT_FAILURE);
        }

        void *frame_data = buffers[buf.index].start;
        unsigned char *pixel = (unsigned char*) frame_data;

        memset(video_buffer, 0, video_buffer_size);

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
                        sum += pixel[px_y * fmt_input.fmt.pix.bytesperline + px_x * 2];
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

        if (write(output_cam_fd, video_buffer, video_buffer_size) == -1) {
            perror("write failed");
        }

#ifdef BENCHMARK
        time_ms_now = fs_ns_to_ms(fs_now_ns());
        fs_tick(&fs);
        if ((time_ms_now - last_fstats_compute_time_ms) > compute_interval_ms) {
            FrameStatsResult r;
            if (fs_compute(&fs, &r) == 0) {
                if (fs_format_stats(fs_res_line, fs_res_line_len, &r)
                                                >= fs_res_line_len) {
                    printf("Increase fstat line size\n");
                } else {
                    printf("%s\n", fs_res_line);
                }
            }
            last_fstats_compute_time_ms = time_ms_now;
        }
#endif

        if (ioctl(cam_fd, VIDIOC_QBUF, &buf) == -1) {
            perror("VIDIOC_QBUF");
            exit(EXIT_FAILURE);
        }
    }

    cleanup(ascii_frame, video_buffer, buffers, reqbuf.count);
#ifdef BENCHMARK
    fs_destroy(&fs);
#endif

    return 0;
}
