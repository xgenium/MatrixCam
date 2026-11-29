#ifndef FRAMESTATS_H
#define FRAMESTATS_H

#include <stddef.h>
#include <stdint.h>

// Not thread-safe

typedef struct {
    uint64_t *samples;      // ring buffer of frame times, ns
    uint64_t *scratch;      // work buffer for sorting in fs_compute()
    size_t    capacity;     // max samples kept
    size_t    count;        // valid samples (<= capacity)
    size_t    head;         // next write position
    uint64_t  last_ts_ns;   // timestamp of previous fs_tick()
    int       has_last;     // 0 until first fs_tick()
} FrameStats;

typedef struct {
    size_t samples;         // number of frames the stats are based on
    double fps;             // frames / total time of the window
    double min_ms;
    double max_ms;
    double avg_ms;
    double p50_ms;
    double p95_ms;
    double p99_ms;
} FrameStatsResult;

// Helpers

// Monotonic time in nanoseconds (CLOCK_MONOTONIC)
uint64_t fs_now_ns();

double fs_ns_to_ms(uint64_t ns);

// Sort an array of uint64_t ascending
void fs_sort_u64(uint64_t *a, size_t n);

/*
 * Percentile of an ALREADY SORTED array using the nearest-rank method.
 * p is in [0, 100]. Returns 0 if n == 0.
 */
uint64_t fs_percentile_sorted(const uint64_t *sorted, size_t n, double p);

// API

// Returns 0 on success, -1 on bad argument / allocation failure
int  fs_init(FrameStats *fs, size_t capacity);
void fs_destroy(FrameStats *fs);

// Drop all samples
void fs_reset(FrameStats *fs);

// Record one frame time directly; in ns
void fs_push_ns(FrameStats *fs, uint64_t frame_ns);

/*
 * Call once per frame. Measures time since the previous call and stores it.
 * The very first call only sets the reference time and records nothing
 */
void fs_tick(FrameStats *fs);

/*
 * Compute statistics over the current window.
 * Returns 0 on success, -1 if there are no samples yet.
 * Cost is O(n log n); call it ~once per second, not every frame
 */
int fs_compute(const FrameStats *fs, FrameStatsResult *out);

/*
 * Format fs_compute results to buf.
 * Use only after successful fs_compute.
 * Returns len or more if output was truncated
 */
int fs_format_stats(char *buf, size_t len, FrameStatsResult *res);

#endif
