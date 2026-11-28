/*
 * image_compare: compare two S-record files or FLEX binaries as memory.
 *
 *     image_compare actual expected
 *
 * Each file is S-records or a FLEX binary, whichever its first byte says
 * ('S', or $02, $16 or $00), and the two needn't be alike. Each file's
 * data records (S1, S2 and S3; a FLEX binary's $02 records) are loaded
 * into memory, a later record overwriting an earlier one, and the two
 * memories must hold the same bytes at the same addresses, however the
 * records are split or ordered. When both files are FLEX binaries, their
 * transfer addresses ($16 records; the last one counts) must be the same
 * too, or both missing: what FLEX starts a program at. (An S9 record's
 * address isn't compared: assemblers write 0 there when they have none.)
 * Prints nothing and exits 0 if they agree; otherwise prints the first
 * differences and exits 1 (2 if a file can't be read).
 *
 * A FLEX binary may end with zeros, as it does on a FLEX disk, where a
 * file fills its last sector.
 *
 * Used by the tests in tests/as9 and tests/a09 (their assemblers'
 * S-records against ld69's) and tests/asmb (FLEX binaries).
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
    bool flex;         /* a FLEX binary */
    bool has_transfer; /* a FLEX binary's $16 record */
    unsigned transfer;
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

static bool load_srec(const char *path, FILE *f, Memory *m)
{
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
    if (!ok)
        fprintf(stderr, "image_compare: %s:%u: not a valid S-record\n", path, n);
    return ok;
}

/*
 * A FLEX binary: records of $02, the address (high byte first), a count
 * and that many bytes; $16 and a transfer address; and zeros, which
 * FLEX's loader skips.
 */
static bool load_flex(const char *path, FILE *f, Memory *m)
{
    m->flex = true;
    long offset = 0;
    int c;
    while ((c = getc(f)) != EOF) {
        long at = offset++;
        if (c == 0)
            continue;
        uint8_t head[3];
        size_t want = c == 0x02 ? 3 : c == 0x16 ? 2 : 0;
        if (!want || fread(head, 1, want, f) != want) {
            fprintf(stderr, "image_compare: %s: not a FLEX binary (at offset %ld)\n", path, at);
            return false;
        }
        offset += (long)want;
        unsigned addr = (unsigned)head[0] << 8 | head[1];
        if (c == 0x16) {
            m->has_transfer = true;
            m->transfer = addr;
            continue;
        }
        for (unsigned i = 0; i < head[2]; i++, offset++) {
            int b = getc(f);
            if (b == EOF) {
                fprintf(stderr, "image_compare: %s: a FLEX record is cut short (at offset %ld)\n",
                        path, at);
                return false;
            }
            m->byte[(addr + i) & 0xFFFF] = (uint8_t)b;
            m->set[(addr + i) & 0xFFFF] = 1;
        }
    }
    return true;
}

static bool load(const char *path, Memory *m)
{
    FILE *f = fopen(path, "rb");
    if (!f) {
        fprintf(stderr, "image_compare: can't open %s\n", path);
        return false;
    }
    int first = getc(f);
    rewind(f);
    bool ok;
    if (first == 'S' || first == EOF) {
        ok = load_srec(path, f, m);
    } else if (first == 0x02 || first == 0x16 || first == 0x00) {
        ok = load_flex(path, f, m);
    } else {
        fprintf(stderr, "image_compare: %s: neither S-records nor a FLEX binary\n", path);
        ok = false;
    }
    fclose(f);
    return ok;
}

int main(int argc, char **argv)
{
    if (argc != 3) {
        fprintf(stderr, "usage: image_compare actual expected\n");
        return 2;
    }
    Memory m[2];
    memset(m, 0, sizeof m);
    for (int i = 0; i < 2; i++) {
        m[i].byte = calloc(MEMSIZE, 1);
        m[i].set = calloc(MEMSIZE, 1);
        if (!m[i].byte || !m[i].set) {
            fprintf(stderr, "image_compare: out of memory\n");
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
    bool transfer_differs = false;
    if (m[0].flex && m[1].flex &&
        (m[0].has_transfer != m[1].has_transfer ||
         (m[0].has_transfer && m[0].transfer != m[1].transfer))) {
        char text[2][8];
        for (int i = 0; i < 2; i++) {
            if (m[i].has_transfer)
                snprintf(text[i], sizeof text[i], "$%04X", m[i].transfer);
            else
                snprintf(text[i], sizeof text[i], "none");
        }
        printf("transfer address: %s, expected %s\n", text[0], text[1]);
        transfer_differs = true;
    }
    for (int i = 0; i < 2; i++) {
        free(m[i].byte);
        free(m[i].set);
    }
    return differ || transfer_differs ? 1 : 0;
}
