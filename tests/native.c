#include <stdlib.h>
#include <sys/statvfs.h>
#include <arpa/inet.h>
#include <unistd.h>
extern int probe(int);
int progress(unsigned n){return getenv("CANCEL")!=NULL;}
int __real_statvfs(const char *,struct statvfs *);
int __wrap_statvfs(const char *p,struct statvfs *s){
    int ret=__real_statvfs(p,s);
    if(!ret && getenv("FULL")) s->f_bavail=0;
    return ret;
}
int main(int argc,char **argv){
    struct sockaddr_in sa={.sin_family=AF_INET,.sin_addr.s_addr=htonl(INADDR_LOOPBACK),
                           .sin_port=htons(atoi(argv[1]))};
    int fd=socket(AF_INET,SOCK_STREAM,0);
    if(connect(fd,(void*)&sa,sizeof sa))return 20;
    int e=probe(fd);
    close(fd);
    return e;
}
