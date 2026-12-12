/* splashgen: troca a tela de abertura do Subway Surfers (assets/bin/Data/splash.png, que o Unity mostra
 * pequena e em pe no meio da tela 640x480) por uma tela 640x480: a logo do jogo grande, recortada da
 * propria splash do APK do usuario, sobre o fundo da splash desfocado e escurecido, e embaixo o credito do
 * port (credito.png, do pacote do port).
 *
 * O APK e alterado no lugar, sem reempacotar: a splash e uma entrada STORED, entao a PNG nova e completada
 * ate o mesmo tamanho com um chunk PNG auxiliar ("ssPd", que os leitores ignoram) e so os bytes da entrada e
 * o CRC-32 (cabecalho local e diretorio central) mudam. A original fica salva para desfazer.
 *
 *   splashgen patch   <base.apk> <credito.png> <backup.png> [preview.png]
 *   splashgen restore <base.apk> <backup.png>
 *   splashgen render  <splash_original.png> <credito.png> <out.png>      (teste no PC)
 */
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#include "stb_image.h"
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#define W 640
#define H 480
#define ENTRY "assets/bin/Data/splash.png"

/* ---------- imagem ---------- */
typedef struct { int w, h; float *p; } img;   /* RGB float 0..1 */

static img img_new(int w, int h) { img r = { w, h, calloc((size_t)w * h * 3, sizeof(float)) }; return r; }

static void sample(const unsigned char *s, int sw, int sh, int ch, float x, float y, float *o)
{
    if (x < 0) x = 0; if (y < 0) y = 0;
    if (x > sw - 1) x = sw - 1; if (y > sh - 1) y = sh - 1;
    int x0 = (int)x, y0 = (int)y, x1 = x0 + 1 < sw ? x0 + 1 : x0, y1 = y0 + 1 < sh ? y0 + 1 : y0;
    float fx = x - x0, fy = y - y0;
    for (int c = 0; c < ch; c++) {
        float a = s[(y0 * sw + x0) * ch + c], b = s[(y0 * sw + x1) * ch + c];
        float d = s[(y1 * sw + x0) * ch + c], e = s[(y1 * sw + x1) * ch + c];
        o[c] = ((a * (1 - fx) + b * fx) * (1 - fy) + (d * (1 - fx) + e * fx) * fy) / 255.f;
    }
}

/* area-average downscale-friendly sampling: average a few bilinear taps over the source footprint */
static void sample_area(const unsigned char *s, int sw, int sh, int ch, float x, float y, float sx, float sy, float *o)
{
    int nx = sx > 1 ? (int)ceilf(sx) : 1, ny = sy > 1 ? (int)ceilf(sy) : 1;
    float acc[4] = { 0 }, t[4];
    for (int j = 0; j < ny; j++)
        for (int i = 0; i < nx; i++) {
            sample(s, sw, sh, ch, x + (i + 0.5f) * sx / nx - sx / 2, y + (j + 0.5f) * sy / ny - sy / 2, t);
            for (int c = 0; c < ch; c++) acc[c] += t[c];
        }
    for (int c = 0; c < ch; c++) o[c] = acc[c] / (nx * ny);
}

static void box_blur(img *m, int r)
{
    float *t = malloc(sizeof(float) * m->w * m->h * 3);
    for (int pass = 0; pass < 3; pass++) {
        for (int y = 0; y < m->h; y++)
            for (int x = 0; x < m->w; x++)
                for (int c = 0; c < 3; c++) {
                    float a = 0; int n = 0;
                    for (int k = -r; k <= r; k++) { int xx = x + k; if (xx < 0 || xx >= m->w) continue; a += m->p[(y * m->w + xx) * 3 + c]; n++; }
                    t[(y * m->w + x) * 3 + c] = a / n;
                }
        for (int y = 0; y < m->h; y++)
            for (int x = 0; x < m->w; x++)
                for (int c = 0; c < 3; c++) {
                    float a = 0; int n = 0;
                    for (int k = -r; k <= r; k++) { int yy = y + k; if (yy < 0 || yy >= m->h) continue; a += t[(yy * m->w + x) * 3 + c]; n++; }
                    m->p[(y * m->w + x) * 3 + c] = a / n;
                }
    }
    free(t);
}

