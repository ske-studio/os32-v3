#include "g3d_int.h"
#include <stddef.h>
#include <string.h>

struct parser {
    const char *p;
    int vp, count;
    char names[32][16];
    float value[32][4];
};

static int digit(char c) { return c >= '0' && c <= '9'; }
static int letter(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }

static int equal(const char *a, const char *b)
{
    while (*a && *a == *b) { ++a; ++b; }
    return *a == *b;
}

static char peek(struct parser *p)
{
    while (*p->p == ' ' || *p->p == '\t') ++p->p;
    return *p->p;
}

static int take(struct parser *p, char c)
{
    if (peek(p) != c) return 0;
    ++p->p;
    return 1;
}

static int word(struct parser *p, char name[16])
{
    if (!letter(peek(p))) return 0;
    int n = 0;
    while (letter(*p->p) || digit(*p->p) || *p->p == '_') {
        if (n == 15) return 0;
        name[n++] = *p->p++;
    }
    name[n] = 0;
    return n;
}

static int number(struct parser *p, u32 max, u32 *v)
{
    if (!digit(peek(p))) return 0;
    *v = 0;
    while (digit(*p->p)) {
        *v = *v*10 + (*p->p++ - '0');
        if (*v > max) return 0;
    }
    return 1;
}

static int literal(struct parser *p, float v[4])
{
    if (!take(p, '{')) return 0;
    for (int i = 0; i < 4; ++i) {
        int neg = take(p, '-');
        if (!digit(peek(p))) return 0;
        float x = 0, part = 0, scale = 1;
        while (digit(*p->p)) x = x*10 + (*p->p++ - '0');
        if (*p->p == '.') {
            ++p->p;
            if (!digit(*p->p)) return 0;
            while (digit(*p->p)) {
                scale *= 0.1f;
                part += (*p->p++ - '0')*scale;
            }
        }
        v[i] = neg ? -(x+part) : x+part;
        if (take(p, '}')) return 1;
        if (!take(p, ',')) return 0;
    }
    return 0;
}

static int symbol(struct parser *p, const char *name, int add)
{
    for (int i = 0; i < p->count; ++i)
        if (equal(name, p->names[i])) return i;
    if (!add || p->count == 32) return -1;
    char *dst = p->names[p->count];
    do { *dst++ = *name; } while (*name++);
    return p->count++;
}

static int component(char c)
{
    return c == 'x' ? 0 : c == 'y' ? 1 : c == 'z' ? 2 : c == 'w' ? 3 : -1;
}

static int suffix(struct parser *p, u32 *bits, int mask)
{
    *bits = mask ? 15 : 0xe4;
    if (!take(p, '.')) return 1;
    char name[16];
    int n = word(p, name);
    if (!n || n > 4 || (!mask && n != 1 && n != 4)) return 0;
    *bits = 0;
    for (int i = 0; i < n; ++i) {
        int c = component(name[i]);
        if (c < 0 || (mask && *bits >= (1u << c))) return 0;
        *bits |= mask ? 1u << c : (u32)c << (2*i);
    }
    if (!mask && n == 1) *bits *= 0x55;
    return 1;
}

static int reg_index(struct parser *p, const char *name, int output, u32 *idx)
{
    static const char vin[][8] = {"pos","weight","normal","col0","col1","fog"};
    static const char vout[][8] = {"pos","col0","col1","bfc0","bfc1","fog","psz"};
    static const char fin[][8] = {"pos","col0","col1","fog"};
    static const char fout[][8] = {"color","depth"};
    const char (*list)[8] = p->vp ? (output ? vout : vin) : (output ? fout : fin);
    int n = p->vp ? (output ? 7 : 6) : (output ? 2 : 4);
    for (int i = 0; i < n; ++i)
        if (equal(name, list[i])) { *idx = i; return 1; }
    if (!p->vp && output) return 0;
    if (!p->vp && equal(name, "face")) { *idx = 14; return 1; }
    if (name[0] != 't' || name[1] != 'e' || name[2] != 'x' ||
        name[3] < '0' || name[3] > '7' || name[4]) return 0;
    *idx = (p->vp ? (output ? 7 : 8) : 4) + name[3]-'0';
    return 1;
}

