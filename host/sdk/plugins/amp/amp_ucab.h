/* Amp's own cabinet IRs: the workshop's .cab files in /yaffs2/mod/amp/ (devupd: user/amp/<name>.cab). GPL-3.0-or-later
 * with OP-1 firmware permission. Included by amp.c (and harness/amp_ucab_test.c on the fake core).
 *
 * File (CAB1, written by the workshop's cab-files.js): 16-byte header, then AMP_CAB_TAPS int16 taps (Q15, 44,100 Hz,
 * minimum phase, level 0 dB like the built-ins): "CAB1", u16 taps (512), u16 rate (44100), u32 checksum of the source
 * file (CRC-32; the workshop's own bookkeeping, not checked here), u32 0. Little endian. 1,040 bytes exactly.
 *
 * Scan: the first main-loop pass Amp runs (amp_ucab_service, once per boot; Amp has no event hook, so not at
 * OP1_EV_BOOT_DONE itself, and never in the boot path): the folder's *.cab names of a-z 0-9 _ - (1..13 characters), the
 * first 16 by name, each header, tap count, rate and size (file end == 1,040) checked, a file that fails any of it or
 * can't be read is skipped. Memory: one op1_alloc (the arena's bump allocator) of exactly the good files, 1,044 bytes
 * each (514 taps, the table layout of amp_cab_taps: two zero taps past the end, 4-aligned, and the name), at most
 * 16,704 bytes; nothing when there are no files, and no static memory beyond 12 bytes. A full arena (the allocator
 * returns 0) means no user cabs: CAB lists VOICE and the six built-ins as before.
 *
 * CAB steps: 0 VOICE, 1 .. AMP_CABS the built-ins, then the user files by name (AMP_CAB_FIRST_USER + k). The sound's
 * record (op1_plugin.h): value 2 = the step; a user cab also stores its name: value 3 = the step the name belongs to,
 * values 4..10 = the name, two characters a word (6 bits each: a-z 1..26, 0-9 27..36, _ 37, - 38, 0 = end). The core's
 * Shift turn steps value 2 only; cab_fix (op1_engine_record_fix) writes the name beside it in the same store. Playing:
 * the name (when value 3 equals value 2) picks the file, so a sound keeps its cab when the files change; a missing
 * file plays VOICE and the page still shows the name. A sound without the name words (values 3..10 zero) is every sound
 * from before this: the six built-ins and VOICE keep their steps.
 * Audio thread: amp_cab_resolve; main loop: the scan; KeyHandler: amp_cab_fix. Integers only, no libc.
 * Copyright (C) 2026 Hundekraft. */
#ifndef AMP_UCAB_H
#define AMP_UCAB_H
#include <stdint.h>
#include "amp_cabs.h"
void *op1_alloc(uint32_t size);                   /* op1_feature.h: zeroed, never freed, 0 when full */

#pragma GCC push_options
#pragma GCC optimize("Os,no-tree-loop-distribute-patterns")   /* main loop and key code: size, and no memcpy/memset calls */
#define AMP_UCAB_MAX 16
#define AMP_UCAB_NAME 13
#define AMP_UCAB_FILE (16 + 2 * AMP_CAB_TAPS)                /* 1,040 */
#define AMP_CAB_FIRST_USER (1 + AMP_CABS)
#define AMP_UCAB_DIR "/yaffs2/mod/amp/"
#ifndef BARRIER
#define BARRIER() __asm__ volatile("" ::: "memory")
#endif
typedef struct { int16_t tap[AMP_CAB_TAPS + 2]; char name[AMP_UCAB_NAME + 1]; } __attribute__((aligned(4))) amp_ucab_t;   /* 1,044 */

#ifdef OP1_HOST                                              /* harness/fake_r246.c's YAFFS */
int host_y_open(const char *p, int flags, int mode), host_y_close(int fd), host_y_read(int fd, void *d, int n);
int32_t host_y_lseek(int fd, int32_t off, int whence);
void *host_opendir(const char *path);
void *host_readdir(void *dir);
void host_closedir(void *dir);
#define AU_OPEN     host_y_open
#define AU_CLOSE    host_y_close
#define AU_READ     host_y_read
#define AU_LSEEK    host_y_lseek
#define AU_OPENDIR  host_opendir
#define AU_READDIR(d) ((const uint8_t *)host_readdir(d))
#define AU_CLOSEDIR host_closedir
#else
#define AU_OPEN     ((int (*)(const char *, int, int))0x01A997F4)      /* R246's YAFFS: kennel/kn_tune.c, kn_files.c */
#define AU_CLOSE    ((int (*)(int))0x01A99908)
#define AU_READ     ((int (*)(int, void *, int))0x01A99C90)
#define AU_LSEEK    ((int32_t (*)(int, int32_t, int))0x01A9A0E4)
#define AU_OPENDIR  ((void *(*)(const char *))0x01A9B450)
#define AU_READDIR  ((const uint8_t *(*)(void *))0x01A9B648)           /* dirent: +0x0B d_name */
#define AU_CLOSEDIR ((int (*)(void *))0x01A9B74C)
#endif

