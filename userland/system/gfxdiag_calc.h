/* gfxdiag calc: VDP_MEASURE §2. */
static char calc_lines[9][96];
static int calc_count, calc_timeout;
static u32 calc_start;

static void calc_fail(const char *item, const char *step, int rc)
{
    if (!detail[0])
        snprintf(detail, sizeof(detail), "gfxdiag calc %s FAIL %s rc=%d\n", item, step, rc);
}

static int calc_ready(const char *item)
{
    u32 now, hi;
    int rc = api->sys_time_now(&now, &hi);
    if (rc) calc_fail(item, "time", rc);
    else if (now - calc_start >= 50000000) {
        calc_timeout = 1;
        if (!detail[0]) strcpy(detail, "gfxdiag calc timeout\n");
    }
    return !rc && !calc_timeout;
}

static void calc_times(const char *name, u32 *us, int n)
{
    for (int i = 1; i < n; ++i) {
        u32 t = us[i];
        int j = i;
        while (j && us[j-1] > t) {
            us[j] = us[j-1];
            --j;
        }
        us[j] = t;
    }
    char *line = calc_lines[calc_count++];
    if (n) snprintf(line, 96, "gfxdiag calc %s n=%d min=%luus med=%luus\n",
                    name, n, us[0], us[n/2]);
    else snprintf(line, 96, "gfxdiag calc %s n=0\n", name);
}

static const char calc_shader[] =
    "!p = {0.001953125, 64, 8, 0}\n"
    "!b = {255, 0.5, 128, 8}\n"
    "!c = {0.99609375, 0.001953125, 0.00390625, 256}\n"
    "!f = {2, 1, 0.75, 0}\n"
    "MUL r2.xy, in.tex0, p.x\n"
    "FRC r2.xy, r2\n"
    "MUL r2.xy, r2, p.y\n"
    "FLR r3.xy, r2\n"
    "ADD r3.xy, r3, b.y\n"
    "TEX r4, r3, tex2D 0\n"
    "FRC r2.xy, r2\n"
    "MAD r5, r4, b.x, b.y\n"
    "FLR r5, r5\n"
    "ADD r6.x, r4.w, -in.tex1.y\n"
    "ADD r6.x, -|r6.x|, f.z\n"
    "KIL r6.x\n"
    "SGE r6.xy, r5, b.z\n"
    "MAD r5.xy, r6, -b.z, r5\n"
    "MAD r7.xy, r6, -f.x, f.y\n"
    "MAD r2.xy, r2, r7, r6\n"
    "MUL r2.xy, r2, p.z\n"
    "MAD r2.xy, r5, b.w, r2\n"
    "TEX r8, r2, tex2D 1\n"
    "MAD r6.x, r8.x, b.x, -b.y\n"
    "KIL r6.x\n"
    "MAD r9.x, r8.x, c.x, c.y\n"
    "MAD r9.x, r5.z, c.z, r9.x\n"
    "FRC r9.x, r9.x\n"
    "MUL r9.x, r9.x, c.w\n"
    "MOV r9.y, in.tex1.x\n"
    "TEX r4, r9, tex2D 2\n"
    "MOV r4.w, in.col0.w\n"
    "MOV o.color, r4\n";

static int calc_program(G3D *d)
{
    GFX2_3dProgram head;
    G3D_AsmConst constants[32];
    u32 code[512], n = 32, id;
    int rc = g3d_asm(0, calc_shader, &head, code, 512, constants, &n);
    if (!rc) rc = g3d_program(d, &head, code, constants, n, &id);
    if (rc) return rc;
    head.h.bytes = offsetof(GFX2_3dProgram, code);
    head.sid = id;
    return g3d_state(d, &head.h);
}

static int calc_bind(G3D *d, int unit, u32 id)
{
    GFX2_3dTexture tx = {.h={GFX2_EXT_3D_TEXTURE,sizeof(tx)}, .unit=unit, .sid=id,
        .flags=GFX2_TX_UNNORMALIZED, .wrap_s=2, .wrap_t=2, .wrap_r=2};
    return g3d_state(d, &tx.h);
}