static int temp(const char *s, u32 *idx)
{
    if (*s++ != 'r' || !digit(*s)) return 0;
    *idx = *s++ - '0';
    if (digit(*s)) *idx = 10*(*idx) + (*s++ - '0');
    return !*s && *idx < 32;
}

static int source(struct parser *p, struct g3d_asm_src *s)
{
    char name[16];
    s->neg = take(p, '-');
    s->abs = take(p, '|');
    s->kind = 3;
    if (!p->vp && peek(p) == '{') {
        if (!literal(p, s->imm)) return 0;
    } else if (!word(p, name)) return 0;
    else if (temp(name, &s->index)) s->kind = 1;
    else if (equal(name, "in")) {
        s->kind = 2;
        if (!take(p, '.') || !word(p, name) || !reg_index(p, name, 0, &s->index)) return 0;
    } else if (p->vp) {
        if (!equal(name, "c") || !take(p, '[') || !number(p, 467, &s->index) ||
            !take(p, ']')) return 0;
    } else {
        s->name = symbol(p, name, 0);
        if (s->name < 0) return 0;
        s->symbol = p->names[s->name];
        memcpy(s->imm, p->value[s->name], sizeof(s->imm));
    }
    return suffix(p, &s->swz, 0) && (!s->abs || take(p, '|'));
}

static int condition(struct parser *p, struct g3d_asm_insn *i)
{
    static const char names[][3] = {"LT","EQ","LE","GT","NE","GE"};
    if (!take(p, '(')) return 1;
    char name[16];
    if (!word(p, name)) return 0;
    for (int j = 0; j < 6; ++j)
        if (equal(name, names[j])) {
            i->cond = j+1;
            return suffix(p, &i->cond_swz, 0) && take(p, ')');
        }
    return 0;
}

static int operands(struct parser *p, struct g3d_asm_insn *i)
{
    char name[16];
    int n = word(p, name);
    if (!n) return 0;
    if (p->vp && take(p, ':')) {
        int id = symbol(p, name, 1);
        if (id < 0) return 0;
        i->op[0] = ':';
        i->nsrc = 1;
        i->src[0].kind = 5;
        i->src[0].index = id;
        return 1;
    }
    char *op = i->op;
    if (n >= (int)sizeof(i->op)) return 0;
    memcpy(op, name, n+1);
    if (p->vp && (equal(op, "BRA") || equal(op, "CAL"))) {
        if (!word(p, name)) return 0;
        int id = symbol(p, name, 1);
        if (id < 0) return 0;
        i->nsrc = 1;
        i->src[0].kind = 5;
        i->src[0].index = id;
        return condition(p, i);
    }
    if (p->vp && equal(op, "RET")) return condition(p, i);
    if (!p->vp) {
        if (equal(op, "ELSE") || equal(op, "ENDIF") || equal(op, "ENDREP")) return 1;
        if (equal(op, "REP")) {
            i->nsrc = 1;
            return number(p, 255, &i->src[0].index) && i->src[0].index;
        }
        if (equal(op, "IF") || equal(op, "KIL")) {
            if (equal(op, "IF") || (peek(p) && peek(p) != '(')) {
                i->nsrc = 1;
                if (!source(p, i->src)) return 0;
            }
            return equal(op, "IF") || condition(p, i);
        }
    }
    if (take(p, '.')) {
        if (!word(p, name)) return 0;
        if (equal(name, "sat")) {
            i->sat = 1;
            if (take(p, '.')) {
                if (!word(p, name) || !equal(name, "c")) return 0;
                i->cc_update = 1;
            }
        } else if (equal(name, "c")) i->cc_update = 1;
        else return 0;
    }
    if (!word(p, name)) return 0;
    if (temp(name, &i->dst_index)) i->dst_kind = 1;
    else {
        if (!equal(name, "o") || !take(p, '.') || !word(p, name) ||
            !reg_index(p, name, 1, &i->dst_index)) return 0;
        i->dst_kind = 2;
    }
    if (!suffix(p, &i->mask, 1)) return 0;
    int tex = !p->vp && (equal(op,"TEX") || equal(op,"TXP") || equal(op,"TXB") || equal(op,"TXL"));
    while (take(p, ',')) {
        if (i->nsrc == 3) return 0;
        struct g3d_asm_src *s = &i->src[i->nsrc++];
        if (tex && i->nsrc == 2) {
            s->kind = 4;
            if (!word(p, name) || !(equal(name,"tex2D") || equal(name,"tex3D") ||
                equal(name,"texcube")) || !number(p, 15, &s->index)) return 0;
        } else if (!source(p, s)) return 0;
        for (u32 j = 0; j+1 < i->nsrc; ++j) {
            const struct g3d_asm_src *a = &i->src[j];
            if (a->kind != s->kind) continue;
            if (s->kind == 2 && a->index != s->index) return 0;
            if (s->kind == 3 && (a->index != s->index || a->name != s->name ||
                (!p->vp && s->name < 0))) return 0;
        }
    }
    return i->nsrc && (!tex || i->nsrc == 2) && condition(p, i);
}

