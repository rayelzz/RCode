/* 只在短命的预览进程内启动。转发到 DNS 本次返回的公网地址，不让页面访问本机服务。
 * 用系统组件和 Chromium 都认识的 SOCKS5；不读系统浏览器的代理、Cookie 或登录态。 */
#include "os/html_preview.h"
#include "base/util.h"
#include <arpa/inet.h>
#include <netdb.h>
#include <poll.h>
#include <pthread.h>
#include <fcntl.h>
#include <signal.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <unistd.h>
#include <sys/time.h>

static bool public_v4(uint32_t v) {
    unsigned a=v>>24,b=(v>>16)&255,c=(v>>8)&255;
    if (!a || a==10 || a==127 || a>=224 || (a==100 && b>=64 && b<128) ||
        (a==169 && b==254) || (a==172 && b>=16 && b<32) || (a==192 && b==168)) return false;
    return !(a==192 && ((!b && (!c || c==2)) || (b==88 && c==99))) &&
           !(a==198 && (b==18 || b==19 || (b==51 && c==100))) && !(a==203 && !b && c==113);
}
static bool external(const struct sockaddr *a) {
    if (a->sa_family==AF_INET) return public_v4(ntohl(((const struct sockaddr_in *)a)->sin_addr.s_addr));
    if (a->sa_family!=AF_INET6) return false;
    const unsigned char *v=((const struct sockaddr_in6 *)a)->sin6_addr.s6_addr;
    return (v[0]&0xe0)==0x20 && !(v[0]==0x20 && (v[1]==2 || (v[1]==1 && (!v[2] || (v[2]==13 && v[3]==184)))));
}
static bool transfer(int fd,void *bytes,size_t n,bool send_it) {
    char *p=bytes;
    while (n) {
        ssize_t count=send_it ? send(fd,p,n,0) : recv(fd,p,n,0);
        if (count<=0) return false;
        n-=(size_t)count;p+=count;
    }
    return true;
}
static int dial(int fd) {
    unsigned char b[260];
    if (!transfer(fd,b,2,false) || b[0]!=5 || !b[1]) return -1;
    int len=b[1];
    if (!transfer(fd,b,len,false) || !memchr(b,0,len) || !transfer(fd,(char[]){5,0},2,true)) return -1;
    if (!transfer(fd,b,4,false) || b[0]!=5 || b[1]!=1 || b[2]) return -1;
    char host[256],port[8];
    if (b[3]==3) {
        if (!transfer(fd,b,1,false) || !*b || !transfer(fd,host,*b,false) || memchr(host,0,*b)) return -1;
        host[*b]=0;
    } else {
        int type=b[3]==1?AF_INET:b[3]==4?AF_INET6:0;
        if (!type || !transfer(fd,b,type==AF_INET?4:16,false) || !inet_ntop(type,b,host,sizeof host)) return -1;
    }
    if (!transfer(fd,b,2,false)) return -1;
    yc_snprintf(port,sizeof port,"%u",256u*b[0]+b[1]);
    struct addrinfo hints={.ai_socktype=SOCK_STREAM,.ai_flags=AI_NUMERICSERV},*addresses=NULL;
    if (getaddrinfo(host,port,&hints,&addresses)) return -1;
    int peer=-1;
    for (const struct addrinfo *a=addresses;a;a=a->ai_next) {
        if (!external(a->ai_addr)) continue;
        peer=socket(a->ai_family,SOCK_STREAM,0);
        if (peer<0) continue;
        if (!connect(peer,a->ai_addr,a->ai_addrlen)) break;
        close(peer);peer=-1;
    }
    freeaddrinfo(addresses);
    return peer;
}
static void *forward(void *arg) {
    int fd=(int)(intptr_t)arg,peer=dial(fd);
    unsigned char response[10]={5,peer<0?2:0,0,1};
    if (transfer(fd,response,sizeof response,true) && peer>=0) {
        struct pollfd p[2]={{fd,POLLIN,0},{peer,POLLIN,0}};
        char buf[16384];
        while (poll(p,2,5000)>0) {
            int i=(p[0].revents&POLLIN)?0:1;
            ssize_t n=recv(p[i].fd,buf,sizeof buf,0);
            if (n<=0 || !transfer(p[1-i].fd,buf,(size_t)n,true)) break;
        }
    }
    if (peer>=0) close(peer);
    close(fd);
    return NULL;
}
static void *handle(void *arg) {
    int listener=(int)(intptr_t)arg;
    for (int i=0;i<96;i++) {
        int fd=accept(listener,NULL,NULL);
        if (fd<0) break;
        struct timeval timeout={5,0};
        setsockopt(fd,SOL_SOCKET,SO_RCVTIMEO,&timeout,sizeof timeout);
        pthread_t thread;
        if (!pthread_create(&thread,NULL,forward,(void *)(intptr_t)fd)) pthread_detach(thread);
        else close(fd);
    }
    close(listener);
    return NULL;
}
int yc_html_proxy(void) {
    signal(SIGPIPE,SIG_IGN);
    int fd=socket(AF_INET,SOCK_STREAM,0);
    if (fd<0) return 0;
    fcntl(fd,F_SETFD,FD_CLOEXEC);
    struct sockaddr_in addr={.sin_family=AF_INET,.sin_addr.s_addr=htonl(INADDR_LOOPBACK)};
    socklen_t n=sizeof addr;
    pthread_t thread;
    if (bind(fd,(struct sockaddr *)&addr,n) || getsockname(fd,(struct sockaddr *)&addr,&n) || listen(fd,16) ||
        pthread_create(&thread,NULL,handle,(void *)(intptr_t)fd)) {
        close(fd);
        return 0;
    }
    pthread_detach(thread);
    return ntohs(addr.sin_port);
}