static int calc_texture(G3D *d, int w, int h, int fmt, u32 *id, void *data, int pitch)
{
    GFX2_SurfaceSpec spec = {.w=w,.h=h,.d=1,.fmt=fmt,.usage=GFX2_USE_TEXTURE,
                             .levels=1,.samples=1};
    int rc = g3d_texture(d, &spec, id);
    return rc ? rc : g3d_upload(d, *id, 0, 0, 0, data, pitch);
}

static int calc_expand(int k, int max)
{
    if (!k) return 0;
    return k == max ? 255 : 255*k/max + 1;
}

static void calc_palette(u32 *buf, int line, int narrow)
{
    for (int r = 0; r < 256; ++r) for (int c = 0; c < 256; ++c) {
        int red = (5*c + 3*r) & 255, green = (255-c) ^ (7*r & 255);
        int blue = (73*c + 29*r) & 255;
        if (line) { red ^= 255; green ^= 255; blue ^= 255; }
        if (narrow) {
            red = calc_expand(red >> 3, 31);
            green = calc_expand(green >> 2, 63);
            blue = calc_expand(blue >> 3, 31);
        }
        buf[256*r+c] = 0xff000000 | red << 16 | green << 8 | blue;
    }
}

/* Reuse the read buffer for each upload. */
static int calc_setup(G3D *d, u32 *buf, int narrow, u32 *map, u32 *pal)
{
    u32 pat;
    for (int y = 0; y < 16; ++y) for (int x = 0; x < 1024; ++x) {
        int n = y/8*128 + x/8, i = x%8, j = y%8;
        ((u8 *)buf)[1024*y+x] = n < 128 && ((i+2*j+n)&3) ? 0 : 1+(7*n+3*i+5*j)%255;
    }
    int rc = calc_texture(d, 1024, 16, GFX2_FMT_L8, &pat, buf, 1024);
    for (int b = 0; !rc && b < 4; ++b) {
        for (int y = 0; y < 64; ++y) for (int x = 0; x < 64; ++x) {
            int h = 7*x + 13*y + 29*b;
            int n = (b == 3 ? 128 : 0) + ((5*x + 3*y + 17*b) & 127);
            int red = (n & 127) + 128*(h & 1);
            int green = (n >> 7) + 128*((h >> 1) & 1);
            buf[y*64+x] = ((h & 12) ? 0 : 0xff000000) | red << 16 | green << 8 | (37*h & 255);
        }
        rc = calc_texture(d, 64, 64, GFX2_FMT_ARGB8888, &map[b], buf, 256);
    }
    if (rc) return rc;
    calc_palette(buf, 0, narrow);
    rc = calc_texture(d, 256, 256, GFX2_FMT_ARGB8888, pal, buf, 1024);
    if (!rc) rc = calc_program(d);
    if (!rc) rc = calc_bind(d, 1, pat);
    if (!rc) rc = calc_bind(d, 2, *pal);
    return rc;
}

static int calc_draw(G3D *d, u32 *map, int line)
{
    static G3D_TLV vertices[960];
    static const int dx[] = {0,5,-7,100}, dy[] = {0,3,250,-9};
    int bands = line ? 240 : 1;
    for (int pass = 0; pass < 4+line; ++pass) {
        int b = pass == 4 ? 2 : 3-pass;
        float side = line && b == 2 ? (pass == 4 ? 1 : 0) : 0.5f;
        for (int y = 0; y < bands; ++y) {
            int us = (line ? -3-(b+1)*y : dx[b]) & 511;
            int vs = (line ? y-17*b+(y&1) : dy[b]) & 511;
            for (int k = 0; k < 4; ++k) {
                int x = k == 1 || k == 2 ? 320 : 0;
                int height = k < 2 ? 0 : (line ? 1 : 240);
                vertices[4*y+k] = (G3D_TLV){.x=x,.y=y+height,.rhw=1,.color=0xffffffff,
                    .s=us+x,.t=vs+height,.s2=(3*y & 255)+0.5f,.t2=side};
            }
        }
        int rc = calc_bind(d, 0, map[b]);
        if (!rc) rc = g3d_draw_tlv(d, 8, vertices, 4*bands, NULL, 0);
        if (rc) return rc;
    }
    return 0;
}

