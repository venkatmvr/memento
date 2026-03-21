// lwipopts.h — lwIP config for pico_cyw43_arch_lwip_threadsafe_background
// Based on pico-examples wifi lwipopts.h

#ifndef LWIPOPTS_H
#define LWIPOPTS_H

// No RTOS
#define NO_SYS                      1
#define LWIP_SOCKET                 0
#define LWIP_NETCONN                0

// Allow overriding in e.g. GCC command line
#define LWIP_NOASSERT               1

// TCP
#define LWIP_TCP                    1
#define LWIP_UDP                    1

// Memory
#define MEM_LIBC_MALLOC             0
#define MEM_ALIGNMENT               4
#define MEM_SIZE                    4000
#define MEMP_NUM_TCP_PCB            10
#define MEMP_NUM_TCP_PCB_LISTEN     5
#define MEMP_NUM_TCP_SEG            32
#define MEMP_NUM_ARP_QUEUE          10
#define PBUF_POOL_SIZE              24
#define LWIP_ARP                    1
#define LWIP_ETHERNET               1
#define LWIP_ICMP                   1
#define LWIP_RAW                    1

// TCP options
#define TCP_WND                     (8 * TCP_MSS)
#define TCP_MSS                     1460
#define TCP_SND_BUF                 (8 * TCP_MSS)
#define TCP_SND_QUEUELEN            ((4 * TCP_SND_BUF) / TCP_MSS)

// DHCP
#define LWIP_DHCP                   1

// IPv4 only
#define LWIP_IPV4                   1
#define LWIP_IPV6                   0

// DNS
#define LWIP_DNS                    1
#define DNS_TABLE_SIZE              4

// No stats
#define LWIP_STATS                  0
#define LWIP_STATS_DISPLAY          0

// Checksum — let hardware do it where possible
#define CHECKSUM_GEN_IP             1
#define CHECKSUM_GEN_UDP            1
#define CHECKSUM_GEN_TCP            1
#define CHECKSUM_CHECK_IP           1
#define CHECKSUM_CHECK_UDP          1
#define CHECKSUM_CHECK_TCP          1
#define LWIP_CHECKSUM_CTRL_PER_NETIF 0

#endif // LWIPOPTS_H
