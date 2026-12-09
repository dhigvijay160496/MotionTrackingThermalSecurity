#pragma once
#include <stddef.h>
#define NET_AF_INET 2
#define NET_SOCK_STREAM 1
struct zsock_addrinfo {int ai_family,ai_socktype;void *ai_addr;};
struct net_sockaddr_in {unsigned int sin_addr;};
int zsock_getaddrinfo(const char *,const char *,const struct zsock_addrinfo *,struct zsock_addrinfo **);
void zsock_freeaddrinfo(struct zsock_addrinfo *);
const char *net_addr_ntop(int,const void *,char *,size_t);
