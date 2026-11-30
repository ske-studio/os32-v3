/* Raw OF Ethernet. NetBSD macppc ofwboot/netif_of.c uses the opened NIC
 * instance for frame I/O. The loader owns its clock and TFTP state. */
#include "of_loader_net.h"
#include "ofw.h"
#include "kstring.h"

/* One transfer per boot uses a fixed TID; RFC 1350 section 4 recommends random selection. */
enum { CLIENT_PORT = 49152, RETRY_MS = 1000, DALLY_MS = 5000, RETRIES = 5 };
enum phase { ARP, FIRST, DATA, DALLY };
struct transfer {
    int nic, output;
    const struct net_spec *spec;
    unsigned char *tx, mac[6], peer[6], final[512];
    unsigned hop, tid, block, final_len, deadline, retries;
    enum phase state;
};
static unsigned char rx[LOADER_FRAME_CAP];

static unsigned get16(const unsigned char *p) { return (unsigned)p[0] << 8 | p[1]; }
static unsigned get32(const unsigned char *p) { return get16(p) << 16 | get16(p+2); }
static void put16(unsigned char *p, unsigned v) { p[0] = v >> 8; p[1] = v; }
static void put32(unsigned char *p, unsigned v) { put16(p, v >> 16); put16(p+2, v); }

static int ipv4(const char **str, unsigned *ip, int gateway)
{
    const char *s = *str;
    unsigned value = 0;
    for (unsigned i = 0; i < 4; ++i) {
        unsigned octet = 0, digits = 0;
        while (*s >= '0' && *s <= '9') {
            if (++digits > 3) return 0;
            octet = octet * 10 + *s++ - '0';
        }
        if (!digits || octet > 255 || (i < 3 && *s++ != '.')) return 0;
        value = value << 8 | octet;
    }
    *str = s;
    *ip = value;
    return (gateway && !value) || ((value >> 24) && (value >> 24) < 224);
}

const char *net_spec_parse(const char *args, struct net_spec *spec)
{
    if (!ipv4(&args, &spec->server, 0) || *args++ != ',') return "bootpath server";
    const char *start = args, *parent = args;
    while (*args && *args != ',') {
        if ((unsigned char)*args < 32 || *args == 127) return "bootpath filename";
        if (*args == '/' || *args == '\\') parent = args + 1;
        ++args;
    }
    unsigned n = parent - start;
    if (args == parent || *args++ != ',' || n > sizeof(spec->filename) - sizeof("PPCKERN.ELF"))
        return "bootpath filename";
    for (unsigned i = 0; i < n; ++i) spec->filename[i] = start[i] == '\\' ? '/' : start[i];
    kstrcpy(spec->filename+n, "PPCKERN.ELF");
    if (!ipv4(&args, &spec->client, 0) || *args++ != ',') return "bootpath client";
    if (!ipv4(&args, &spec->gateway, 1) || *args) return "bootpath gateway";
    return 0;
}

static unsigned sum_bytes(const unsigned char *p, unsigned n, unsigned sum)
{
    while (n >= 2) { sum += get16(p); p += 2; n -= 2; }
    if (n) sum += (unsigned)*p << 8;
    while (sum >> 16) sum = (sum & 65535) + (sum >> 16);
    return sum;
}

static const char *send_frame(struct transfer *t, unsigned n)
{
    if (n < 60) { kmemset(t->tx+n, 0, 60-n); n = 60; }
    int written = ofw_write(t->nic, t->tx, n);
    return written == (int)n || t->state == DALLY ? 0 : "NIC write";
}

static const char *arp_send(struct transfer *t, const unsigned char *dest, unsigned target)
{
    unsigned char *p = t->tx;
    if (dest) kmemcpy(p, dest, 6); else kmemset(p, 255, 6);
    kmemcpy(p+6, t->mac, 6);
    put16(p+12, 0x806); put16(p+14, 1); put16(p+16, 0x800);
    p[18] = 6; p[19] = 4; put16(p+20, dest ? 2 : 1);
    kmemcpy(p+22, t->mac, 6); put32(p+28, t->spec->client);
    if (dest) kmemcpy(p+32, dest, 6); else kmemset(p+32, 0, 6);
    put32(p+38, target);
    return send_frame(t, 42);
}