static float smooth(float e0, float e1, float x) { float t = (x - e0) / (e1 - e0); t = t < 0 ? 0 : t > 1 ? 1 : t; return t * t * (3 - 2 * t); }

/* splash original (retrato 640x1136, logo embaixo) -> tela 640x480 */
static unsigned char *render(const unsigned char *png, int pnglen, const char *credito, int *outlen)
{
    int sw, sh, sc;
    unsigned char *s = stbi_load_from_memory(png, pnglen, &sw, &sh, &sc, 3);
    if (!s) { fprintf(stderr, "splashgen: splash.png ilegivel\n"); return NULL; }
    float k = sw / 640.f;                   /* coordenadas abaixo sao da splash 640x1136 */
    img o = img_new(W, H);

    /* fundo: a faixa do meio da arte (cidade e personagens), cobrindo a tela, desfocada e escurecida */
    float by0 = 250 * k, bh = 480 * k, bx0 = 0, bw = 640 * k;
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++)
            sample_area(s, sw, sh, 3, bx0 + (x + .5f) * bw / W, by0 + (y + .5f) * bh / H, bw / W, bh / H, &o.p[(y * W + x) * 3]);
    box_blur(&o, 7);
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            float dx = (x - W / 2.f) / (W / 2.f), dy = (y - H / 2.f) / (H / 2.f);
            float vig = 0.55f - 0.25f * (dx * dx + dy * dy);       /* escurece mais nas bordas */
            if (vig < 0.2f) vig = 0.2f;
            for (int c = 0; c < 3; c++) o.p[(y * W + x) * 3 + c] *= vig;
        }

    /* logo: recorte da splash, ampliado, com bordas suaves (mascara eliptica) */
    float lx0 = 112 * k, ly0 = 748 * k, lw = 416 * k, lh = 290 * k;
    int dw = 560, dh = (int)(dw * lh / lw + .5f);       /* ~390 px de altura */
    if (dh > 392) { dh = 392; dw = (int)(dh * lw / lh); }
    int ox = (W - dw) / 2, oy = 10;
    for (int y = 0; y < dh; y++)
        for (int x = 0; x < dw; x++) {
            float px[3];
            sample_area(s, sw, sh, 3, lx0 + (x + .5f) * lw / dw, ly0 + (y + .5f) * lh / dh, lw / dw, lh / dh, px);
            float u = (x + .5f) / dw * 2 - 1, v = (y + .5f) / dh * 2 - 1;
            float d = sqrtf(u * u * 0.85f + v * v);              /* elipse um pouco mais larga */
            float a = 1 - smooth(0.78f, 1.02f, d);
            float *q = &o.p[((oy + y) * W + ox + x) * 3];
            for (int c = 0; c < 3; c++) q[c] = q[c] * (1 - a) + px[c] * a;
        }
    stbi_image_free(s);

    /* credito: credito.png (RGBA) centralizado embaixo */
    int cw, ch, cc;
    unsigned char *cr = credito ? stbi_load(credito, &cw, &ch, &cc, 4) : NULL;
    if (cr) {
        int cx = (W - cw) / 2, cy = H - ch - 14;
        for (int y = 0; y < ch; y++)
            for (int x = 0; x < cw; x++) {
                int X = cx + x, Y = cy + y;
                if (X < 0 || X >= W || Y < 0 || Y >= H) continue;
                unsigned char *p = &cr[(y * cw + x) * 4];
                float a = p[3] / 255.f, *q = &o.p[(Y * W + X) * 3];
                for (int c = 0; c < 3; c++) q[c] = q[c] * (1 - a) + p[c] / 255.f * a;
            }
        stbi_image_free(cr);
    } else fprintf(stderr, "splashgen: sem credito.png (%s), seguindo sem texto\n", credito ? credito : "-");

    unsigned char *rgb = malloc(W * H * 3);
    for (int i = 0; i < W * H * 3; i++) { float v = o.p[i]; rgb[i] = (unsigned char)(v < 0 ? 0 : v > 1 ? 255 : v * 255 + .5f); }
    free(o.p);
    stbi_write_png_compression_level = 9;
    unsigned char *out = stbi_write_png_to_mem(rgb, W * 3, W, H, 3, outlen);
    free(rgb);
    return out;
}

