// only redirect the feed so arp and other traffic on the same queue still reach the stack
#include <linux/bpf.h>
#include <linux/if_ether.h>
#include <linux/in.h>
#include <linux/ip.h>
#include <linux/udp.h>
#include <bpf/bpf_endian.h>
#include <bpf/bpf_helpers.h>

struct filter_cfg {
    // both fields are in network order and a zero ip matches any destination
    __u32 dst_ip;
    __u16 dst_port;
    __u16 pad;
};

struct {
    __uint(type, BPF_MAP_TYPE_ARRAY);
    __uint(max_entries, 1);
    __type(key, __u32);
    __type(value, struct filter_cfg);
} cfg_map SEC(".maps");

struct {
    __uint(type, BPF_MAP_TYPE_XSKMAP);
    __uint(max_entries, 64);
    __type(key, __u32);
    __type(value, __u32);
} xsks_map SEC(".maps");

struct vlan_hdr {
    __be16 tci;
    __be16 encapsulated_proto;
};

SEC("xdp")
int xdp_udp_filter(struct xdp_md *ctx)
{
    void *data = (void *)(long)ctx->data;
    void *end = (void *)(long)ctx->data_end;

    struct ethhdr *eth = data;
    if ((void *)(eth + 1) > end)
        return XDP_PASS;
    __be16 proto = eth->h_proto;
    void *l3 = eth + 1;
    if (proto == bpf_htons(ETH_P_8021Q) || proto == bpf_htons(ETH_P_8021AD)) {
        struct vlan_hdr *vlan = l3;
        if ((void *)(vlan + 1) > end)
            return XDP_PASS;
        proto = vlan->encapsulated_proto;
        l3 = vlan + 1;
    }
    if (proto != bpf_htons(ETH_P_IP))
        return XDP_PASS;

    struct iphdr *ip = l3;
    if ((void *)(ip + 1) > end)
        return XDP_PASS;
    if (ip->ihl < 5 || ip->protocol != IPPROTO_UDP)
        return XDP_PASS;
    // pass fragments to the stack since only the first one carries the udp header
    if (ip->frag_off & bpf_htons(0x3FFF))
        return XDP_PASS;

    struct udphdr *udp = (void *)ip + ip->ihl * 4;
    if ((void *)(udp + 1) > end)
        return XDP_PASS;

    __u32 key = 0;
    struct filter_cfg *cfg = bpf_map_lookup_elem(&cfg_map, &key);
    if (!cfg || udp->dest != cfg->dst_port)
        return XDP_PASS;
    if (cfg->dst_ip && ip->daddr != cfg->dst_ip)
        return XDP_PASS;

    // let the stack take the packet if this queue has no socket
    return bpf_redirect_map(&xsks_map, ctx->rx_queue_index, XDP_PASS);
}
