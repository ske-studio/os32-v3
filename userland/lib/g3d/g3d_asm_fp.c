#include "g3d_int.h"
#include <stddef.h>
#include <string.h>

#define TRY(call) do { int rc_ = (call); if (rc_) return rc_; } while (0)

static int same(const char *a, const char *b)
{
    for (int i = 0; i < 15; ++i) {
        if (a[i] != b[i]) return 0;
        if (!a[i]) break;
    }
    return 1;
}

int g3d_e_fp_constant(G3D *d, u32 id, const char *name, const float v[4])
{
    if (!d) return OS32_ERR_INVAL;
    if (d->route != G3D_ROUTE_PROGRAM) return OS32_ERR_NOSYS;
    if (!id || id > G3D_MAX_OBJECTS || !name || !v) return OS32_ERR_INVAL;
    struct g3d_obj *o = &d->obj[id-1];
    if (o->kind != 2 || o->head.stage) return OS32_ERR_INVAL;
    u32 first = o->nconst;
    for (u32 j = 0; j < o->nconst; ++j) {
        if (!same(name, o->consts[j].name)) continue;
        if (o->consts[j].word > o->head.words-4) return OS32_ERR_INVAL;
        if (first == o->nconst) first = j;
    }
    if (first == o->nconst) return OS32_ERR_INVAL;
    u32 slot = o->slot + o->used;
    if (slot == 16) {
        TRY(g3d_e_flush(d));
        slot = 0;
    }
    if (!o->va) {
        void *va;
        u32 pitch;
        TRY(kapi->gfx2_lock(o->sid, 0, &va, &pitch));
        o->va = va;
    }
    u32 *dst = (u32 *)(o->va + slot*o->slot_bytes);
    if (o->used) {
        for (u32 k = 0; k < o->head.words; ++k) dst[k] = g3d_le32(o->code[k]);
        o->slot = slot;
        o->used = 0;
    }
    for (u32 j = first; j < o->nconst; ++j) {
        if (!same(name, o->consts[j].name)) continue;
        u32 w = o->consts[j].word;
        memcpy(o->code+w, v, 16);
        for (u32 k = w; k < w+4; ++k) dst[k] = g3d_le32(o->code[k]);
    }
    if (d->prog[0] != id) return 0;
    GFX2_3dProgram p = {.h={GFX2_EXT_3D_PROGRAM, offsetof(GFX2_3dProgram, code)},
                        .lang=1, .sid=id};
    return g3d_e_state(d, &p.h);
}

typedef struct g3d_asm_src Src;
typedef struct g3d_asm_insn Insn;
struct block { u32 at, line, rep; };
struct fp {
    u32 *code, capacity, words, last, inputs, outputs, control, regs, temp;
    G3D_AsmConst *table;
    u32 count, limit, depth;
    struct block stack[8];
};

static int scan(void *ctx, const Insn *i)
{
    struct fp *f = ctx;
    if (i->dst_kind == 1 && i->dst_index >= f->regs) f->regs = i->dst_index+1;
    for (u32 j = 0; j < i->nsrc; ++j)
        if (i->src[j].kind == 1 && i->src[j].index >= f->regs) f->regs = i->src[j].index+1;
    return 0;
}

