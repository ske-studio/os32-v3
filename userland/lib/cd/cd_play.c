#include "cd_int.h"
#include "sndl.h"
#include <stdlib.h>

enum { SLOTS = 4, SECTORS = 13 };

typedef struct {
    unsigned track;
    unsigned long lba;
    unsigned int pcm[SECTORS * 588];
} Block;

static struct {
    CD *cd;
    Block *blocks;
    unsigned long voice, lba;
    unsigned head, queued, first, next, last;
    int repeat, paused;
} player;

static void select_track(unsigned index)
{
    player.next = index;
    player.lba = player.cd->toc.t[index].start;
}

static int submit(void)
{
    if (player.next > player.last) return 0;
    CD_Track *t = &player.cd->toc.t[player.next];
    Block *b = &player.blocks[(player.head + player.queued) % SLOTS];
    b->track = t->number;
    b->lba = player.lba;
    unsigned long left = t->start + t->length - player.lba;
    unsigned long n = left < SECTORS ? left : SECTORS;
    int rc = cd_read_raw(player.cd, b->lba, n, b->pcm);
    if (rc) return rc;
    unsigned long id;
    rc = sndl_voice_submit(player.voice, b->pcm, n * 2352, 0, &id);
    if (rc) return rc;
    player.queued++;
    player.lba += n;
    if (n == left) {
        unsigned i = player.next + 1;
        while (i <= player.last && player.cd->toc.t[i].kind != CD_AUDIO) i++;
        if (i == player.next + 1 && i <= player.last &&
            player.cd->toc.t[i].session == t->session)
            player.next = i;  /* 曲の間 (INDEX 00〜01) も続けて鳴らす */
        else if (i <= player.last) select_track(i);
        else if (player.repeat) select_track(player.first);
        else player.next = i;
    }
    return 0;
}

static int prime(unsigned index, unsigned long lba)
{
    player.next = index;
    player.lba = lba;
    int rc = submit();  /* 残りの枚は cdp_pump が足す */
    return rc || player.paused ? rc : sndl_voice_play(player.voice);
}

/* 通常の完了は投入順。reset 後は全枚を回収してから再利用する。 */
static void collect(void)
{
    unsigned long id, how;
    while (!sndl_voice_done(player.voice, &id, &how)) {
        player.head = (player.head + 1) % SLOTS;
        player.queued--;
    }
}

int cdp_start(CD *cd, unsigned first, unsigned last, unsigned long flags)
{
    if (player.cd) return OS32_ERR_BUSY;
    if (!cd || !first || last < first || last > 99 || (flags & ~CDP_REPEAT))
        return OS32_ERR_INVAL;
    unsigned begin = cd->toc.tracks, end = 0;
    for (unsigned i = 0; i < cd->toc.tracks; i++) {
        CD_Track *t = &cd->toc.t[i];
        if (t->kind != CD_AUDIO || t->number < first || t->number > last) continue;
        if (begin == cd->toc.tracks) begin = i;
        end = i;
    }
    if (begin == cd->toc.tracks) return OS32_ERR_INVAL;
    Block *blocks = malloc(SLOTS * sizeof(*blocks));
    if (!blocks) return OS32_ERR_IO;
    SND2_Fmt fmt = {44100, 16, 2, SND2_ENC_S16LE, 0};
    int rc = sndl_voice_new(&fmt, &player.voice);
    if (rc) {
        free(blocks);
        return rc;
    }
    player.cd = cd;
    player.blocks = blocks;
    player.first = begin;
    player.last = end;
    player.repeat = flags & CDP_REPEAT;
    player.paused = 0;
    player.head = player.queued = 0;
    rc = prime(begin, cd->toc.t[begin].start);
    if (rc) cdp_stop();
    return rc;
}

int cdp_pump(void)
{
    if (!player.cd) return OS32_ERR_INVAL;
    collect();
    if (player.queued < SLOTS && player.next <= player.last) return submit();
    return !player.queued;
}

int cdp_pause(int on)
{
    if (!player.cd) return OS32_ERR_INVAL;
    int rc = on ? sndl_voice_stop(player.voice) : sndl_voice_play(player.voice);
    if (!rc) player.paused = on;
    return rc;
}

static int seek_track(unsigned i, unsigned long lba)
{
    int rc = sndl_voice_reset(player.voice);
    if (rc) return rc;
    collect();
    return prime(i, lba);
}

int cdp_seek_to(unsigned long lba)
{
    if (!player.cd) return OS32_ERR_INVAL;
    for (unsigned i = player.first; i <= player.last; i++) {
        CD_Track *t = &player.cd->toc.t[i];
        if (t->kind == CD_AUDIO && lba >= t->start && lba < t->start + t->length)
            return seek_track(i, lba);
    }
    return OS32_ERR_INVAL;
}

int cdp_seek(unsigned track)
{
    if (!player.cd) return OS32_ERR_INVAL;
    for (unsigned i = player.first; i <= player.last; i++) {
        CD_Track *t = &player.cd->toc.t[i];
        if (t->number != track || t->kind != CD_AUDIO) continue;
        return seek_track(i, t->start);
    }
    return OS32_ERR_INVAL;
}

int cdp_pos(unsigned *track, unsigned long *lba)
{
    if (!player.cd || !player.queued || !track || !lba) return OS32_ERR_INVAL;
    *track = player.blocks[player.head].track;
    *lba = player.blocks[player.head].lba;
    return 0;
}

int cdp_volume(long vol_cb)
{
    if (!player.cd) return OS32_ERR_INVAL;
    return sndl_voice_set(player.voice, 44100, vol_cb, 0);
}

int cdp_stop(void)
{
    if (!player.cd) return OS32_ERR_INVAL;
    sndl_voice_reset(player.voice);
    collect();
    int rc = sndl_voice_delete(player.voice);
    free(player.blocks);
    player.blocks = NULL;
    player.cd = NULL;
    return rc;
}
