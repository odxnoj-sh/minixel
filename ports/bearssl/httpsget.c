#include <bearssl.h>
#include <arpa/inet.h>
#include <netdb.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <unistd.h>

static br_ssl_client_context client;
static br_x509_minimal_context verifier;
static br_x509_decoder_context decoder;
static br_x509_trust_anchor anchor;
static unsigned char iobuf[BR_SSL_BUFSIZE_BIDI], dn[1024];
static int dn_error;

static void append_dn(void *ctx,const void *data,size_t n)
{
    (void)ctx;
    if(n>sizeof(dn)-anchor.dn.len){dn_error=1;return;}
    memcpy(dn+anchor.dn.len,data,n);anchor.dn.len+=n;
}
static int trust(const char *path)
{
    int fd=open(path,O_RDONLY),n;
    unsigned char buf[512];
    if(fd<0)return -1;
    br_x509_decoder_init(&decoder,append_dn,0);
    while((n=read(fd,buf,sizeof(buf)))>0)br_x509_decoder_push(&decoder,buf,n);
    close(fd);
    br_x509_pkey *key=br_x509_decoder_get_pkey(&decoder);
    if(n<0||!key||!br_x509_decoder_isCA(&decoder)||dn_error||!anchor.dn.len)return -1;
    anchor.flags=BR_X509_TA_CA;anchor.dn.data=dn;anchor.pkey=*key;return 0;
}
static int rd(void *ctx,unsigned char *buf,size_t n)
{
    int r=read(*(int*)ctx,buf,n);return r>0?r:-1;
}
static int wr(void *ctx,const unsigned char *buf,size_t n)
{
    int r=write(*(int*)ctx,buf,n);return r>0?r:-1;
}
static int request(br_sslio_context *io,const char *host,const char *path)
{
    const char *parts[]={"GET ",path," HTTP/1.0\r\nHost: ",host,"\r\nConnection: close\r\n\r\n"};
    for(int i=0;i<5;i++)if(br_sslio_write_all(io,parts[i],strlen(parts[i])))return -1;
    return br_sslio_flush(io);
}
static int response(br_sslio_context *io)
{
    static char header[8192];
    int n=0;
    do {
        if(n==sizeof(header)-1||br_sslio_read_all(io,header+n,1)||!header[n])return -1;
        n++;
    }while(n<4||memcmp(header+n-4,"\r\n\r\n",4));
    if(strncmp(header,"HTTP/1.",7)||header[8]!=' '||strncmp(header+9,"200 ",4))return -1;
    int left=-1;
    char *line=strstr(header,"\r\n")+2;
    while(*line!='\r'){
        char *end=strstr(line,"\r\n");
        if(!end)return -1;
        *end=0;
        if(!strncasecmp(line,"Transfer-Encoding:",18))return -1;
        if(!strncasecmp(line,"Content-Length:",15)){
            char *p=line+15;while(*p==' '||*p=='\t')p++;
            if(left>=0||!*p)return -1;
            left=0;while(*p){int d=*p++-'0';if(d<0||d>9||left>(2147483647-d)/10)return -1;left=10*left+d;}
        }
        line=end+2;
    }
    char buf[1024];
    while(left){
        int want=left>0&&left<1024?left:1024;
        int r=br_sslio_read(io,buf,want);
        if(r<=0)return left<0&&!br_ssl_engine_last_error(&client.eng)?0:-1;
        for(int off=0;off<r;){int w=write(1,buf+off,r-off);if(w<=0)return -1;off+=w;}
        if(left>0)left-=r;
    }
    return 0;
}
int main(int argc,char **argv)
{
    const char *cafile="/etc/ca.der",*address=0;
    int i=1;
    while(i+2<argc){
        if(!strcmp(argv[i],"-C"))cafile=argv[i+1];
        else if(!strcmp(argv[i],"-a"))address=argv[i+1];
        else break;
        i+=2;
    }
    if(i+1!=argc||strncmp(argv[i],"https://",8)){
        fprintf(stderr,"usage: httpsget [-C ca.der] [-a IPv4] https://name[:port]/path\n");return 2;
    }
    const char *url=argv[i]+8,*path=strchr(url,'/');
    size_t n=path?(size_t)(path-url):strlen(url);
    char host[256],authority[256];
    if(!n||n>=sizeof(host))return 2;
    for(const char *p=url;*p;p++)if((unsigned char)*p<33||(unsigned char)*p>126)return 2;
    memcpy(host,url,n);host[n]=0;strcpy(authority,host);
    char *port=strchr(host,':');if(port)*port++=0;else port="443";
    for(const char *p=port;*p;p++)if(*p<'0'||*p>'9')return 2;
    if(!*port||!*host)return 2;
    int letters=0;
    for(const char *p=host;*p;p++){
        if((*p>='a'&&*p<='z')||(*p>='A'&&*p<='Z'))letters++;
        else if(!(*p>='0'&&*p<='9')&&*p!='.'&&*p!='-')return 2;
    }
    if(!letters)return 2;
    struct in_addr ip;
    if(address&&inet_pton(AF_INET,address,&ip)!=1)return 2;
    unsigned char seed[32];
    time_t now=time(0);
    if(now<0||getentropy(seed,sizeof(seed))||trust(cafile)){
        fprintf(stderr,"httpsget: clock, secure entropy or CA unavailable\n");return 1;
    }
    br_ssl_client_init_full(&client,&verifier,&anchor,1);
    br_ssl_engine_set_versions(&client.eng,BR_TLS12,BR_TLS12);
    static const uint16_t suites[]={BR_TLS_ECDHE_RSA_WITH_AES_128_GCM_SHA256,BR_TLS_ECDHE_ECDSA_WITH_AES_128_GCM_SHA256};
    br_ssl_engine_set_suites(&client.eng,suites,2);
    br_x509_minimal_set_time(&verifier,719528+(uint32_t)(now/86400),(uint32_t)(now%86400));
    br_ssl_engine_inject_entropy(&client.eng,seed,sizeof(seed));
    memset(seed,0,sizeof(seed));
    br_ssl_engine_set_buffer(&client.eng,iobuf,sizeof(iobuf),1);
    if(!br_ssl_client_reset(&client,host,0))return 1;
    struct addrinfo hints={0},*res=0;
    hints.ai_socktype=SOCK_STREAM;
    if(getaddrinfo(address?address:host,port,&hints,&res))return 1;
    int fd=socket(AF_INET,SOCK_STREAM,0);
    int r=fd<0?-1:connect(fd,res->ai_addr,res->ai_addrlen);
    freeaddrinfo(res);
    if(!r){
        br_sslio_context io;
        br_sslio_init(&io,&client.eng,rd,&fd,wr,&fd);
        r=request(&io,authority,path?path:"/");
        if(!r)r=response(&io);
    }
    if(fd>=0)close(fd);
    if(r)fprintf(stderr,"httpsget: connection or response failed (TLS %d)\n",br_ssl_engine_last_error(&client.eng));
    return r?1:0;
}
