#include "framestats.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <stdio.h>

#define RESULT_FMT "%.1f fps avg %.2f min %.2f max %.2f p50 %.2f p95 %.2f p99 %.2f ms\n"
#define RESULT_ARGS(r) (r)->fps, (r)->avg_ms, (r)->min_ms, (r)->max_ms, \
                       (r)->p50_ms, (r)->p95_ms, (r)->p99_ms


// Helpers

uint64_t fs_now_ns(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
}

double fs_ns_to_ms(uint64_t ns)
{
    return (double)ns / 1e6;
}

static int cmp_u64(const void *a, const void *b)
{
    uint64_t x = *(const uint64_t *)a;
    uint64_t y = *(const uint64_t *)b;
    return (x > y) - (x < y);
}

void fs_sort_u64(uint64_t *a, size_t n)
{
    if (n > 1)
        qsort(a, n, sizeof *a, cmp_u64);
}

uint64_t fs_percentile_sorted(const uint64_t *sorted, size_t n, double p)
{
    if (n == 0)
        return 0;
    if (p < 0.0)   p = 0.0;
    if (p > 100.0) p = 100.0;

    // epsilon guards against floating point error (e.g. 0.99 * 100 = 99.00000000000001)
    size_t rank = (size_t)ceil(p / 100.0 * (double)n - 1e-9);
    if (rank < 1) rank = 1;
    if (rank > n) rank = n;
    return sorted[rank - 1];
}

// API

int fs_init(FrameStats *fs, size_t capacity)
{
    if (!fs || capacity == 0)
        return -1;

    memset(fs, 0, sizeof *fs);
    fs->samples = malloc(capacity * sizeof *fs->samples);
    fs->scratch = malloc(capacity * sizeof *fs->scratch);
    if (!fs->samples || !fs->scratch) {
        free(fs->samples);
        free(fs->scratch);
        memset(fs, 0, sizeof *fs);
        return -1;
    }
    fs->capacity = capacity;
    return 0;
}

void fs_destroy(FrameStats *fs)
{
    if (!fs)
        return;
    free(fs->samples);
    free(fs->scratch);
    memset(fs, 0, sizeof *fs);
}

void fs_reset(FrameStats *fs)
{
    fs->count = 0;
    fs->head = 0;
    fs->has_last = 0;
}

void fs_push_ns(FrameStats *fs, uint64_t frame_ns)
{
    fs->samples[fs->head] = frame_ns;
    fs->head = (fs->head + 1) % fs->capacity;
    if (fs->count < fs->capacity)
        fs->count++;
}

void fs_tick(FrameStats *fs)
{
    uint64_t now = fs_now_ns();
    if (fs->has_last)
        fs_push_ns(fs, now - fs->last_ts_ns);
    fs->last_ts_ns = now;
    fs->has_last = 1;
}

int fs_compute(const FrameStats *fs, FrameStatsResult *out)
{
    if (!fs || !out || fs->count == 0)
        return -1;

    size_t n = fs->count;
    uint64_t sum = 0;

    memcpy(fs->scratch, fs->samples, n * sizeof *fs->samples);
    fs_sort_u64(fs->scratch, n);

    for (size_t i = 0; i < n; i++)
        sum += fs->scratch[i];

    double avg_ns = (double)sum / (double)n;

    out->samples = n;
    out->min_ms  = fs_ns_to_ms(fs->scratch[0]);
    out->max_ms  = fs_ns_to_ms(fs->scratch[n - 1]);
    out->avg_ms  = avg_ns / 1e6;
    out->p50_ms  = fs_ns_to_ms(fs_percentile_sorted(fs->scratch, n, 50.0));
    out->p95_ms  = fs_ns_to_ms(fs_percentile_sorted(fs->scratch, n, 95.0));
    out->p99_ms  = fs_ns_to_ms(fs_percentile_sorted(fs->scratch, n, 99.0));
    out->fps     = avg_ns > 0.0 ? 1e9 / avg_ns : 0.0;
    return 0;
}

int fs_format_stats(char *buf, size_t len, FrameStatsResult *res)
{
    return snprintf(buf, len, RESULT_FMT, RESULT_ARGS(res));
}