static u32 calc_expected(int x, int y, int line, int narrow)
{
    static const int scroll[][2] = {{0,0},{5,3},{-7,250},{100,-9}};
    static const int order[] = {3,2,1,0,2};
    int c = 0;
    for (int p = 0; p < (line ? 5 : 4); ++p) {
        int b = order[p];
        int sx = line ? -3-(b+1)*y : scroll[b][0];
        int sy = line ? -17*b+(y&1) : scroll[b][1];
        int u = (x+sx)&511, v = (y+sy)&511;
        int cx = u>>3, cy = v>>3, i = u&7, j = v&7;
        int h = 7*cx + 13*cy + 29*b;
        if (h & 1) i = 7-i;
        if (h & 2) j = 7-j;
        int tile = 128*(b == 3) + ((5*cx+3*cy+17*b)&127);
        if (tile < 128 && ((i+2*j+tile)&3)) continue;
        int n = 1 + (7*tile+3*i+5*j)%255;
        int front = ((h>>2)&3) == 0;
        if (line && b == 2 && front != (p == 4)) continue;
        c = (n + (37*h & 255)) & 255;
    }
    int r = line ? (3*y & 255) : 0;
    int rgb = ((5*c+3*r)&255)<<16 | ((255-c)^(7*r&255))<<8 | ((73*c+29*r)&255);
    if (line) rgb ^= 0xffffff;
    if (narrow) {
        int red = rgb>>19, green = (rgb>>10)&63, blue = (rgb>>3)&31;
        rgb = (red*8+(red>>2))<<16 | (green*4+(green>>4))<<8 | (blue*8+(blue>>2));
    }
    return 0xff000000 | rgb;
}

static void calc_bg(GX *g, u32 a, u32 gen)
{
    GFX2_SessionInfo info;
    G3D *d;
    int rc = api->gfx2_session_info(a, &info);
    if (rc) { calc_fail("bg4", "session", rc); return; }
    int narrow = info.transfer_fmt == GFX2_FMT_RGB565;
    if (narrow || info.transfer_fmt == GFX2_FMT_XRGB8888)
        rc = g3d_open(g, 320, 240, G3D_ROUTE_PROGRAM, &d);
    else rc = OS32_ERR_NOSYS;
    if (rc == OS32_ERR_NOSYS) {
        strcpy(calc_lines[calc_count++], "gfxdiag calc bg4 NOSYS\n");
        return;
    }
    if (rc) { calc_fail("bg4", "open", rc); return; }

    u32 map[4], pal, *buf = malloc(320*240*sizeof(*buf));
    const char *step = "setup";
    rc = buf ? calc_setup(d, buf, narrow, map, &pal) : OS32_ERR_NOSPC;
    int errors = 0;
    for (int line = 0; !rc && line < 2; ++line) {
        step = line ? "line" : "one";
        if (!calc_ready("bg4")) {
            if (calc_timeout) calc_times(line ? "bg4 line" : "bg4 one", NULL, 0);
            goto close;
        }
        if (line) {
            calc_palette(buf, 1, narrow);
            rc = g3d_upload(d, pal, 0, 0, 0, buf, 1024);
        }
        if (!rc) rc = calc_draw(d, map, line);
        if (!rc) rc = g3d_read(d, 0, 0, 320, 240, buf);
        if (rc) break;
        int bad = 0;
        for (int y = 0; y < 240; ++y) for (int x = 0; x < 320; ++x) {
            u32 got = buf[320*y+x], want = calc_expected(x, y, line, narrow);
            if (got == want) continue;
            ++bad;
            if (!detail[0]) snprintf(detail, sizeof(detail),
                "gfxdiag calc bg4 FAIL %s (%d,%d) got=%06lx want=%06lx\n",
                step, x, y, got & 0xffffff, want & 0xffffff);
        }
        if (bad) snprintf(calc_lines[calc_count++], 96,
                          "gfxdiag calc bg4 %s pixel_errors=%d\n", step, bad);
        errors += bad;
    }
    for (int line = 0; !errors && !rc && line < 2; ++line) {
        u32 us[20], start, end, hi, done, fence;
        int n = 0;
        step = line ? "line" : "one";
        while (n < 20 && calc_ready("bg4")) {
            rc = api->sys_time_now(&start, &hi);
            if (!rc) rc = calc_draw(d, map, line);
            if (!rc) rc = g3d_flush(d);
            if (!rc) rc = api->gfx2_submit(a, NULL, 0, gen, &done, &fence);
            if (!rc && fence) rc = api->gfx2_fence_wait(a, fence, 1000);
            if (!rc) rc = api->sys_time_now(&end, &hi);
            if (rc) break;
            us[n++] = end-start;
        }
        if (!rc) calc_times(line ? "bg4 line pixel_errors=0" : "bg4 one pixel_errors=0", us, n);
        if (n < 20) break;
    }
    if (rc) calc_fail("bg4", step, rc);
close:
    free(buf);
    rc = g3d_close(d);
    if (rc) calc_fail("bg4", "close", rc);
}

