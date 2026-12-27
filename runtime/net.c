/* WSOCK32.  The structures the game uses match the host's except where converted here. */
#include "runtime.h"
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
typedef int socklen_t; static int nerr(void) { int e = WSAGetLastError(); return e; }
#else
#include <sys/socket.h>
#include <sys/ioctl.h>
#include <sys/select.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <arpa/inet.h>
#include <netdb.h>
#include <unistd.h>
#include <errno.h>
#define closesocket close
#define ioctlsocket ioctl
static int nerr(void) { switch (errno) { case EINPROGRESS: case EAGAIN: return 10035; case EALREADY: return 10037; case ENOTCONN: return 10057; case ECONNRESET: case EPIPE: return 10054; case ECONNREFUSED: return 10061; case EADDRINUSE: return 10048;
    case EISCONN: return 10056; case ETIMEDOUT: return 10060; case EBADF: case ENOTSOCK: return 10038; case EINTR: return 10004; case EINVAL: return 10022; case EMSGSIZE: return 10040; case EADDRNOTAVAIL: return 10049; case ECONNABORTED: return 10053; case 0: return 0; default: return 10050; } }
#endif
static _Thread_local int last; static u32 R(s64 r) { last = r < 0 ? nerr() : 0; return (u32)r; }
static struct sockaddr_in to_host(u8 *m, u32 p) { struct sockaddr_in s; memset(&s, 0, sizeof s); s.sin_family = AF_INET; memcpy(&s.sin_port, m + p + 2, 2); memcpy(&s.sin_addr, m + p + 4, 4); return s; }
static void to_guest(u8 *m, u32 p, u32 lp, const struct sockaddr_in *s) { if (!p) return; memset(m + p, 0, 16); W16(m, p, 2); memcpy(m + p + 2, &s->sin_port, 2); memcpy(m + p + 4, &s->sin_addr, 4); if (lp) W32(m, lp, 16); }
API(accept) { U struct sockaddr_in s; socklen_t l = sizeof s; lock_leave(); s64 r = accept((int)a[0], (void *)&s, &l); int e = r < 0 ? nerr() : 0; lock_enter(); last = e; if (r >= 0) to_guest(m, a[1], a[2], &s); return (u32)r; }
API(bind) { U struct sockaddr_in s = to_host(m, a[1]); return R(bind((int)a[0], (void *)&s, sizeof s)); }
API(closesocket) { U return R(closesocket((int)a[0])); }
API(connect) { U struct sockaddr_in s = to_host(m, a[1]); lock_leave(); s64 r = connect((int)a[0], (void *)&s, sizeof s); int e = r < 0 ? nerr() : 0; lock_enter(); last = e; return (u32)r; }
API(getpeername) { U struct sockaddr_in s; socklen_t l = sizeof s; u32 r = R(getpeername((int)a[0], (void *)&s, &l)); if (!r) to_guest(m, a[1], a[2], &s); return r; }
API(getsockname) { U struct sockaddr_in s; socklen_t l = sizeof s; u32 r = R(getsockname((int)a[0], (void *)&s, &l)); if (!r) to_guest(m, a[1], a[2], &s); return r; }
static int opt(u32 lv, u32 o, int *L, int *O) { *L = lv == 0xffff ? SOL_SOCKET : (int)lv; *O = -1; if (lv == 6) *O = o == 1 ? TCP_NODELAY : -1; else if (lv == 0xffff) switch (o) { case 4: *O = SO_REUSEADDR; break; case 8: *O = SO_KEEPALIVE; break; case 0x20: *O = SO_BROADCAST; break; case 0x1001: *O = SO_SNDBUF; break; case 0x1002: *O = SO_RCVBUF; break; case 0x1007: *O = SO_ERROR; break; case 0x1008: *O = SO_TYPE; break; } return *O >= 0; }
API(getsockopt) { U int L, O, v = 0; socklen_t l = 4; if (!opt(a[1], a[2], &L, &O)) { last = 10042; return -1u; } u32 r = R(getsockopt((int)a[0], L, O, (void *)&v, &l)); W32(m, a[3], (u32)v); return r; }
API(setsockopt) { U int L, O, v = a[4] >= 4 ? (int)L32(m, a[3]) : L8(m, a[3]); if (!opt(a[1], a[2], &L, &O)) return 0; return R(setsockopt((int)a[0], L, O, (void *)&v, 4)); }
API(htonl) { U return __builtin_bswap32(a[0]); }
API(htons) { U return __builtin_bswap16((u16)a[0]); }
API(inet_addr) { U return inet_addr(STR(a[0])); }
API(inet_ntoa) { U static u32 b; if (!b) b = heap_alloc(32, 1); const u8 *p = (const u8 *)&a[0]; sprintf(STR(b), "%u.%u.%u.%u", p[0], p[1], p[2], p[3]); return b; }
API(ioctlsocket) { U
#ifdef _WIN32
    u_long v = L32(m, a[2]); u32 r = R(ioctlsocket(a[0], (long)a[1], &v));
#else
    int v = (int)L32(m, a[2]); u32 r = R(ioctl((int)a[0], a[1] == 0x8004667eu ? FIONBIO : FIONREAD, &v));
#endif
    W32(m, a[2], (u32)v); return r; }