// GFX3D_LIB §7.3。定数は同じ命令の中で共有する。
static int emit(struct fp *f, u32 op, const Insn *i, Src a, Src b, Src c, u32 scale)
{
    Src src[] = {a,b,c};
    if (f->words+4 > f->capacity) return OS32_ERR_NOSPC;
    f->last = f->words;
    u32 *w = f->code + f->words;
    f->words += 4;
    w[0] = (op << 24) | (i->sat << 31) | (i->mask << 9) | (i->cc_update << 8);
    if (!i->dst_kind) w[0] |= 1u << 30;
    else if (i->dst_kind == 1) w[0] |= i->dst_index << 1;
    else {
        f->outputs |= 1u << i->dst_index;
        w[0] |= i->dst_index ? 2 : 128;
        if (i->dst_index) f->control |= 14;
    }
    for (int j = 0; j < 3; ++j) {
        Src *s = &src[j];
        u32 n = s->index;
        w[j+1] = 0x1c801;
        if (!s->kind) continue;
        if (s->kind == 4) { w[0] |= n << 17; continue; }
        w[j+1] = (s->kind-1) | (s->swz << 9) | (s->neg << 17) | (s->abs << (j ? 18 : 29));
        if (s->kind == 1) w[j+1] |= n << 2;
        if (s->kind == 2) {
            w[0] |= n << 13;
            if (n && n < 12) f->inputs |= 1u << (n < 3 ? n-1 : n == 3 ? 4 : n+10);
        }
        if (s->kind == 3 && f->words == f->last+4) {
            if (f->words+4 > f->capacity) return OS32_ERR_NOSPC;
            if (s->symbol) {
                if (f->count == f->limit) return OS32_ERR_NOSPC;
                G3D_AsmConst *entry = &f->table[f->count++];
                memcpy(entry->name, s->symbol, 16);
                entry->word = f->words;
            }
            memcpy(w+4, s->imm, 16);
            f->words += 4;
        }
    }
    w[1] |= (i->cond << 18) | (i->cond_swz << 21);
    w[2] |= scale << 28;
    return 0;
}

static int branch(struct fp *f, const Insn *i)
{
    int rep = same(i->op,"REP");
    if (rep || same(i->op,"IF")) {
        if (f->depth == 8) return OS32_ERR_INVAL;
        if (f->words+4 > f->capacity) return OS32_ERR_NOSPC;
        f->stack[f->depth++] = (struct block){f->words,i->line,rep};
        f->last = f->words;
        u32 *w = f->code+f->words, n = i->src[0].index;
        w[0] = rep ? 0x44400000 : 0x42400000;
        w[1] = rep ? 0x1c9c0000 : 5 << 18;
        w[2] = 0x80000000 | (rep ? (n<<2)|(n<<10)|(n<<19) : 0);
        w[3] = 0;
        f->words += 4;
        return 0;
    }
    if (!f->depth) return OS32_ERR_INVAL;
    struct block *top = &f->stack[f->depth-1];
    u32 *w = f->code+top->at;
    if (top->rep != same(i->op,"ENDREP")) return OS32_ERR_INVAL;
    if (same(i->op,"ELSE")) {
        if (w[2] != 0x80000000) return OS32_ERR_INVAL;
        w[2] |= f->words;
    } else {
        if (!top->rep && w[2] == 0x80000000) w[2] |= f->words;
        w[3] = f->words;
        // 終わりの印を輪の中の命令に付けない。
        if (top->rep) f->last = f->words;
        --f->depth;
    }
    return 0;
}

