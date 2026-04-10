#ifndef ASCII_CAM_H
#define ASCII_CAM_H

#include <linux/videodev2.h>
#include <stdlib.h>

struct buffer {
    void *start;
    size_t length;
};

void cleanup(void *ascii_frame, void *frame_buff, void *mmaped_buffers, int reqbuf_count);

void init_font(const char *font_path, float font_size);

void draw_char(unsigned char *video_buf, int buf_w, int buf_h, char c, int x, int y);

void setup_v4l2_fmt(int width, int height, struct v4l2_format *fmt,
        enum v4l2_buf_type buf_type, unsigned long img_format);

void setup_v4l2_reqbuf(int count, struct v4l2_requestbuffers *reqbuf);

void setup_v4l2_buffers(int cam_fd, int reqbuf_count, enum v4l2_buf_type buf_type, struct buffer *buffers);

char brightness_to_ascii(int brightness);

#endif
