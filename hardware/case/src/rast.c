/* Small orthographic z-buffer renderer for binary STL files. Used for the case pictures.
 *
 *   rast out.ppm W H scale az el cx cy cz  [--tex file.rgba w h x0 y0 x1 y1 z]  file.stl r g b spec glow dx dy dz  [file.stl ...]
 *
 * --tex lays an RGBA image (raw bytes, w x h) on upward faces at height z, over the rectangle x0..x1, y0..y1:
 * the UV print on the case's face.
 *
 * az/el: where the camera stands, in degrees (el 90 = straight above +z).
 * scale: pixels per mm. cx cy cz: the point at the image centre.
 * Per file: colour 0..255, specular 0..1, glow 0..1 (unlit share), and an offset (exploded views).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <stdint.h>

typedef struct { float x, y, z; } V;
static V sub(V a, V b) { return (V){a.x - b.x, a.y - b.y, a.z - b.z}; }
static V add(V a, V b) { return (V){a.x + b.x, a.y + b.y, a.z + b.z}; }
static V mul(V a, float s) { return (V){a.x * s, a.y * s, a.z * s}; }
static float dot(V a, V b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static V cross(V a, V b) { return (V){a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
static V norm(V a) { float l = sqrtf(dot(a, a)); return l > 0 ? mul(a, 1 / l) : a; }

typedef struct { float r, g, b, spec, glow; } Mat;

int main(int argc, char **argv) {
    if (argc < 10) { fprintf(stderr, "usage\n"); return 1; }
    const char *out = argv[1];
    int W = atoi(argv[2]), H = atoi(argv[3]);
    float scale = atof(argv[4]), az = atof(argv[5]) * M_PI / 180, el = atof(argv[6]) * M_PI / 180;
    V c = {atof(argv[7]), atof(argv[8]), atof(argv[9])};
    V d = {cosf(el) * cosf(az), cosf(el) * sinf(az), sinf(el)};          /* towards the camera */
    V right = norm((V){-sinf(az), cosf(az), 0});
    V up = cross(d, right);

    size_t n = (size_t)W * H;
    float *zb = malloc(n * sizeof(float));
    V *nb = malloc(n * sizeof(V));
    uint8_t *mb = malloc(n);
    for (size_t i = 0; i < n; i++) { zb[i] = -1e30f; mb[i] = 255; }
    Mat mats[64]; int nm = 0;
    int first = 10, tw = 0, th = 0; uint8_t *tex = NULL; float tx0 = 0, ty0 = 0, tx1 = 1, ty1 = 1, tz = 0;
    if (argc > 19 && strcmp(argv[10], "--tex") == 0) {
        tw = atoi(argv[12]); th = atoi(argv[13]);
        tx0 = atof(argv[14]); ty0 = atof(argv[15]); tx1 = atof(argv[16]); ty1 = atof(argv[17]); tz = atof(argv[18]);
        FILE *tf = fopen(argv[11], "rb");
        if (!tf) { fprintf(stderr, "cannot open %s\n", argv[11]); return 1; }
        tex = malloc((size_t)tw * th * 4);
        if (fread(tex, 4, (size_t)tw * th, tf) != (size_t)tw * th) { fprintf(stderr, "short texture\n"); return 1; }
        fclose(tf); first = 19;
    }

    for (int a = first; a + 8 < argc + 0 && nm < 64; a += 9) {
        FILE *f = fopen(argv[a], "rb");
        if (!f) { fprintf(stderr, "cannot open %s\n", argv[a]); return 1; }
        mats[nm] = (Mat){atof(argv[a + 1]) / 255, atof(argv[a + 2]) / 255, atof(argv[a + 3]) / 255, atof(argv[a + 4]), atof(argv[a + 5])};
        V off = {atof(argv[a + 6]), atof(argv[a + 7]), atof(argv[a + 8])};
        uint8_t head[84];
        if (fread(head, 1, 84, f) != 84) { fclose(f); nm++; continue; }
        uint32_t nt; memcpy(&nt, head + 80, 4);
        for (uint32_t t = 0; t < nt; t++) {
            float buf[12]; uint16_t attr;
            if (fread(buf, 4, 12, f) != 12 || fread(&attr, 2, 1, f) != 1) break;
            V p[3]; float sx[3], sy[3], sz[3];
            for (int k = 0; k < 3; k++) {
                p[k] = add((V){buf[3 + 3 * k], buf[4 + 3 * k], buf[5 + 3 * k]}, off);
                V q = sub(p[k], c);
                sx[k] = W / 2.0f + scale * dot(q, right);
                sy[k] = H / 2.0f - scale * dot(q, up);
                sz[k] = dot(q, d);
            }
            V nrm = norm(cross(sub(p[1], p[0]), sub(p[2], p[0])));
            if (dot(nrm, d) < 0) nrm = mul(nrm, -1);
            float area = (sx[1] - sx[0]) * (sy[2] - sy[0]) - (sx[2] - sx[0]) * (sy[1] - sy[0]);
            if (fabsf(area) < 1e-9f) continue;
            int x0 = (int)floorf(fminf(sx[0], fminf(sx[1], sx[2]))), x1 = (int)ceilf(fmaxf(sx[0], fmaxf(sx[1], sx[2])));
            int y0 = (int)floorf(fminf(sy[0], fminf(sy[1], sy[2]))), y1 = (int)ceilf(fmaxf(sy[0], fmaxf(sy[1], sy[2])));
            if (x0 < 0) x0 = 0; if (y0 < 0) y0 = 0; if (x1 >= W) x1 = W - 1; if (y1 >= H) y1 = H - 1;
            for (int y = y0; y <= y1; y++)
                for (int x = x0; x <= x1; x++) {
                    float px = x + 0.5f, py = y + 0.5f;
                    float w0 = ((sx[1] - px) * (sy[2] - py) - (sx[2] - px) * (sy[1] - py)) / area;
                    float w1 = ((sx[2] - px) * (sy[0] - py) - (sx[0] - px) * (sy[2] - py)) / area;
                    float w2 = 1 - w0 - w1;
                    if (w0 < -1e-5f || w1 < -1e-5f || w2 < -1e-5f) continue;
                    float z = w0 * sz[0] + w1 * sz[1] + w2 * sz[2];
                    size_t i = (size_t)y * W + x;
                    if (z > zb[i]) { zb[i] = z; nb[i] = nrm; mb[i] = nm; }
                }
        }
        fclose(f); nm++;
    }

    /* shading */
    V L1 = norm(add(add(mul(right, -0.55f), mul(up, 0.75f)), mul(d, 0.62f)));
    V L2 = norm(add(add(mul(right, 0.80f), mul(up, -0.10f)), mul(d, 0.45f)));
    V L3 = norm(add(add(mul(right, -0.70f), mul(up, -0.55f)), mul(d, 0.35f)));
    V Hh = norm(add(L1, d));
    uint8_t *img = malloc(n * 3);
    const float bg[3] = {10 / 255.f, 10 / 255.f, 9 / 255.f};
    int R = (int)(1.1f * scale); if (R < 3) R = 3;
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            size_t i = (size_t)y * W + x;
            float col[3];
            if (mb[i] == 255) { col[0] = bg[0]; col[1] = bg[1]; col[2] = bg[2]; }
            else {
                Mat m = mats[mb[i]]; V N = nb[i];
                if (tex && N.z > 0.99f) {                       /* the print on the face */
                    V p = add(c, add(add(mul(right, (x + 0.5f - W / 2.0f) / scale), mul(up, (H / 2.0f - y - 0.5f) / scale)), mul(d, zb[i])));
                    if (fabsf(p.z - tz) < 0.05f) {
                        float u = (p.x - tx0) / (tx1 - tx0) * tw, v = (ty1 - p.y) / (ty1 - ty0) * th;
                        int ui = (int)u, vi = (int)v;
                        if (ui >= 0 && vi >= 0 && ui < tw && vi < th) {
                            uint8_t *t = tex + ((size_t)vi * tw + ui) * 4; float al = t[3] / 255.0f;
                            m.r = m.r * (1 - al) + t[0] / 255.0f * al; m.g = m.g * (1 - al) + t[1] / 255.0f * al; m.b = m.b * (1 - al) + t[2] / 255.0f * al;
                            m.glow = m.glow * (1 - al) + 0.55f * al;      /* ink keeps its own tone under any light */
                        }
                    }
                }
                float l = 0.42f + 0.58f * fmaxf(0, dot(N, L1)) + 0.30f * fmaxf(0, dot(N, L2)) + 0.30f * fmaxf(0, dot(N, L3));
                float sp = m.spec * powf(fmaxf(0, dot(N, Hh)), 48);
                /* ambient occlusion from the depth buffer: neighbours that stand nearer the camera shade this pixel */
                float occ = 0; int cnt = 0;
                for (int k = 0; k < 28; k++) {
                    float a = k * 2.399963f, r = R * sqrtf((k + 0.5f) / 28);
                    int xx = x + (int)(r * cosf(a)), yy = y + (int)(r * sinf(a));
                    if (xx < 0 || yy < 0 || xx >= W || yy >= H) continue;
                    float dz = zb[(size_t)yy * W + xx] - zb[i];
                    cnt++;
                    if (dz > 0.06f) occ += fminf(1.0f, dz / 0.5f) * (dz < 12 ? 1.0f : 0.3f);
                }
                if (cnt) occ /= cnt;
                float ao = 1 - 0.85f * occ;
                /* edges: a light line where the surface turns towards the viewer's side, for crisp facets */
                float edge = 0;
                if (x > 0 && y > 0 && x < W - 1 && y < H - 1) {
                    size_t nbr[4] = {i - 1, i + 1, i - W, i + W};
                    for (int k = 0; k < 4; k++)
                        if (mb[nbr[k]] != 255 && fabsf(zb[nbr[k]] - zb[i]) < 0.08f && dot(nb[nbr[k]], N) < 0.92f) edge = 1;
                }
                float lit = l * ao;
                col[0] = m.r * (m.glow + (1 - m.glow) * lit) + sp + edge * 0.05f;
                col[1] = m.g * (m.glow + (1 - m.glow) * lit) + sp + edge * 0.05f;
                col[2] = m.b * (m.glow + (1 - m.glow) * lit) + sp + edge * 0.05f;
            }
            for (int k = 0; k < 3; k++) {
                float v = col[k] < 0 ? 0 : col[k] > 1 ? 1 : col[k];
                img[i * 3 + k] = (uint8_t)(255 * v + 0.5f);
            }
        }
    FILE *o = fopen(out, "wb");
    fprintf(o, "P6\n%d %d\n255\n", W, H);
    fwrite(img, 1, n * 3, o); fclose(o);
    return 0;
}
