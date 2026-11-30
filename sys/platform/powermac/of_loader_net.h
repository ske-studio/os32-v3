#ifndef OS32_OF_LOADER_NET_H
#define OS32_OF_LOADER_NET_H

#define LOADER_FRAME_CAP 1536
#ifndef LOADER_DMA_TX
#define LOADER_DMA_TX 0
#endif

struct net_spec {
    unsigned server, client, gateway;
    char filename[256];
};
struct elf_stream;
const char *elf_feed(struct elf_stream *, const unsigned char *, unsigned);
const char *elf_finish(struct elf_stream *);
const char *net_spec_parse(const char *, struct net_spec *);
const char *tftp_receive(int nic, int output, const struct net_spec *,
                         struct elf_stream *, unsigned char *tx);
#endif