static amp_ucab_t *ucab;                                     /* the loaded files, by name (0: none) */
static volatile uint8_t ucab_n, ucab_state;                  /* files loaded; 0 not scanned, 1 scanned */

static int ucab_code(char c) { return c >= 'a' && c <= 'z' ? c - 'a' + 1 : c >= '0' && c <= '9' ? c - '0' + 27 : c == '_' ? 37 : c == '-' ? 38 : 0; }
static char ucab_char(int k) { return k >= 1 && k <= 26 ? (char)('a' + k - 1) : k >= 27 && k <= 36 ? (char)('0' + k - 27) : k == 37 ? '_' : k == 38 ? '-' : 0; }
/* "<name>.cab" -> name (1..13 of a-z 0-9 _ -), else 0 */
static int ucab_name_ok(const char *s, char *out)
{
    int n = 0;
    for (; s[n] && s[n] != '.'; n++) {
        if (n >= AMP_UCAB_NAME || !ucab_code(s[n])) return 0;
        out[n] = s[n];
    }
    if (!n || s[n] != '.' || s[n + 1] != 'c' || s[n + 2] != 'a' || s[n + 3] != 'b' || s[n + 4]) return 0;
    out[n] = 0;
    return 1;
}
static int ucab_cmp(const char *a, const char *b) { while (*a && *a == *b) { a++; b++; } return (uint8_t)*a - (uint8_t)*b; }
static void ucab_copy(char *d, const char *s) { int i = 0; for (; s[i] && i < AMP_UCAB_NAME; i++) d[i] = s[i]; d[i] = 0; }
static void ucab_path(char *o, const char *name)
{
    int k = 0;
    for (const char *q = AMP_UCAB_DIR; *q; q++) o[k++] = *q;
    for (const char *q = name; *q; q++) o[k++] = *q;
    o[k++] = '.'; o[k++] = 'c'; o[k++] = 'a'; o[k++] = 'b'; o[k] = 0;
}
/* the record's name words (values 4..10) <-> text. A word outside 0..4095 or a code over 38 is not a name (-1). */
static void ucab_pack(const char *s, int16_t *w)
{
    for (int i = 0; i < 7; i++) {
        int a = 0, b = 0;
        if (*s) a = ucab_code(*s++);
        if (*s) b = ucab_code(*s++);
        w[i] = (int16_t)(a | b << 6);
    }
}
static int ucab_unpack(const int16_t *w, char *o)
{
    int n = 0;
    for (int i = 0; i < 7; i++) {
        if (w[i] < 0 || w[i] > 4095) return -1;
        for (int h = 0; h < 2; h++) {
            const int k = (w[i] >> (6 * h)) & 63;
            if (!k) { o[n] = 0; return n; }
            const char c = ucab_char(k);
            if (!c || n >= AMP_UCAB_NAME) return -1;
            o[n++] = c;
        }
    }
    o[n] = 0;
    return n;
}
static int ucab_find(const char *name)
{
    for (int i = 0; i < ucab_n; i++) if (!ucab_cmp(ucab[i].name, name)) return i;
    return -1;
}

