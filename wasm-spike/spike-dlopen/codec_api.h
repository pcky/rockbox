/* Shared between the spike's main module and its side module.
 * struct lc_header is copied from firmware/export/load_code.h so the spike
 * exercises the same layout the real port will use.
 */
#ifndef SPIKE_CODEC_API_H
#define SPIKE_CODEC_API_H

#define CODEC_MAGIC 0x52434f44 /* "RCOD" */

struct lc_header {
    unsigned long magic;
    unsigned short target_id;
    unsigned short api_version;
    unsigned char *load_addr;
    unsigned char *end_addr;
};

struct codec_header {
    struct lc_header lc_hdr;
    const char *name;
    /* fills buf with count samples, returns samples written */
    int (*decode)(short *buf, int count);
    /* calls back into the main module */
    int (*sum_via_host)(int a, int b);
};

#endif /* SPIKE_CODEC_API_H */
