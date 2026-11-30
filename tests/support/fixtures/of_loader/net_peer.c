/* Basis: PPC_FD_BOOT_STAGEC_DESIGN.md sections 2, 3 and 5.
 * Single-link fake server. Only a valid outgoing request advances delivery. */
enum net_case {
    DIRECT, GATEWAY, LOST_ARP, NO_ARP, LOST_RRQ, NO_RRQ, LOST_DATA,
    DUP_DATA, LOST_FINAL, SHORT_ROOT, ZERO_END, NO_ZERO, FOREIGN, NO_PROGRESS,
    LIMIT_MINUS, LIMIT, OVER_LIMIT, CLAIM_TWO, TRANSLATE_TWO, WRONG_TWO,
    FIRST_ERROR, DATA_ERROR, INVALID_ERROR, FINAL_ERROR, NAME_MAX, NAME_OVER,
    SPLIT, SHORT_TABLE, CHANGED_FINAL, ARP_REQUEST, RAW_ERROR, OVER_READ, SHORT_WRITE,
    DALLY_READ_ERROR, DALLY_OVER_READ, ERROR_SHORT_WRITE, REACK_SHORT_WRITE, DALLY_CALL_ERROR, FINAL_SHORT_WRITE, DALLY_ARP_SHORT_WRITE, NET_CASES
};
static enum net_case nc;
static int dally_read_boundary(void)
{
    return nc==DALLY_READ_ERROR || nc==DALLY_OVER_READ || nc==DALLY_CALL_ERROR;
}
static unsigned dally_age;
static unsigned polls, clock_ms, next_block, last_ack, ack_count, rrqs, arps, errors;
static unsigned retries, final_time, last_time, injected, eof, finished, nic_closed;
static unsigned char written[1088];
static unsigned feed_bytes, finish_count, arp_responses;
static unsigned dma_live, data_copies, active_net;
static unsigned char dma_buf[1536], mac[] = {2,1,2,3,4,5}, router[] = {2,6,7,8,9,10};
static char netpath[500], expected_name[260];
enum { SRC = 0xc0000201u, DST = 0xc0000202u, GW = 0xc00002feu, TID = 32001 };
static unsigned wire16(const unsigned char *p) { return p[0]*256+p[1]; }
static unsigned wire32(const unsigned char *p) { return (wire16(p)<<16)+wire16(p+2); }
static void w16(unsigned char *p, unsigned v) { p[0]=v>>8; p[1]=v; }
static void w32(unsigned char *p, unsigned v) { w16(p,v>>16); w16(p+2,v); }
static unsigned checksum(const unsigned char *p, unsigned n, unsigned seed)
{
    for (unsigned i=0; i<n; ++i) seed += (unsigned)p[i] << ((i%2) ? 0 : 8);
    while (seed>>16) seed=(seed&65535)+(seed>>16);
    return (~seed)&65535;
}
static unsigned arp_reply(unsigned char *p)
{
    kmemcpy(p,mac,6); kmemcpy(p+6,router,6);
    w16(p+12,0x806); w16(p+14,1); w16(p+16,0x800); p[18]=6; p[19]=4;
    w16(p+20,2); kmemcpy(p+22,router,6); w32(p+28,nc==GATEWAY ? GW : SRC);
    kmemcpy(p+32,mac,6); w32(p+38,DST);
    return 60;
}
static unsigned packet(unsigned char *p, unsigned block, unsigned tid, unsigned op)
{
    unsigned offset=(block-1)*512;
    unsigned n = offset < eof ? eof-offset : 0;
    if (n>512) n=512;
    if (op==5) n=4;
    kmemcpy(p,mac,6); kmemcpy(p+6,router,6); w16(p+12,0x800);
    unsigned char *ip=p+14, *udp=ip+20, *msg=udp+8;
    ip[0]=0x45; ip[8]=64; ip[9]=17; w16(ip+2,32+n);
    w32(ip+12,SRC); w32(ip+16,DST); w16(ip+10,checksum(ip,20,0));
    w16(udp,tid); w16(udp+2,49152); w16(udp+4,12+n);
    w16(msg,op); w16(msg+2,block);
    if (op==5) kmemcpy(msg+4,"bad",4);
    else if (offset < sizeof(file)) {
        unsigned copy=sizeof(file)-offset;
        kmemcpy(msg+4,file+offset,copy<n ? copy : n);
    }
    return n+46 < 60 ? 60 : n+46;
}

