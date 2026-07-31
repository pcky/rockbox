/* Phase 0 spike: a stand-in "codec" built as an emscripten SIDE_MODULE.
 * Exports __header the same way Rockbox codecs do, so the main module can find
 * it with dlsym().
 */
#include <math.h>
#include <stddef.h>

#include "codec_api.h"

/* Provided by the main module -- proves side -> main symbol resolution. */
extern int host_add(int a, int b);

static int sine_decode(short *buf, int count)
{
    for (int i = 0; i < count; i++)
        buf[i] = (short)(10000.0 * sin(2.0 * M_PI * i / 8.0));

    return count;
}

static int sine_sum_via_host(int a, int b)
{
    return host_add(a, b);
}

/* Rockbox looks this symbol up by name; keep it exported and unmangled. */
__attribute__((used, visibility("default")))
struct codec_header __header = {
    .lc_hdr = {
        .magic = CODEC_MAGIC,
        .target_id = 0,
        .api_version = 1,
        .load_addr = NULL,
        .end_addr = NULL,
    },
    .name = "spike sine codec",
    .decode = sine_decode,
    .sum_via_host = sine_sum_via_host,
};
