/*
 * srec_compare: compare two S-record files as memory.
 *
 *     srec_compare actual.s19 expected.s19
 *
 * Each file's data records (S1, S2, S3) are loaded into memory, a later
 * record overwriting an earlier one, and the two memories must hold the
 * same bytes at the same addresses, however the records are split or
 * ordered. Prints nothing and exits 0 if they do; otherwise prints the
 * first differences and exits 1 (2 if a file can't be read).
 *
 * Used by the tests in tests/as9 (as9's S-records against ld69's).
 */

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MEMSIZE 0x1000000u /* 24-bit addresses at most (S1 and S2) */

typedef struct Memory {
    uint8_t *byte;
    uint8_t *set;
} Memory;

static int hexval(int c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    if (c >= 'A' && c <= 'F')
        return c - 'A' + 10;
    return -1;
}

static int hexbyte(const char *s)
{
    int hi = hexval((unsigned char)s[0]);
    int lo = hi < 0 ? -1 : hexval((unsigned char)s[1]);
    return lo < 0 ? -1 : hi * 16 + lo;
}

static bool load(const char *path, Memory *m)
{
    FILE *f = fopen(path, "r");
    if (!f) {
        fprintf(stderr, "srec_compare: can't open %s\n", path);
        return false;
    }
    char line[1024];
    unsigned n = 0;
    bool ok = true;
    while (ok && fgets(line, sizeof line, f)) {
        n++;
        size_t len = strcspn(line, "\r\n");
        line[len] = '\0';
        if (len == 0)
            continue;
        if (line[0] != 'S' || len < 4) {
            ok = false;
            break;
        }
        int type = line[1] - '0';
        int count = hexbyte(line + 2);
        if (count < 0 || len != (size_t)(4 + count * 2)) {
            ok = false;
            break;
        }
        unsigned sum = 0;
        uint8_t rec[256];
        for (int i = 0; i < count; i++) {
            int b = hexbyte(line + 4 + i * 2);
            if (b < 0) {
                ok = false;
                break;
            }
            rec[i] = (uint8_t)b;
            sum += (unsigned)b;
        }
        if (!ok || ((sum + (unsigned)count) & 0xFF) != 0xFF) {
            ok = false;
            break;
        }
        int alen = type == 1 ? 2 : type == 2 ? 3 : type == 3 ? 4 : 0;
        if (!alen)
            continue; /* not a data record */
        uint32_t addr = 0;
        for (int i = 0; i < alen; i++)
            addr = addr << 8 | rec[i];
        for (int i = alen; i < count - 1; i++, addr++) {
            if (addr >= MEMSIZE) {
                ok = false;
                break;
            }
            m->byte[addr] = rec[i];
            m->set[addr] = 1;
        }
    }
    fclose(f);
    if (!ok)
        fprintf(stderr, "srec_compare: %s:%u: not a valid S-record\n", path, n);
    return ok;
}

int main(int argc, char **argv)
{
    if (argc != 3) {
        fprintf(stderr, "usage: srec_compare actual.s19 expected.s19\n");
        return 2;
    }
    Memory m[2];
    for (int i = 0; i < 2; i++) {
        m[i].byte = calloc(MEMSIZE, 1);
        m[i].set = calloc(MEMSIZE, 1);
        if (!m[i].byte || !m[i].set) {
            fprintf(stderr, "srec_compare: out of memory\n");
            return 2;
        }
    }
    if (!load(argv[1], &m[0]) || !load(argv[2], &m[1]))
        return 2;
    unsigned shown = 0, differ = 0;
    for (uint32_t a = 0; a < MEMSIZE; a++) {
        bool same = m[0].set[a] == m[1].set[a] && (!m[0].set[a] || m[0].byte[a] == m[1].byte[a]);
        if (same)
            continue;
        differ++;
        if (shown++ < 10) {
            char text[2][8];
            for (int i = 0; i < 2; i++) {
                if (m[i].set[a])
                    snprintf(text[i], sizeof text[i], "%02X", m[i].byte[a]);
                else
                    snprintf(text[i], sizeof text[i], "none");
            }
            printf("$%04X: %s, expected %s\n", (unsigned)a, text[0], text[1]);
        }
    }
    if (differ)
        printf("%u byte(s) differ\n", differ);
    for (int i = 0; i < 2; i++) {
        free(m[i].byte);
        free(m[i].set);
    }
    return differ ? 1 : 0;
}