static int server_write(const unsigned char *p, unsigned n)
{
    wrong |= n<60 || memcmp(p+6,mac,6);
#if LOADER_DMA_TX
    wrong |= p!=dma_buf || !dma_live;
#endif
    if (nc==SHORT_WRITE) return n-1;
    if (wire16(p+12)==0x806 && wire16(p+20)==2) {
        wrong |= memcmp(p,router,6) || memcmp(p+32,router,6) || wire32(p+38)!=SRC;
        ++arp_responses;
        if (nc==DALLY_ARP_SHORT_WRITE) return n-1;
    } else if (wire16(p+12)==0x806) {
        unsigned hop=nc==GATEWAY ? GW : SRC;
        wrong |= wire16(p+20)!=1 || wire32(p+38)!=hop || wire32(p+28)!=DST ||
            memcmp(p,"\xff\xff\xff\xff\xff\xff",6) || memcmp(p+22,mac,6);
        wrong |= arps && clock_ms-last_time!=1000;
        if (nc==NO_ARP) clock_ms+=7;
        last_time=clock_ms; ++arps;
    } else {
        const unsigned char *ip=p+14, *udp=ip+20, *msg=udp+8;
        unsigned len=wire16(udp+4), op=wire16(msg);
        wrong |= memcmp(p,router,6) || wire16(p+12)!=0x800 || ip[0]!=0x45 ||
            wire32(ip+12)!=DST || wire32(ip+16)!=SRC || wire16(ip+2)!=20+len ||
            len<10 || len>n-34 || checksum(ip,20,0) || wire16(udp)!=49152 ||
            checksum(udp,len,17+len+((SRC>>16)+(SRC&65535)+(DST>>16)+(DST&65535)));
        if (wrong) return -1;
        if (op==1) {
            unsigned want=kstrlen(expected_name)+1;
            wrong |= wire16(udp+2)!=69 || len!=10+want+6 ||
                memcmp(msg+2,expected_name,want) || memcmp(msg+2+want,"octet",6);
            if (rrqs) wrong |= clock_ms-last_time!=1000;
            if (nc==NO_RRQ) clock_ms+=7;
            ++rrqs; last_time=clock_ms; next_block=1;
        } else if (op==5) {
            wrong |= wire16(udp+2)!=TID+1 || wire16(msg+2)!=5;
            ++errors;
            if (nc==ERROR_SHORT_WRITE) return n-1;
        } else {
            unsigned b=wire16(msg+2);
            unsigned expected=b*512u < eof ? b*512u : eof;
            wrong |= feed_bytes != expected;
            wrong |= op!=4 || wire16(udp+2)!=TID || len!=12 ||
                (b!=last_ack && b!=last_ack+1);
            if (nc==LOST_DATA && last_ack==1 && !retries)
                wrong |= b!=last_ack || clock_ms-last_time!=1000;
            if (b==last_ack) {
                ++retries;
                if (nc==REACK_SHORT_WRITE && retries==1) return n-1;
            }
            if (nc==FINAL_SHORT_WRITE && b==eof/512+1) return n-1;
            last_time=clock_ms;
            last_ack=b; ++ack_count; next_block=b+1;
            if (b==eof/512+1 && !finished) { finished=1; final_time=clock_ms; }
        }
    }
    return wrong ? -1 : (int)n;
}