static const char *send_tftp(struct transfer *t, unsigned opcode, unsigned port)
{
    unsigned char *p = t->tx, *ip = p+14, *udp = ip+20, *msg = udp+8;
    unsigned n = 4;
    put16(msg, opcode);
    if (opcode == 1) {
        unsigned name = kstrlen(t->spec->filename);
        n = 2 + name + 1 + sizeof("octet");
        if (n+28 > 1500 || n+42 > LOADER_FRAME_CAP) return "RRQ too long";
        kmemcpy(msg+2, t->spec->filename, name+1);
        kmemcpy(msg+3+name, "octet", sizeof("octet"));
    } else if (opcode == 5) {
        put16(msg+2, 5);
        kmemcpy(msg+4, "unknown TID", sizeof("unknown TID"));
        n += sizeof("unknown TID");
    } else put16(msg+2, t->block);
    kmemcpy(p, t->peer, 6); kmemcpy(p+6, t->mac, 6); put16(p+12, 0x800);
    kmemset(ip, 0, 20); ip[0] = 0x45; ip[8] = 64; ip[9] = 17;
    put16(ip+2, n+28); put32(ip+12, t->spec->client); put32(ip+16, t->spec->server);
    put16(ip+10, ~sum_bytes(ip, 20, 0));
    put16(udp, CLIENT_PORT); put16(udp+2, port); put16(udp+4, n+8); put16(udp+6, 0);
    unsigned sum = sum_bytes(udp, n+8, sum_bytes(ip+12, 8, 17+n+8));
    put16(udp+6, sum == 65535 ? 65535 : ~sum);
    return send_frame(t, n+42);
}

static const char *repeat(struct transfer *t)
{
    if (t->state == ARP) return arp_send(t, 0, t->hop);
    return t->state == FIRST ? send_tftp(t, 1, 69) : send_tftp(t, 4, t->tid);
}

static const char *wait_after_send(struct transfer *t, const char *err)
{
    if (err) return err;
    cell sent[1];
    if (ofw_call("milliseconds",0,1,sent)) return "OF clock";
    t->deadline = sent[0] + (t->state == DALLY ? DALLY_MS : RETRY_MS);
    return 0;
}

static int station(const unsigned char *p)
{
    static const unsigned char zero[6];
    return !(p[0] & 1) && memcmp(p, zero, 6);
}

static const char *process(struct transfer *t, struct elf_stream *stream, unsigned n)
{
    if (n < 14) return 0;
    if (get16(rx+12) == 0x806) {
        static const unsigned char broadcast[] = {255,255,255,255,255,255};
        if (n < 42 || get32(rx+14) != 0x00010800 || get16(rx+18) != 0x0604 ||
            get32(rx+38) != t->spec->client || !station(rx+6) || memcmp(rx+6,rx+22,6)) return 0;
        if (get16(rx+20) == 1 && (!memcmp(rx,t->mac,6) || !memcmp(rx,broadcast,6)))
            return arp_send(t, rx+22, get32(rx+28));
        if (t->state != ARP || get16(rx+20) != 2 || get32(rx+28) != t->hop ||
            memcmp(rx,t->mac,6) || memcmp(rx+32,t->mac,6)) return 0;
        kmemcpy(t->peer, rx+6, 6);
        t->state = FIRST;
        t->retries = 0;
        return wait_after_send(t, repeat(t));
    }
    unsigned char *ip = rx+14;
    if (t->state == ARP || get16(rx+12) != 0x800 || memcmp(rx,t->mac,6) ||
        n < 34 || ip[0] >> 4 != 4 || ip[9] != 17 || (get16(ip+6) & 0x3fff) ||
        get32(ip+12) != t->spec->server || get32(ip+16) != t->spec->client) return 0;
    unsigned ihl = (ip[0] & 15)*4, total = get16(ip+2);
    if (ihl < 20 || total > n-14 || total < ihl+12 || sum_bytes(ip,ihl,0) != 65535) return 0;
    unsigned char *udp = ip+ihl, *msg = udp+8;
    unsigned len = total-ihl, port = get16(udp);
    if (!port || get16(udp+2) != CLIENT_PORT || get16(udp+4) != len ||
        (get16(udp+6) && sum_bytes(udp,len,sum_bytes(ip+12,8,17+len)) != 65535)) return 0;
    unsigned op = get16(msg), block = get16(msg+2), bytes = len-12;
    if (op == 5 && t->state != DALLY && (!t->tid || t->tid == port) &&
        bytes && !msg[3+bytes]) {
        if (t->output >= 0) ofw_write(t->output,msg+4,bytes > 80 ? 80 : bytes-1);
        return "TFTP ERROR";
    }
    if (op != 3 || bytes > 512) return 0;
    if (t->tid && port != t->tid) {
        (void)send_tftp(t,5,port);
        return 0;
    }
    if (t->state == DALLY) {
        if (block == t->block && bytes == t->final_len && !memcmp(t->final,msg+4,bytes))
            return send_tftp(t,4,port);
        return 0;
    }
    if (t->state == DATA && block == t->block) return send_tftp(t,4,port);
    if (block != t->block+1) return 0;
    if (block == 65535 && bytes == 512) return "file too long";
    const char *err = elf_feed(stream,msg+4,bytes);
    if (!err && bytes < 512) err = elf_finish(stream);
    if (err) return err;
    t->block = block; t->tid = port; t->retries = 0;
    err = send_tftp(t,4,port);
    if (err) return err;
    t->state = bytes == 512 ? DATA : DALLY;
    if (t->state == DALLY) { t->final_len = bytes; kmemcpy(t->final,msg+4,bytes); }
    return wait_after_send(t, 0);
}