static int calc_copy(u32 a, u32 gen, u32 sid, int readback, u32 *buf)
{
    if (readback) {
        GFX2_Op get = {.op=GFX2_OP_READBACK,.src=sid,.data=(u32)buf,.pitch=4096,.sw=1024,.sh=1};
        return stretch_submit(a, gen, &get);
    }
    void *va;
    u32 pitch;
    int rc = api->gfx2_lock(sid, GFX2_LOCK_READONLY, &va, &pitch);
    if (rc) return rc;
    memcpy(buf, va, 4096);
    return api->gfx2_unlock(sid);
}

static void calc_read(u32 a, u32 gen)
{
    static u32 w[1024], buf[1024];
    u32 sid;
    if (api->gfx2_surface_create(a, 1024, 1, GFX2_FMT_XRGB8888, GFX2_POOL_VRAM,
                                 GFX2_USE_RENDER2D, &sid)) {
        strcpy(calc_lines[calc_count++], "gfxdiag calc read4k NOSYS\n");
        return;
    }
    for (int i = 0; i < 1024; ++i) w[i] = 0x01000193ul*(i+1);
    GFX2_Op put = {.op=GFX2_OP_HOSTDATA,.dst=sid,.data=(u32)w,.pitch=4096,.dw=1024,.dh=1};
    int rc = stretch_submit(a, gen, &put);
    const char *step = "put";
    int bad[2] = {0};
    for (int path = 0; !rc && path < 2; ++path) {
        if (!calc_ready("read4k")) {
            if (calc_timeout) calc_times(path ? "read4k readback" : "read4k lock", NULL, 0);
            goto release;
        }
        memset(buf, 0, sizeof(buf));
        step = path ? "readback" : "lock";
        rc = calc_copy(a, gen, sid, path, buf);
        if (rc) break;
        for (int i = 0; i < 1024; ++i) {
            u32 got = buf[i] & 0xffffff, want = w[i] & 0xffffff; /* X は決まった値でない */
            if (got == want) continue;
            bad[path] = 1;
            if (!detail[0]) snprintf(detail, sizeof(detail),
                "gfxdiag calc read4k FAIL %s x=%d got=%06lx want=%06lx\n", step, i, got, want);
            break;
        }
    }
    for (int path = 0; !rc && path < 2; ++path) {
        if (bad[path]) continue;
        step = path ? "readback" : "lock";
        u32 us[20], start, end, hi;
        int n = 0;
        while (n < 20 && calc_ready("read4k")) {
            rc = api->sys_time_now(&start, &hi);
            if (!rc) rc = calc_copy(a, gen, sid, path, buf);
            if (!rc) rc = api->sys_time_now(&end, &hi);
            if (rc) break;
            us[n++] = end-start;
        }
        if (!rc) calc_times(path ? "read4k readback" : "read4k lock", us, n);
        if (n < 20) break;
    }
    if (rc) calc_fail("read4k", step, rc);
release:
    rc = api->gfx2_surface_free(sid);
    if (rc) calc_fail("read4k", "free", rc);
}