/* ---------- CRC-32 / zip ---------- */
static uint32_t crc_tab[256];
static uint32_t crc32b(const unsigned char *d, size_t n)
{
    if (!crc_tab[1]) for (uint32_t i = 0; i < 256; i++) { uint32_t c = i; for (int j = 0; j < 8; j++) c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1; crc_tab[i] = c; }
    uint32_t c = 0xFFFFFFFFu;
    for (size_t i = 0; i < n; i++) c = crc_tab[(c ^ d[i]) & 0xFF] ^ (c >> 8);
    return c ^ 0xFFFFFFFFu;
}
static uint32_t rd32(const unsigned char *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static uint16_t rd16(const unsigned char *p) { return p[0] | p[1] << 8; }
static void wr32(unsigned char *p, uint32_t v) { p[0] = v; p[1] = v >> 8; p[2] = v >> 16; p[3] = v >> 24; }

typedef struct { long cd_off, lh_off, data_off; uint32_t size, crc; } entry;

static int find_entry(FILE *f, entry *e)
{
    unsigned char buf[65536 + 22];
    fseek(f, 0, SEEK_END); long len = ftell(f);
    long tail = len < (long)sizeof buf ? len : (long)sizeof buf;
    fseek(f, len - tail, SEEK_SET);
    if (fread(buf, 1, tail, f) != (size_t)tail) return -1;
    long eocd = -1;
    for (long i = tail - 22; i >= 0; i--) if (rd32(buf + i) == 0x06054b50) { eocd = i; break; }
    if (eocd < 0) { fprintf(stderr, "splashgen: fim do zip nao encontrado\n"); return -1; }
    uint32_t cd_size = rd32(buf + eocd + 12), cd_off = rd32(buf + eocd + 16);
    unsigned char *cd = malloc(cd_size);
    fseek(f, cd_off, SEEK_SET);
    if (fread(cd, 1, cd_size, f) != cd_size) { free(cd); return -1; }
    int found = -1;
    for (uint32_t p = 0; p + 46 <= cd_size;) {
        if (rd32(cd + p) != 0x02014b50) break;
        uint16_t nl = rd16(cd + p + 28), xl = rd16(cd + p + 30), cl = rd16(cd + p + 32);
        if (nl == strlen(ENTRY) && !memcmp(cd + p + 46, ENTRY, nl)) {
            if (rd16(cd + p + 10) != 0) { fprintf(stderr, "splashgen: splash.png comprimida (nao STORED): nao da para trocar no lugar\n"); break; }
            e->cd_off = cd_off + p; e->crc = rd32(cd + p + 16); e->size = rd32(cd + p + 20);
            e->lh_off = rd32(cd + p + 42);
            unsigned char lh[30];
            fseek(f, e->lh_off, SEEK_SET);
            if (fread(lh, 1, 30, f) != 30 || rd32(lh) != 0x04034b50) break;
            e->data_off = e->lh_off + 30 + rd16(lh + 26) + rd16(lh + 28);
            found = 0;
            break;
        }
        p += 46 + nl + xl + cl;
    }
    free(cd);
    if (found) fprintf(stderr, "splashgen: %s nao encontrada no APK\n", ENTRY);
    return found;
}

static int has_pad(const unsigned char *p, uint32_t n) { for (uint32_t i = 0; i + 4 <= n; i++) if (!memcmp(p + i, "ssPd", 4)) return 1; return 0; }
static unsigned char *read_file(const char *path, long *n)
{
    FILE *f = fopen(path, "rb"); if (!f) return NULL;
    fseek(f, 0, SEEK_END); *n = ftell(f); fseek(f, 0, SEEK_SET);
    unsigned char *b = malloc(*n);
    if (fread(b, 1, *n, f) != (size_t)*n) { fclose(f); free(b); return NULL; }
    fclose(f); return b;
}
static int write_file(const char *path, const unsigned char *b, long n)
{
    FILE *f = fopen(path, "wb"); if (!f) return -1;
    int ok = fwrite(b, 1, n, f) == (size_t)n; return fclose(f) == 0 && ok ? 0 : -1;
}

/* the same bytes, padded to `target` with a private ancillary chunk before IEND */
static unsigned char *pad_png(const unsigned char *p, int n, uint32_t target)
{
    if (n < 12 || (uint32_t)n + 12 > target) return NULL;
    uint32_t plen = target - n - 12;
    unsigned char *o = malloc(target);
    int iend = n - 12;                      /* IEND is the last 12 bytes */
    memcpy(o, p, iend);
    unsigned char *c = o + iend;
    c[0] = plen >> 24; c[1] = plen >> 16; c[2] = plen >> 8; c[3] = plen;
    memcpy(c + 4, "ssPd", 4);
    memset(c + 8, 0, plen);
    uint32_t cr = crc32b(c + 4, 4 + plen);
    unsigned char *t = c + 8 + plen;
    t[0] = cr >> 24; t[1] = cr >> 16; t[2] = cr >> 8; t[3] = cr;
    memcpy(t + 4, p + iend, 12);
    return o;
}

static int put_entry(FILE *f, const entry *e, const unsigned char *data)
{
    uint32_t crc = crc32b(data, e->size);
    unsigned char b[4]; wr32(b, crc);
    fseek(f, e->data_off, SEEK_SET); if (fwrite(data, 1, e->size, f) != e->size) return -1;
    fseek(f, e->lh_off + 14, SEEK_SET); if (fwrite(b, 1, 4, f) != 4) return -1;
    fseek(f, e->cd_off + 16, SEEK_SET); if (fwrite(b, 1, 4, f) != 4) return -1;
    return fflush(f);
}

int main(int argc, char **argv)
{
    if (argc >= 5 && !strcmp(argv[1], "render")) {
        long n; unsigned char *s = read_file(argv[2], &n); if (!s) { perror(argv[2]); return 1; }
        int on; unsigned char *o = render(s, (int)n, argv[3], &on);
        return o && write_file(argv[4], o, on) == 0 ? (printf("render: %d bytes\n", on), 0) : 1;
    }
    if (argc >= 4 && !strcmp(argv[1], "restore")) {
        FILE *f = fopen(argv[2], "r+b"); entry e;
        if (!f || find_entry(f, &e)) return 1;
        long n; unsigned char *b = read_file(argv[3], &n);
        if (!b || n != (long)e.size) { fprintf(stderr, "splashgen: backup ausente ou de outro tamanho\n"); return 1; }
        if (put_entry(f, &e, b)) { perror("restore"); return 1; }
        fclose(f); printf("splash original restaurada\n"); return 0;
    }
    if (argc >= 5 && !strcmp(argv[1], "patch")) {
        FILE *f = fopen(argv[2], "r+b"); entry e;
        if (!f) { perror(argv[2]); return 1; }
        if (find_entry(f, &e)) return 1;
        unsigned char *orig = malloc(e.size);
        fseek(f, e.data_off, SEEK_SET);
        if (fread(orig, 1, e.size, f) != e.size) return 1;
        if (crc32b(orig, e.size) != e.crc) { fprintf(stderr, "splashgen: CRC da splash nao confere\n"); return 1; }
        /* already ours? (padding chunk present) */
        if (e.size > 40 && has_pad(orig, e.size)) { printf("splash ja trocada\n"); return 0; }
        if (write_file(argv[4], orig, e.size)) { perror(argv[4]); return 1; }
        int on; unsigned char *o = render(orig, (int)e.size, argv[3], &on);
        if (!o) return 1;
        unsigned char *padded = pad_png(o, on, e.size);
        if (!padded) { fprintf(stderr, "splashgen: PNG nova (%d) maior que a original (%u)\n", on, e.size); return 1; }
        if (argc >= 6) write_file(argv[5], o, on);
        if (put_entry(f, &e, padded)) { perror("patch"); return 1; }
        fclose(f);
        printf("splash trocada: PNG %d bytes (+%u de enchimento), original salva em %s\n", on, e.size - on, argv[4]);
        return 0;
    }
    fprintf(stderr, "uso: splashgen patch <apk> <credito.png> <backup.png> [preview.png] | restore <apk> <backup.png> | render <in.png> <credito.png> <out.png>\n");
    return 2;
}