static int server_read(unsigned char *p)
{
    if (++polls > 70000 || clock_ms > 12000) { wrong=1; return -1; }
    kmemset(p,0,600);
    if (nc==RAW_ERROR) return -1;
    if (nc==OVER_READ) return 1537;
    if (!rrqs) {
        if (nc==NO_ARP || (nc==LOST_ARP && arps==1)) {
            clock_ms += clock_ms==last_time ? 999 : 1;
            return -2;
        }
        return arp_reply(p);
    }
    if ((nc==ARP_REQUEST || (nc==DALLY_ARP_SHORT_WRITE && finished)) && !injected++) {
        unsigned n=arp_reply(p);
        w16(p+20,1);
        ++clock_ms;
        return n;
    }
    if (finished) {
        unsigned age=clock_ms-final_time;
        if (age>=5001) { clock_ms+=1000; return 0; }
        if (nc==REACK_SHORT_WRITE && age<2) {
            ++clock_ms;
            return packet(p,last_ack,TID,3);
        }
        if (nc==CHANGED_FINAL && !injected++) {
            unsigned n=packet(p,last_ack,TID,3);
            p[46]^=1;
            return n;
        }
        if (nc==DALLY_ARP_SHORT_WRITE || nc==LOST_FINAL || nc==FOREIGN || nc==FINAL_ERROR) {
            if (age==0 && nc!=LOST_FINAL) {
                ++clock_ms;
                return packet(p,last_ack,nc==FOREIGN ? TID+1 : TID,nc==FOREIGN ? 3 : 5);
            }
            clock_ms=final_time+(age<4999 ? 4999 : nc==FINAL_ERROR ? 5001 : 5000);
            return packet(p,last_ack,TID,3);
        }
        clock_ms=final_time+(dally_read_boundary() ? dally_age : 5000);
        if (nc==DALLY_READ_ERROR) return -1;
        if (nc==DALLY_OVER_READ) return 1537;
        return 0;
    }

    if (nc==LOST_DATA && next_block==2 && !retries) {
        clock_ms += clock_ms==last_time ? 999 : 1;
        return 0;
    }
    if (nc==NO_RRQ) {
        clock_ms += clock_ms==last_time ? 999 : 1;
        return 0;
    }
    if ((nc==LOST_RRQ && rrqs==1) ||
        (nc==NO_ZERO && next_block==eof/512+1)) { clock_ms+=1000; return 0; }
    if (nc==NO_PROGRESS && last_ack==1) {
        clock_ms+=250;
        return packet(p,clock_ms%500 ? 1 : 3,TID,3);
    }
    if (nc==DUP_DATA && next_block==2 && !injected++) return packet(p,1,TID,3);
    if (nc==FIRST_ERROR || (nc==DATA_ERROR && last_ack))
        return packet(p,next_block,TID,5);
    if (nc==INVALID_ERROR && ((next_block==1 && !injected) || (next_block==2 && injected==1))) {
        unsigned n=packet(p,next_block,TID,5);
        ++injected; p[49]=1;
        return n;
    }
    if (nc==ERROR_SHORT_WRITE && last_ack==1 && !injected++) return packet(p,next_block,TID+1,3);
    if (nc==FOREIGN && last_ack==1 && injected<8) {
        unsigned i=injected++;
        unsigned n=packet(p,next_block,i<2 ? TID+1 : TID,i==1 ? 5 : 3);
        if (i==2) p[0]^=2;
        if (i==3) { p[20]=0x20; w16(p+24,0); w16(p+24,checksum(p+14,20,0)); }
        if (i==4) w16(p+38,513);
        if (i==5) w16(p+40,1);
        if (i==6) { w32(p+30,GW); w16(p+24,0); w16(p+24,checksum(p+14,20,0)); }
        if (i==7) p[24]^=1;
        return n;
    }
    return packet(p,next_block,TID,3);
}

static void setup_net(void)
{
    polls=clock_ms=next_block=last_ack=ack_count=rrqs=arps=errors=0;
    retries=final_time=last_time=injected=finished=nic_closed=dma_live=data_copies=0;
    feed_bytes=finish_count=arp_responses=0;
    kmemset(written,0,sizeof(written));
    eof=length;
    if (nc==DIRECT) {
        unsigned char ph[32];
        kmemcpy(ph,file+52,32); kmemcpy(file+52,file+84,32); kmemcpy(file+84,ph,32);
    }
    if (nc==SPLIT || nc==SHORT_TABLE) {
        /* The PHDR table crosses block 1. Root precedes the PHDRs in the
         * retained prefix. Low LOAD and section table follow a gap. */
        unsigned ph[3][8];
        kmemcpy(ph,file+52,sizeof(ph));
        ph[1][1]=160;
        kmemcpy(file+160,file+2048,64);
        kmemcpy(file+500,ph+1,32); kmemcpy(file+532,ph,32);
        kmemcpy(file+564,ph+2,32);
        w32(file+28,500); w32(file+32,2120);
        w16(file+46,40); w16(file+48,1);
        eof=2160-(nc==SHORT_TABLE);
    }
    if (nc==SHORT_ROOT) eof=2111;
    if (nc==ZERO_END || nc==NO_ZERO) eof=2560;
    if (nc>=LIMIT_MINUS && nc<=OVER_LIMIT) eof=33553918+nc-LIMIT_MINUS;
    kstrcpy(netpath,"enet:192.0.2.1,");
    char *name=netpath+kstrlen(netpath);
    if (nc==NAME_MAX || nc==NAME_OVER) {
        unsigned parent=255-kstrlen("PPCKERN.ELF")+(nc==NAME_OVER);
        kmemset(name,'a',parent-1); name[parent-1]='/'; name[parent]=0;
        kstrcpy(expected_name,name);
    } else {
        kstrcpy(name,nc==GATEWAY ? "a\\b/c\\" : "");
        kstrcpy(expected_name,nc==GATEWAY ? "a/b/c/" : "");
    }
    kstrcat(expected_name,"PPCKERN.ELF");
    kstrcat(name,"LOADER.ELF,192.0.2.2,");
    kstrcat(name,nc==GATEWAY ? "192.0.2.254" : "0.0.0.0");
    bootpath=netpath;
}