int g3d_asm_parse(const char *text, u32 stage,
                  int (*emit)(void *, const struct g3d_asm_insn *), void *ctx, u32 *line)
{
    struct parser p = {.vp = stage};
    *line = 0;
    while (*text) {
        char buf[256];
        int n = 0, comment = 0;
        ++*line;
        while (*text && *text != '\n') {
            unsigned char c = *text++;
            if (c == '\r') continue;
            if (n == 255 || c > 127) return OS32_ERR_INVAL;
            if (c == '#') comment = 1;
            buf[n++] = comment ? 0 : c;
        }
        if (*text) ++text;
        buf[n] = 0;
        p.p = buf;
        if (!peek(&p)) continue;
        if (!stage && take(&p, '!')) {
            char name[16];
            if (!word(&p, name) || !take(&p, '=') || symbol(&p, name, 0) >= 0)
                return OS32_ERR_INVAL;
            int id = symbol(&p, name, 1);
            if (id < 0 || !literal(&p, p.value[id]) || peek(&p)) return OS32_ERR_INVAL;
            continue;
        }
        struct g3d_asm_insn i = {.cond=7, .cond_swz=0xe4, .line=*line};
        for (int j = 0; j < 3; ++j) i.src[j].name = -1;
        if (!operands(&p, &i) || peek(&p)) return OS32_ERR_INVAL;
        int rc = emit(ctx, &i);
        if (rc) return rc;
    }
    return 0;
}

struct vp {
    u32 *code, capacity, words, inputs, outputs;
    struct { u32 defined, used, target; } label[32];
};

/* §7.3。envytools xf/isa.rst の Curie 欄、Mesa nv30_transfer.c の MOV と照合。 */
static u32 swizzle(u32 s)
{
    return ((s & 3) << 6) | ((s & 12) << 2) | ((s & 48) >> 2) | (s >> 6);
}

