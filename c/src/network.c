#include "network.h"

#include <arpa/inet.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#include <string.h>

#include "util.h"

int network_local_ips(char ips[][64], int max_ips) {
    struct ifaddrs *ifaddr = NULL;
    int count = 0;

    if (getifaddrs(&ifaddr) != 0) {
        util_strlcpy(ips[0], "127.0.0.1", 64);
        return 1;
    }

    for (struct ifaddrs *ifa = ifaddr; ifa && count < max_ips; ifa = ifa->ifa_next) {
        if (!ifa->ifa_addr || ifa->ifa_addr->sa_family != AF_INET) {
            continue;
        }
        if (ifa->ifa_flags & IFF_LOOPBACK) {
            continue;
        }
        struct sockaddr_in *sa = (struct sockaddr_in *)ifa->ifa_addr;
        const char *ip = inet_ntoa(sa->sin_addr);
        if (ip) {
            util_strlcpy(ips[count], ip, 64);
            count++;
        }
    }

    freeifaddrs(ifaddr);
    if (count == 0) {
        util_strlcpy(ips[0], "127.0.0.1", 64);
        return 1;
    }
    return count;
}