static int assemble(void *ctx, const Insn *i)
{
    static const struct { char name[4]; unsigned char op, args; } ops[] = {
        {"MOV",1,1},{"MUL",2,2},{"ADD",3,2},{"MAD",4,3},{"DP3",5,2},{"DP4",6,2},
        {"DST",7,2},{"MIN",8,2},{"MAX",9,2},{"SLT",10,2},{"SGE",11,2},{"SLE",12,2},
        {"SGT",13,2},{"SNE",14,2},{"SEQ",15,2},{"FRC",16,1},{"FLR",17,1},
        {"DDX",21,1},{"DDY",22,1},{"TEX",23,2},{"TXP",24,2},{"RCP",26,1},
        {"EX2",28,1},{"LG2",29,1},{"TXL",47,2},{"TXB",49,2}
    };
    struct fp *f = ctx;
    Src a=i->src[0], b=i->src[1], c=i->src[2], none={0};
    if (!i->dst_kind) {
        int kil = same(i->op,"KIL");
        Insn test = {.cond=7, .cond_swz=0xe4, .mask=kil ? 15 : 1, .cc_update=1};
        if (same(i->op,"IF") || (kil && i->nsrc))
            TRY(emit(f,1,&test,a,none,none,0));
        if (!kil) return branch(f,i);
        f->control |= 128;
        Insn kill = *i;
        if (i->nsrc) kill.cond = 1;
        return emit(f,18,&kill,none,none,none,0);
    }
    for (u32 j=0; j<sizeof(ops)/sizeof(*ops); ++j) {
        if (!same(i->op,ops[j].name)) continue;
        if (i->nsrc != ops[j].args) return OS32_ERR_INVAL;
        if ((ops[j].op == 21 || ops[j].op == 22) && (i->mask & 12)) return OS32_ERR_INVAL; // DDX・DDY は x・y だけ
        return emit(f,ops[j].op,i,a,b,c,0);
    }
    if (f->regs >= 32) return OS32_ERR_INVAL;
    Insn tmp = {.dst_kind=1, .dst_index=f->regs, .mask=1, .cond=7, .cond_swz=0xe4};
    Src t = {.kind=1, .index=f->regs};
    f->temp = 1; /* 仮の r が要る */
    if (same(i->op,"LRP") && i->nsrc == 3) {
        tmp.mask = 15;
        t.swz = 0xe4;
        Src neg = a;
        neg.neg ^= 1;
        TRY(emit(f,4,&tmp,neg,c,c,0));
        return emit(f,4,i,a,b,t,0);
    }
    int norm = same(i->op,"NRM"), pow = same(i->op,"POW");
    if (pow && i->nsrc == 2) {
        a.swz = (a.swz & 3)*85;
        b.swz = (b.swz & 3)*85;
        TRY(emit(f,29,&tmp,a,none,none,0));
        TRY(emit(f,2,&tmp,t,b,none,0));
        return emit(f,28,i,t,none,none,0);
    }
    if ((!norm && !same(i->op,"RSQ")) || i->nsrc != 1) return OS32_ERR_INVAL;
    if (norm) TRY(emit(f,5,&tmp,a,a,none,0));
    Src x = norm ? t : a;
    x.swz = (x.swz & 3)*85;
    x.abs = 1;
    x.neg = 0;
    TRY(emit(f,29,&tmp,x,none,none,5));
    Src neg = t;
    neg.neg = 1;
    if (!norm) return emit(f,28,i,neg,none,none,0);
    TRY(emit(f,28,&tmp,neg,none,none,0));
    return emit(f,2,i,a,t,none,0);
}

int g3d_asm_fp(const char *text, GFX2_3dProgram *head, u32 *code, u32 max_words,
               G3D_AsmConst *consts, u32 *nconst)
{
    if (!nconst || (*nconst && !consts)) return OS32_ERR_INVAL;
    // r0 は o.color、r1.z は o.depth と同じ場所なので、仮の置き場は r2 から。
    struct fp f = {.regs=2, .code=code, .capacity=max_words < 16384 ? max_words : 16384,
                   .table=consts, .limit=*nconst};
    u32 line;
    int rc = g3d_asm_parse(text,0,scan,&f,&line);
    if (!rc) rc = g3d_asm_parse(text,0,assemble,&f,&line);
    *nconst = f.count;
    if (!rc && (f.depth || !f.words)) {
        line = f.depth ? f.stack[0].line : 1;
        rc = OS32_ERR_INVAL;
    }
    if (rc == OS32_ERR_INVAL) head->offset = line;
    if (rc) return rc;
    if (f.words+4 > f.capacity) return OS32_ERR_NOSPC;
    code[f.last] |= 1;
    code[f.words++] = 1;
    for (int j=0; j<3; ++j) code[f.words++] = 0;
    u32 regs = f.regs + f.temp;
    GFX2_3dProgram h = {.h={GFX2_EXT_3D_PROGRAM, offsetof(GFX2_3dProgram, code)},
        .lang=1, .words=f.words, .in_mask=f.inputs, .out_mask=f.outputs,
        .control=(regs << 24) | f.control};
    memcpy(head,&h,offsetof(GFX2_3dProgram, code));
    return 0;
}
