/* Phase 0 spike: prove emscripten dlopen() of a SIDE_MODULE works, so that
 * Rockbox's codec/plugin loading (firmware/load_code.c) can be implemented on
 * top of it.
 *
 * This mirrors the shape of the real thing:
 *   os_lc_open()   -> dlopen()
 *   lc_get_header() -> dlsym(handle, "__header")
 *   lc_close()      -> dlclose()
 * See firmware/target/hosted/sdl/load_code-sdl.c for the SDL equivalent.
 */
#include <stdio.h>
#include <string.h>
#include <dlfcn.h>

#include "codec_api.h"

/* Mirrors os_lc_open() in load_code-sdl.c */
static void *os_lc_open(const char *ospath)
{
    void *handle = dlopen(ospath, RTLD_NOW | RTLD_LOCAL);
    if (handle == NULL)
        fprintf(stderr, "os_lc_open(\"%s\") failed: %s\n", ospath, dlerror());

    return handle;
}

/* Mirrors lc_get_header() in load_code-sdl.c */
static void *lc_get_header(void *handle)
{
    void *ret = dlsym(handle, "__header");
    if (ret == NULL)
        ret = dlsym(handle, "___header");

    return ret;
}

static void lc_close(void *handle)
{
    dlclose(handle);
}

static int load_and_run(const char *path)
{
    printf("--- loading %s ---\n", path);

    void *handle = os_lc_open(path);
    if (handle == NULL)
        return -1;

    struct codec_header *hdr = lc_get_header(handle);
    if (hdr == NULL)
    {
        fprintf(stderr, "no __header symbol in %s\n", path);
        lc_close(handle);
        return -2;
    }

    printf("  header magic:   0x%08lx %s\n", hdr->lc_hdr.magic,
           hdr->lc_hdr.magic == CODEC_MAGIC ? "(ok)" : "(MISMATCH)");
    printf("  api_version:    %u\n", hdr->lc_hdr.api_version);
    printf("  codec name:     %s\n", hdr->name);

    if (hdr->lc_hdr.magic != CODEC_MAGIC)
    {
        lc_close(handle);
        return -3;
    }

    /* Call into the side module and get data back out, which is the part that
     * actually matters: cross-module calls, not just symbol lookup. */
    short pcm[8];
    int n = hdr->decode(pcm, sizeof(pcm) / sizeof(pcm[0]));
    printf("  decode() -> %d samples:", n);
    for (int i = 0; i < n; i++)
        printf(" %d", pcm[i]);
    printf("\n");

    /* And prove the side module can call back into the main module. */
    int sum = hdr->sum_via_host(20, 22);
    printf("  sum_via_host(20,22) -> %d %s\n", sum,
           sum == 42 ? "(ok)" : "(WRONG)");

    lc_close(handle);
    printf("  closed ok\n");

    return (n > 0 && sum == 42) ? 0 : -4;
}

/* Exported for the side module to call back into (main-module symbol
 * resolution from a side module is itself a thing worth proving). */
int host_add(int a, int b)
{
    return a + b;
}

int main(void)
{
    printf("=== rockbox wasm spike: dlopen SIDE_MODULE ===\n");

    int rc = load_and_run("/codecs/sine.wasm");
    if (rc != 0)
    {
        printf("RESULT: FAIL (rc=%d)\n", rc);
        return 1;
    }

    /* Load a second time to confirm repeat open/close is clean, which is how
     * Rockbox behaves when switching between tracks/codecs. */
    rc = load_and_run("/codecs/sine.wasm");
    if (rc != 0)
    {
        printf("RESULT: FAIL on reload (rc=%d)\n", rc);
        return 1;
    }

    printf("RESULT: PASS\n");
    return 0;
}