static void calc_mix(void)
{
    static short w[256][4];
    static long acc[1024][2];
    static volatile short out[1024][2];
    short (*wave)[1024] = malloc(64*sizeof(*wave));
    if (!wave) { calc_fail("mix64", "malloc", OS32_ERR_NOSPC); return; }
    for (int v = 0; v < 64; ++v)
        for (int i = 0; i < 1024; ++i)
            wave[v][i] = ((i*(v+3)*37)&1023)*64 - 32768;
    for (int k = 0; k < 256; ++k) {
        int square = k*k, cube = square*k;
        w[k][0] = (-cube + 512*square - 65536*k)/2048;
        w[k][1] = (3*cube - 1280*square + 33554432)/2048;
        w[k][2] = (-3*cube + 1024*square + 65536*k)/2048;
        w[k][3] = (cube - 256*square)/2048;
    }
    u32 us[20], start, end, hi;
    int n = 0, rc = 0;
    while (n < 20 && calc_ready("mix64")) {
        rc = api->sys_time_now(&start, &hi);
        if (rc) break;
        memset(acc, 0, sizeof(acc));
        for (int v = 0; v < 64; ++v) {
            int phase = 0x10000;
            for (int i = 0; i < 1024; ++i) {
                int p = phase>>16, k = (phase>>8)&255;
                int s = (w[k][0]*wave[v][p-1] + w[k][1]*wave[v][p] +
                         w[k][2]*wave[v][p+1] + w[k][3]*wave[v][p+2]) >> 14;
                acc[i][0] += s*(256-4*v);
                acc[i][1] += s*(4*v+4);
                phase += 0x8000 + 0x100*v;
            }
        }
        for (int i = 0; i < 1024; ++i) for (int j = 0; j < 2; ++j) {
            long s = acc[i][j] >> 10;
            out[i][j] = s < -32768 ? -32768 : s > 32767 ? 32767 : s;
        }
        rc = api->sys_time_now(&end, &hi);
        if (rc) break;
        us[n++] = end-start;
    }
    (void)out;
    if (rc) calc_fail("mix64", "time", rc);
    else calc_times("mix64 cpu", us, n);
    free(wave);
}

static int calc_run(GX *g, u32 a, u32 gen)
{
    u32 hi;
    int rc = api->sys_time_now(&calc_start, &hi);
    if (rc) { calc_fail("bg4", "time", rc); return rc; }
    GFX2_HeadInfo head;
    rc = api->gfx2_head_info(a, 0, &head);
    if (rc) { calc_fail("bg4", "head", rc); return rc; }
    for (int f = 0; f < 2 && !calc_timeout; ++f) {
        GFX2_ModeInfo m;
        GFX2_ModeWant want = {.w=head.w,.h=head.h,.bpp=f ? 32 : 16};
        rc = gfx2_draw_mode_pick(g, &want, &m);
        if (rc == OS32_ERR_NOSYS) continue;
        if (!rc) rc = gfx2_draw_mode(g, m.id);
        if (rc) { calc_fail("bg4", "mode", rc); break; }
        snprintf(calc_lines[calc_count++], 96, "gfxdiag calc screen %dbpp\n", f ? 32 : 16);
        calc_bg(g, a, gen);
    }
    if (!calc_count) strcpy(calc_lines[calc_count++], "gfxdiag calc bg4 NOSYS\n");
    if (!calc_timeout) calc_read(a, gen);
    if (!calc_timeout) calc_mix();
    return detail[0] != 0;
}
