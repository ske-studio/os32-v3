#include "pad2_map.h"

#define CHECK(expr) do { if (!(expr)) return __LINE__; } while (0)

static int same(const void *a, const void *b, unsigned size)
{
    const u8 *x = a, *y = b;
    for (unsigned i = 0; i < size; i++)
        if (x[i] != y[i])
            return 0;
    return 1;
}

int probe(void)
{
    Pad2Map map, saved;
    for (unsigned i = 0; i < sizeof(map); i++)
        ((u8 *)&map)[i] = 0xa5;
    saved = map;
    CHECK(sizeof(map) == 64 && sizeof(Pad2Raw) == 36);
#ifdef EMPTY_TABLE
    CHECK(pad2_map_lookup(0x1234, 0x5678, 0x0102, &map) == 0);
    CHECK(same(&map, &saved, sizeof(map)));
#else
    CHECK(pad2_map_lookup(0x1234, 0x5678, 0x0103, &map) == 0);
    CHECK(same(&map, &saved, sizeof(map)));
    const Pad2Map expected = {
        .vid = 0x1234, .pid = 0x5678, .ver = 0x0102,
        .btn_src = {[0] = 0x41, [3] = 0x52, [12] = 0x3f},
        .axis_src = {0xe2, 0x61, 0x67, 0x60, 0x6a, 0x72}
    };
    CHECK(pad2_map_lookup(0x1234, 0x5678, 0x0102, &map) == 1);
    CHECK(same(&map, &expected, sizeof(map)));

    Pad2Raw raw = {.nbtn = 32, .naxis = 8, .nhat = 2,
                   .btn = 1u << 31, .hat = {3, 3}};
    IN2_Gamepad g, zero = {0};
    map.axis_src[4] = map.btn_src[13] = 0xea;
    map.axis_src[5] = 0x62;
    CHECK(!pad2_map_apply(&map, &raw, 0, &g));
    CHECK(g.buttons == 0x1009 && !g.lt && !g.rt);
    CHECK(!pad2_map_apply(&map, &raw, 4, &g));
    if (g.lt != 255)
        return 201;
    CHECK(g.buttons == 0x3009 && g.rt == 128);

    raw.nbtn = 31;
    raw.nhat = 1;
    raw.hat[0] = 0;
    raw.naxis = 2;
    raw.axis[2] = raw.axis[7] = 45;
    CHECK(!pad2_map_apply(&map, &raw, 255, &g));
    CHECK(same(&g, &zero, sizeof(g)));

    raw = (Pad2Raw){.naxis = 3};
    map = (Pad2Map){.btn_src = {0xea, 0xf2, 0x6a, 0x72},
                    .axis_src = {0xe2, 0x62, 0x62, 0xe2, 0xea, 0xf2}};
    static const struct {
        int x, flipped, plus_inv, minus_inv, plus, minus, buttons;
    } cases[] = {
        {-32768, 32767, 0, 0, 0, 255, 8},
        {-16384, 16384, 0, 127, 0, 128, 8},
        {-16383, 16383, 0, 128, 0, 127, 2},
        {-1, 1, 0, 255, 0, 0, 2},
        {0, 0, 255, 255, 0, 0, 3},
        {1, -1, 255, 0, 0, 0, 1},
        {16383, -16383, 128, 0, 127, 0, 1},
        {16384, -16384, 127, 0, 128, 0, 4},
        {32767, -32767, 0, 0, 255, 0, 4}
    };
    for (unsigned i = 0; i < sizeof(cases) / sizeof(*cases); i++) {
        raw.axis[2] = cases[i].x;
        map.axis_src[4] = 0xea;
        map.axis_src[5] = 0xf2;
        CHECK(!pad2_map_apply(&map, &raw, 4, &g));
        CHECK(g.lx == cases[i].flipped && g.ly == cases[i].flipped);
        CHECK(g.rx == cases[i].x && g.ry == cases[i].x);
        CHECK(g.lt == cases[i].plus_inv && g.rt == cases[i].minus_inv);
        CHECK(g.buttons == cases[i].buttons);
        map.axis_src[4] = 0x6a;
        map.axis_src[5] = 0x72;
        CHECK(!pad2_map_apply(&map, &raw, 4, &g));
        CHECK(g.lt == cases[i].plus && g.rt == cases[i].minus);
    }

    map = (Pad2Map){.axis_src = {[4] = 0x20, [5] = 0x42}};
    raw = (Pad2Raw){.nbtn = 1, .btn = 1, .nhat = 1, .hat = {3}};
    CHECK(!pad2_map_apply(&map, &raw, 0, &g));
    CHECK(g.lt == 255 && g.rt == 255 && !g.buttons);
    IN2_Gamepad before = g;
    for (int i = 0; i < 3; i++) {
        raw = (Pad2Raw){.nbtn = i == 0 ? 33 : 0, .naxis = i == 1 ? 9 : 0,
                        .nhat = i == 2 ? 3 : 0};
        CHECK(pad2_map_apply(&map, &raw, 0, &g) == -1);
        CHECK(same(&g, &before, sizeof(g)));
    }
#endif
    return 0;
}