static int emit_vp(void *ctx, const struct g3d_asm_insn *i)
{
    static const struct { char name[4]; unsigned char op, scalar, args; } ops[] = {
        {"MOV",1,0,1}, {"MUL",2,0,2}, {"ADD",3,0,2}, {"MAD",4,0,3},
        {"DP3",5,0,2}, {"DPH",6,0,2}, {"DP4",7,0,2}, {"DST",8,0,2},
        {"MIN",9,0,2}, {"MAX",10,0,2}, {"SLT",11,0,2}, {"SGE",12,0,2},
        {"RCP",2,1,1}, {"RSQ",4,1,1}, {"EXP",5,1,1}, {"LOG",6,1,1},
        {"LIT",7,1,1}, {"BRA",9,1,1}, {"CAL",11,1,1}, {"RET",12,1,0}
    };
    struct vp *v = ctx;
    if (i->op[0] == ':') {
        u32 id = i->src[0].index;
        if (v->label[id].defined) return OS32_ERR_INVAL;
        v->label[id].defined = i->line;
        v->label[id].target = v->words/4;
        return 0;
    }
    u32 j = 0, count = sizeof(ops)/sizeof(ops[0]);
    while (j < count && !equal(ops[j].name, i->op)) ++j;
    if (j == count || ops[j].args != i->nsrc || v->words == 2048) return OS32_ERR_INVAL;
    if (v->words+4 > v->capacity) return OS32_ERR_NOSPC;

    u32 op = ops[j].op, scalar = ops[j].scalar;
    u32 output = i->dst_kind == 2, temp_id = i->dst_kind == 1 ? i->dst_index : 63;
    u32 mask = 0;
    for (int k = 0; k < 4; ++k) mask |= ((i->mask >> k) & 1) << (3-k);
    u32 *w = v->code + v->words;
    w[0] = (swizzle(i->cond_swz) << 2) | (i->cond << 10) | ((i->cond != 7) << 13) |
           (i->cc_update * (scalar ? 0x4000 : 0x20004000)) | ((scalar ? 63 : temp_id) << 15) |
           (i->sat << 26) | ((!scalar && output) << 30);
    w[1] = op << (scalar ? 27 : 22);
    w[3] = ((output ? i->dst_index : 31) << 2) |
           ((scalar && !output ? temp_id & 31 : 31) << 7) | (output << 12) |
           (mask << (scalar ? 17 : 13));
    if (output && i->dst_index) {
        u32 id = i->dst_index;
        v->outputs |= 1u << (id <= 6 ? id-1 : id+7);
    }
    u32 src[3] = {0x1b02, 0x1b02, 0x1b02};
    for (u32 a = 0; a < i->nsrc; ++a) {
        const struct g3d_asm_src *s = &i->src[a];
        if (s->kind == 5) {
            /* 飛び先の上位欄に札の番号を仮置き。 */
            if (!v->label[s->index].used) v->label[s->index].used = i->line;
            src[2] = (src[2] & 255) | (s->index << 11);
            continue;
        }
        u32 slot = scalar || (op == 3 && a == 1) ? 2 : a;
        src[slot] = s->kind | (swizzle(s->swz) << 8) | (s->neg << 16);
        w[0] |= s->abs << (21+slot);
        if (s->kind == 1) src[slot] |= s->index << 2;
        if (s->kind == 2) {
            w[1] |= s->index << 8;
            v->inputs |= 1u << s->index;
        }
        if (s->kind == 3) w[1] |= s->index << 12;
    }
    w[1] |= src[0] >> 9;
    w[2] = (src[0] << 23) | (src[1] << 6) | (src[2] >> 11);
    w[3] |= src[2] << 21;
    v->words += 4;
    return 0;
}

int g3d_asm_vp(const char *text, GFX2_3dProgram *head, u32 *code, u32 max_words)
{
    struct vp v = {.code=code, .capacity=max_words};
    u32 line;
    int rc = g3d_asm_parse(text, 1, emit_vp, &v, &line);
    if (rc) {
        if (rc == OS32_ERR_INVAL) head->offset = line;
        return rc;
    }
    u32 error = 0;
    for (int j = 0; j < 32; ++j) {
        u32 bad = !v.label[j].defined ? v.label[j].used :
                  v.label[j].target == v.words/4 ? v.label[j].defined : 0;
        if (bad && (!error || bad < error)) error = bad;
    }
    if (error || !v.words) {
        head->offset = error ? error : 1;
        return OS32_ERR_INVAL;
    }
    for (u32 j = 0; j < v.words; j += 4) {
        u32 op = code[j+1] >> 27;
        if (op != 9 && op != 11) continue;
        u32 t = v.label[code[j+2] & 63].target;
        code[j+2] = (code[j+2] & ~63u) | (t >> 3);
        code[j+3] |= t << 29;
    }
    code[v.words-1] |= 1;
    GFX2_3dProgram h = {.h={GFX2_EXT_3D_PROGRAM, offsetof(GFX2_3dProgram, code)+4*v.words},
                        .stage=1, .lang=1, .words=v.words, .in_mask=v.inputs, .out_mask=v.outputs};
    memcpy(head, &h, offsetof(GFX2_3dProgram, code));
    return 0;
}

int g3d_e_asm(u32 stage, const char *text, GFX2_3dProgram *head, u32 *code,
              u32 max_words, G3D_AsmConst *consts, u32 *nconst)
{
    if (stage > 1 || !text || !head || !code) return OS32_ERR_INVAL;
    if (stage) return g3d_asm_vp(text, head, code, max_words);
    return g3d_asm_fp(text, head, code, max_words, consts, nconst);
}
