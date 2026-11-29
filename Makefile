CC         ?= cc
CFLAGS     ?= -O2 -Wall -Wextra
LDLIBS     = -lm

TARGET     = matrix_cam
BENCH      = matrix_cam_bench
SRCS       = matrix_cam.c
BENCH_SRCS = $(SRCS) framestats.c
HDRS       = $(wildcard *.h)

# Virtual camera settings
VIDEO_NR   ?= 10
CARD_LABEL ?= matrix cam
VIDEO_SIZE ?= 920x720
FPS        ?= 30
DEVICE     = /dev/video$(VIDEO_NR)

.PHONY: all bench clean load unload list run run-bench play

all: $(TARGET)

bench: $(BENCH)

$(TARGET): $(SRCS) $(HDRS)
	$(CC) $(CFLAGS) -o $@ $(SRCS) $(LDLIBS)

$(BENCH): $(BENCH_SRCS) $(HDRS)
	$(CC) $(CFLAGS) -DBENCHMARK=1 -o $@ $(BENCH_SRCS) $(LDLIBS)

# --- v4l2loopback helpers

load:
	@if [ -e $(DEVICE) ]; then \
		echo "$(DEVICE) already exists"; \
	else \
		sudo modprobe v4l2loopback devices=1 video_nr=$(VIDEO_NR) \
			card_label="$(CARD_LABEL)" exclusive_caps=1; \
	fi

unload:
	sudo modprobe -r v4l2loopback

list:
	sudo v4l2loopback-ctl list

run: $(TARGET) load
	./$(TARGET)

run-bench: $(BENCH) load
	./$(BENCH)

play:
	ffplay -f v4l2 -framerate $(FPS) -video_size $(VIDEO_SIZE) $(DEVICE)

clean:
	rm -f $(TARGET) $(BENCH)