static void show_mac(int out, const char *key, const unsigned char *mac, int n)
{
    if (out < 0) return;
    ofw_write(out,key,kstrlen(key));
    if (n != 6) { ofw_write(out,n < 0 ? " missing\r\n" : " invalid\r\n",10); return; }
    const char *hex = "0123456789abcdef";
    char line[20];
    for (unsigned i = 0; i < 6; ++i) {
        line[3*i] = i ? ':' : ' ';
        line[3*i+1] = hex[mac[i] >> 4]; line[3*i+2] = hex[mac[i] & 15];
    }
    line[18] = '\r'; line[19] = '\n';
    ofw_write(out,line,sizeof(line));
}

const char *tftp_receive(int nic, int output, const struct net_spec *spec,
                         struct elf_stream *stream, unsigned char *tx)
{
    static struct transfer t;
    kmemset(&t,0,sizeof(t));
    t.nic = nic; t.output = output; t.spec = spec; t.tx = tx;
    t.hop = spec->gateway ? spec->gateway : spec->server;
    cell pkg[2] = {nic};
    if (ofw_call("instance-to-package",1,1,pkg) || !pkg[1] || pkg[1] == (cell)-1)
        return "NIC package";
    unsigned char local[7], fallback[7];
    int ln = ofw_getprop(pkg[1],"local-mac-address",local,sizeof(local));
    int fn = ofw_getprop(pkg[1],"mac-address",fallback,sizeof(fallback));
    show_mac(output,"local-mac-address",local,ln);
    show_mac(output,"mac-address",fallback,fn);
    if ((ln < 0 ? fn : ln) != 6) return "invalid MAC length";
    kmemcpy(t.mac,ln < 0 ? fallback : local,6);
    if (!station(t.mac)) return "invalid MAC";
    cell ms[1];
    const char *err = wait_after_send(&t, repeat(&t));
    while (!err) {
        cell rd[4] = {nic,(cell)rx,sizeof(rx)};
        int read_status = ofw_call("read",3,1,rd);
        if (ofw_call("milliseconds",0,1,ms)) { err = "OF clock"; break; }
        int expired = (int)(ms[0]-t.deadline) >= 0;
        if (expired && t.state == DALLY) return 0;
        if (read_status) { err = "NIC read"; break; }
        if (rd[3] != (cell)-2 && rd[3] > sizeof(rx)) { err = "NIC read length"; break; }
        if (expired) {
            if (t.retries++ == RETRIES) { err = "network timeout"; break; }
            err = wait_after_send(&t, repeat(&t));
            if (err) break;
        }
        if (rd[3] == (cell)-2) continue;
        err = process(&t,stream,rd[3]);
    }
    if (output >= 0) {
        static const char *const phases[] = {"ARP","FIRST","DATA","DALLY"};
        char number[6];
        unsigned i = sizeof(number), v = t.block;
        do { number[--i] = '0'+v%10; v /= 10; } while (v);
        ofw_write(output,phases[t.state],kstrlen(phases[t.state]));
        ofw_write(output," ",1); ofw_write(output,number+i,sizeof(number)-i);
        ofw_write(output,"\r\n",2);
    }
    return err;
}