API(listen) { U return R(listen((int)a[0], (int)a[1])); }
API(recv) { U lock_leave(); s64 r = recv((int)a[0], (void *)(m + a[1]), a[2], (int)a[3]); int e = r < 0 ? nerr() : 0; lock_enter(); last = e; return (u32)r; }
API(recvfrom) { U struct sockaddr_in s; socklen_t l = sizeof s; lock_leave(); s64 r = recvfrom((int)a[0], (void *)(m + a[1]), a[2], (int)a[3], (void *)&s, &l); int e = r < 0 ? nerr() : 0; lock_enter(); last = e; if (r >= 0) to_guest(m, a[4], a[5], &s); return (u32)r; }
API(send) { U return R(send((int)a[0], (void *)(m + a[1]), a[2], (int)a[3])); }
API(sendto) { U struct sockaddr_in s = to_host(m, a[4]); return R(sendto((int)a[0], (void *)(m + a[1]), a[2], (int)a[3], (void *)&s, sizeof s)); }
API(shutdown) { U return R(shutdown((int)a[0], (int)a[1])); }
API(socket) { U u32 r = R((s64)(int)socket(AF_INET, (int)a[1], (int)a[2]));
#ifdef SO_NOSIGPIPE
    int on = 1; if ((s32)r >= 0) setsockopt((int)r, SOL_SOCKET, SO_NOSIGPIPE, &on, 4);
#endif
    return r; }
API(select) { U fd_set s[3]; int top = 0; for (int k = 0; k < 3; k++) { FD_ZERO(&s[k]); u32 p = a[k+1]; if (p) for (u32 j = 0; j < L32(m, p) && j < 64; j++) { u32 f = L32(m, p + 4 + 4*j);
#ifndef _WIN32
        if (f >= FD_SETSIZE) continue;
#endif
        FD_SET(f, &s[k]); if ((int)f > top) top = (int)f; } }
    struct timeval t = {0}; if (a[4]) { t.tv_sec = (int)L32(m, a[4]); t.tv_usec = (int)L32(m, a[4]+4); } lock_leave(); int r = select(top + 1, &s[0], &s[1], &s[2], a[4] ? &t : 0), e = r < 0 ? nerr() : 0; lock_enter(); last = e;
    for (int k = 0; k < 3; k++) if (a[k+1]) { u32 p = a[k+1], n = L32(m, p), o = 0; for (u32 j = 0; j < n && j < 64; j++) { u32 f = L32(m, p + 4 + 4*j); if (r > 0 && FD_ISSET(f, &s[k])) W32(m, p + 4 + 4*o++, f); } W32(m, p, o); }
    return (u32)r; }
API(fdisset) { U for (u32 j = 0; j < L32(m, a[1]); j++) if (L32(m, a[1] + 4 + 4*j) == a[0]) return 1; return 0; }
static u32 hostent(u8 *m, const char *name, const void *addr, u32 n) { static u32 h; if (!h) h = heap_alloc(512, 1); memset(m + h, 0, 512); W32(m, h, h + 256); snprintf(STR(h + 256), 250, "%s", name); W32(m, h+4, h + 32); W16(m, h+8, 2); W16(m, h+10, 4); W32(m, h+12, h + 40);
    if (n > 16) n = 16; for (u32 k = 0; k < n; k++) { W32(m, h + 40 + 4*k, h + 120 + 4*k); memcpy(m + h + 120 + 4*k, (const u8 *)addr + 4*k, 4); } return h; }
static u32 lookup(u8 *m, const char *name) { char nm[256]; snprintf(nm, sizeof nm, "%s", name); struct addrinfo hi, *r = 0; memset(&hi, 0, sizeof hi); hi.ai_family = AF_INET; hi.ai_socktype = SOCK_STREAM; lock_leave(); int e = getaddrinfo(nm, 0, &hi, &r); lock_enter(); if (e || !r) { last = 11001; return 0; }
    u32 ad[16], n = 0; for (struct addrinfo *q = r; q && n < 16; q = q->ai_next) memcpy(&ad[n++], &((struct sockaddr_in *)q->ai_addr)->sin_addr, 4); freeaddrinfo(r); return hostent(m, nm, ad, n); }
API(gethostbyname) { U return lookup(m, STR(a[0])); }
API(gethostname) { U snprintf(STR(a[0]), a[1], "localhost"); return 0; }
API(WSAStartup) { U
#ifdef _WIN32
    WSADATA d; WSAStartup(0x101, &d);
#endif
    memset(m + a[1], 0, 400); W16(m, a[1], 0x101); W16(m, a[1]+2, 0x202); W16(m, a[1] + 390, 512); W16(m, a[1] + 392, 8192); return 0; }
API(WSAGetLastError) { U return (u32)last; }
API(WSASetLastError) { U last = (int)a[0]; return 0; }
const api net_apis[] = { {"#1",3,api_accept},{"#2",3,api_bind},{"#3",1,api_closesocket},{"#4",3,api_connect},{"#5",3,api_getpeername},{"#6",3,api_getsockname},{"#7",5,api_getsockopt},{"#8",1,api_htonl},{"#9",1,api_htons},{"#10",1,api_inet_addr},{"#11",1,api_inet_ntoa},
    {"#12",3,api_ioctlsocket},{"#13",2,api_listen},{"#14",1,api_htonl},{"#15",1,api_htons},{"#16",4,api_recv},{"#17",6,api_recvfrom},{"#18",5,api_select},{"#19",4,api_send},{"#20",6,api_sendto},{"#21",5,api_setsockopt},{"#22",2,api_shutdown},{"#23",3,api_socket},
    {"#52",1,api_gethostbyname},{"#57",2,api_gethostname},{"#111",0,api_WSAGetLastError},{"#112",1,api_WSASetLastError},{"#115",2,api_WSAStartup},{"#116",0,api_ok},{"#151",2,api_fdisset},{0} };