/* main loop, once: the scan (see above). Never stops anything: every failure is a skipped file or no list. */
static void amp_ucab_scan(void)
{
    char nm[AMP_UCAB_MAX][AMP_UCAB_NAME + 1];                /* the first 16 names, sorted (stack, 224 bytes) */
    int cnt = 0;
    void *d = AU_OPENDIR("/yaffs2/mod/amp");
    if (!d) return;
    const uint8_t *e;
    while ((e = AU_READDIR(d))) {                            /* names first: no file I/O while the folder is open */
        char s[AMP_UCAB_NAME + 1];
        if (!ucab_name_ok((const char *)e + 11, s)) continue;
        int j = cnt < AMP_UCAB_MAX ? cnt : AMP_UCAB_MAX - 1;
        if (cnt >= AMP_UCAB_MAX && ucab_cmp(s, nm[j]) >= 0) continue;   /* a 17th name that sorts last */
        for (; j > 0 && ucab_cmp(nm[j - 1], s) > 0; j--) ucab_copy(nm[j], nm[j - 1]);
        ucab_copy(nm[j], s);
        if (cnt < AMP_UCAB_MAX) cnt++;
    }
    AU_CLOSEDIR(d);
    int good = 0;                                            /* pass 1: header, tap count, rate and size */
    for (int i = 0; i < cnt; i++) {
        char path[sizeof AMP_UCAB_DIR + AMP_UCAB_NAME + 5];
        ucab_path(path, nm[i]);
        const int fd = AU_OPEN(path, 0, 0);
        if (fd < 0) continue;
        uint8_t h[16];
        const int ok = AU_READ(fd, h, 16) == 16 && h[0] == 'C' && h[1] == 'A' && h[2] == 'B' && h[3] == '1' &&
                       (h[4] | h[5] << 8) == AMP_CAB_TAPS && (h[6] | h[7] << 8) == 44100 && AU_LSEEK(fd, 0, 2) == AMP_UCAB_FILE;
        AU_CLOSE(fd);
        if (ok) ucab_copy(nm[good++], nm[i]);
    }
    if (!good) return;
    amp_ucab_t *t = (amp_ucab_t *)op1_alloc((uint32_t)good * sizeof(amp_ucab_t));
    if (!t) return;                                          /* the arena is full: no user cabs */
    int k = 0;                                               /* pass 2: the taps */
    for (int i = 0; i < good; i++) {
        char path[sizeof AMP_UCAB_DIR + AMP_UCAB_NAME + 5];
        ucab_path(path, nm[i]);
        const int fd = AU_OPEN(path, 0, 0);
        if (fd < 0) continue;
        const int ok = AU_LSEEK(fd, 16, 0) == 16 && AU_READ(fd, t[k].tap, 2 * AMP_CAB_TAPS) == 2 * AMP_CAB_TAPS;
        AU_CLOSE(fd);
        if (!ok) continue;
        ucab_copy(t[k].name, nm[i]);
        k++;
    }
    if (!k) return;
    ucab = t;
    BARRIER();
    ucab_n = (uint8_t)k;
}
/* the steps CAB turns through: VOICE, the built-ins, the files */
static int amp_cab_steps(void) { return AMP_CAB_FIRST_USER + ucab_n; }

/* the IR a sound's record plays (audio thread): 0 = VOICE */
static const int16_t *amp_cab_resolve(const int16_t *rec)
{
    const int c = rec ? rec[2] : 0;
    if (c >= 1 && c <= AMP_CABS) return amp_cab_taps[c - 1];
    if (c < AMP_CAB_FIRST_USER || !ucab_n) return 0;
    if (rec[3] == c && rec[4]) {                             /* the sound's own name wins over the position */
        char u[AMP_UCAB_NAME + 1];
        if (ucab_unpack(rec + 4, u) < 1) return 0;
        const int k = ucab_find(u);
        return k >= 0 ? ucab[k].tap : 0;
    }
    return c - AMP_CAB_FIRST_USER < ucab_n ? ucab[c - AMP_CAB_FIRST_USER].tap : 0;
}
/* what the page shows: style 0 (a bare driver: VOICE, or a file that is missing), 1..AMP_CABS a built-in's box, AMP_CABS + 1 a
 * file's; step: where the dial points; name: upper case, 14 bytes */
static void amp_cab_view(const int16_t *rec, int *style, int *step, char *name)
{
    const int c = rec ? rec[2] : 0, steps = amp_cab_steps();
    char u[AMP_UCAB_NAME + 1];
    int k = -1, named = 0;
    *style = 0; *step = 0; u[0] = 0;
    if (c >= 1 && c <= AMP_CABS) { *style = *step = c; ucab_copy(name, amp_cab_names[c - 1]); return; }
    if (c >= AMP_CAB_FIRST_USER) {
        named = rec[3] == c && rec[4] && ucab_unpack(rec + 4, u) > 0;
        k = named ? ucab_find(u) : c - AMP_CAB_FIRST_USER < ucab_n ? c - AMP_CAB_FIRST_USER : -1;
        if (k >= 0) { *style = AMP_CABS + 1; *step = AMP_CAB_FIRST_USER + k; ucab_copy(u, ucab[k].name); }
        else if (named) *step = c < steps ? c : steps - 1;   /* missing: plays VOICE, the name stays */
        else u[0] = 0;
    }
    if (!u[0]) { ucab_copy(name, "VOICE"); return; }
    int i = 0;
    for (; u[i]; i++) name[i] = u[i] >= 'a' && u[i] <= 'z' ? (char)(u[i] - 32) : u[i];
    name[i] = 0;
}
/* op1_engine_record_fix: the record a CAB turn is about to store (KeyHandler): the name of the file the step names */
static void amp_cab_fix(int slot, int16_t *p)
{
    (void)slot;
    const int k = p[2] - AMP_CAB_FIRST_USER;
    if (k >= 0 && k < ucab_n) { ucab_pack(ucab[k].name, p + 4); p[3] = p[2]; return; }
    p[3] = 0;
    for (int i = 4; i < 11; i++) p[i] = 0;
}
/* amp.c's service: the scan on the first pass; true once when the file list became known (CAB's step count changed) */
static int amp_ucab_service(void)
{
    if (ucab_state) return 0;
    ucab_state = 1;
    amp_ucab_scan();
    return ucab_n != 0;
}
#pragma GCC pop_options
#endif
