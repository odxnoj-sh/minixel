#!/usr/bin/env python3
"""Host test of actual kernel fsop and snapshot code; no device or guest claims."""
from pathlib import Path
import tempfile,subprocess
ROOT=Path(__file__).resolve().parent.parent
SRC=r'''
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#define memset k_memset
#define memcpy k_memcpy
#define memcmp k_memcmp
#include "kernel/k.h"
#undef memset
#undef memcpy
#undef memcmp
void *k_memset(void*d,int c,uint n){return memset(d,c,n);}
void *k_memcpy(void*d,const void*s,uint n){return memcpy(d,s,n);}
int k_memcmp(const void*a,const void*b,uint n){return memcmp(a,b,n);}
#define memset k_memset
#define memcpy k_memcpy
#define memcmp k_memcmp
#include "kernel/fs.c"
struct proc procs[NP],*cur=procs;uint ticks;int serial_available,graphics;
static int live,allow=-1;
uint *page(void){if(!allow)return 0;if(allow>0)allow--;void*p=calloc(1,8192);assert(p);live++;return p;}
void release(void*p){assert(p&&live>0);free(p);live--;}
int eq(const char*a,const char*b){return !strcmp(a,b);}int len(const char*s){return strlen(s);}
void copy(char*d,const char*s,int n){snprintf(d,n,"%s",s);}
void num(struct buf*b,uint v){char t[16];snprintf(t,sizeof(t),"%u",v);for(int i=0;t[i]&&b->n<b->cap;i++)b->p[b->n++]=t[i];}
void wakeio(void){}void ttysignal_session(int a,int b,int c){}void ttysignal(int a,int b){}void pipesignal(void){}
int retry(void){return -99;}int displayopen(void){abort();}void displayclose(void){abort();}
int displaywrite(char*a,uint n){abort();}int mouseread(void*a,uint n){abort();}
int netopen(int a){abort();}void netclose(int a){abort();}int netio(int a,int b,int c,char*d,uint e,int*f){abort();}
int info(int a,int b,char*c,int d){abort();}int control(const char*a,int b){abort();}int commit(void){abort();}
int input(int d){return -1;}int inputready(int d){return 0;}void console(int a,int b){abort();}void vgaconsole(int a){abort();}
static char paths[3][PATH],buf[PAGE];static struct mxat request;static struct mxstatx st;
#define U(p) ((uint)(uintptr_t)(p))
int valid(uint a,uint n,int wr){return (a>=U(paths)&&a<=U(paths)+sizeof(paths)&&n<=U(paths)+sizeof(paths)-a)||(a>=U(buf)&&a<=U(buf)+sizeof(buf)&&n<=U(buf)+sizeof(buf)-a)||(a==U(&request)&&n<=sizeof(request))||(a==U(&st)&&n<=sizeof(st));}
int ustr(uint a,char*d,int cap){for(int i=0;i<cap;i++){if(!valid(a+i,1,0))return -1;d[i]=*(char*)(uintptr_t)(a+i);if(!d[i])return 0;}return -1;}
static uchar disk[65536];static uint pos,end;static int saving;
int storageio(void*p,uint n){if(n>sizeof(disk)-pos||(!saving&&n>end-pos))return -1;if(saving){memcpy(disk+pos,p,n);pos+=n;end=pos;}else{memcpy(p,disk+pos,n);pos+=n;}return 0;}
int storagefinished(void){return pos==end;}
static void setup(void){nodes[1]=(struct inode){.type=DIR,.mode=0755,.links=1};cur->cwd=1;cur->pid=2;for(int i=0;i<NF;i++)cur->fd[i]=-1;}
static int op(int op,const char*a,const char*b,uint c){copy(paths[0],a,PATH);if(b)copy(paths[1],b,PATH);return fsop(op,U(paths[0]),b?U(paths[1]):0,c);}
static int at(int op,int fd,const char*a,int fd2,const char*b,uint c,uint flags){copy(paths[0],a,PATH);if(b)copy(paths[1],b,PATH);request=(struct mxat){op,fd,fd2,U(paths[0]),b?U(paths[1]):U(&st),c,flags};return fsop(ATOP,U(&request),0,0);}
static void cleanhome(int h){for(int e=0;e<ND;e++)if(names[e].ino&&names[e].dir==h){int ino=names[e].ino;if(nodes[ino].type==DIR)cleanhome(ino);detach(e);}}
int main(void){
 setup();int home=create(1,"home",DIR,0755,0,0),d=create(home,"dir",DIR,0755,0,0),f=create(d,"file",REG,0644,0,0);create(1,"dev",DIR,0777,0,0);create(1,"kern",DIR,0555,0,0);procroot=create(1,"proc",DIR,0555,0,0);
 assert(!op(SYMLINK,"/home/abs","/home/dir/file",0)&&lookup("/home/abs")==f);
 assert(!op(SYMLINK,"/home/relative","dir/file",0)&&lookup("/home/relative")==f);
 assert(!op(SYMLINK,"/home/alias","dir",0)&&lookup("/home/alias/file")==f);
 assert(!op(SYMLINK,"/home/dir/up","../relative",0)&&lookup("/home/dir/up")==f);
 int link=walkat(home,"relative",2,0);assert(nodes[link].type==LNK&&nodes[link].size==8);
 copy(paths[0],"/home/relative",PATH);assert(fsop(LSTATX,U(paths[0]),U(&st),0)==0&&st.st.type==LNK);assert(fsop(STATX,U(paths[0]),U(&st),0)==0&&st.st.ino==f);
 memset(buf,0x55,sizeof(buf));assert(fsop(READLINK,U(paths[0]),U(buf),3)==3&&!memcmp(buf,"dir",3)&&buf[3]==0x55);
 assert(!op(SYMLINK,"/home/loop1","loop2",0)&&!op(SYMLINK,"/home/loop2","loop1",0)&&lookup("/home/loop1")<0);
 assert(!op(SYMLINK,"/home/dangling","dir/new",0));copy(paths[0],"/home/dangling",PATH);assert(fsop(OPENMODE,U(paths[0]),CREATE|EXCL|RW,0600)<0);int fd=fsop(OPENMODE,U(paths[0]),CREATE|RW,0600);assert(fd>=0&&lookup("/home/dir/new")>0);shut(cur,fd);
 assert(op(SYMLINK,"/dev/bad","/home/dir/file",0)<0);assert(!op(SYMLINK,"/home/devlink","/dev",0));copy(paths[0],"/home/devlink/forbidden",PATH);assert(fsop(OPENMODE,U(paths[0]),CREATE|RW,0600)<0&&lookup("/dev/forbidden")<0);
 assert(!op(LINK,"/home/relative","/home/hard",0)&&walkat(home,"hard",2,0)==link&&nodes[link].links==2);assert(!op(UNLINK,"/home/relative",0,0)&&lookup("/home/hard")==f&&lookup("/home/relative")<0);
 assert(!op(RENAME,"/home/hard","/home/moved",0)&&walkat(home,"moved",2,0)==link);
 int dfd=opened(d,RD),hfd=opened(home,RD);assert(dfd>=0&&hfd>=0);
 assert(at(STATX,dfd,"file",0,0,0,0)==0&&st.st.ino==f&&cur->cwd==1);
 assert(at(STATX,-42,"/home/dir/file",0,0,0,0)==0&&st.st.ino==f);
 assert(at(STATX,-42,"file",0,0,0,0)==-9);
 assert(at(STATX,hfd,"moved",0,0,0,MX_AT_NOFOLLOW)==0&&st.st.type==LNK);
 assert(at(LINK,hfd,"moved",dfd,"followed",0,MX_AT_FOLLOW)==0&&walkat(d,"followed",2,0)==f);
 assert(at(RENAME,dfd,"followed",hfd,"copied",0,0)==0&&lookup("/home/copied")==f);
 assert(at(SYMLINK,hfd,"second",0,"dir/file",0,0)==0&&lookup("/home/second")==f);
 copy(paths[0],"moved",PATH);request=(struct mxat){OPENMODE,hfd,0,U(paths[0]),RD,0,MX_AT_NOFOLLOW};assert(fsop(ATOP,U(&request),0,0)==-40);
 request.op=READ;assert(fsop(ATOP,U(&request),0,0)==-22);
 copy(paths[0],"file",PATH);request=(struct mxat){OPENMODE,dfd,0,U(paths[0]),RD,0,MX_AT_DIRECTORY};assert(fsop(ATOP,U(&request),0,0)==-20);
 request=(struct mxat){OPENMODE,dfd,0,U(paths[0]),CREATE|EXCL|RW,0600,0};assert(fsop(ATOP,U(&request),0,0)==-17);
 request=(struct mxat){STATX,dfd,0,U(paths[0]),U(&st),0,0};assert(!fsop(ATOP,U(&request),0,0));
 copy(paths[0],"absent",PATH);assert(fsop(ATOP,U(&request),0,0)==-2);
 copy(paths[0],"/home/loop1",PATH);assert(fsop(ATOP,U(&request),0,0)==-40);
 copy(paths[0],"file",PATH);request=(struct mxat){ACCESSX,dfd,0,U(paths[0]),2,0,0};cur->ruid=77;assert(fsop(ATOP,U(&request),0,0)==-13);request.flags=MX_AT_EACCESS;assert(!fsop(ATOP,U(&request),0,0));cur->ruid=0;
 copy(paths[0],".",PATH);request=(struct mxat){CHDIR,dfd,0,U(paths[0]),0,0,0};nodes[1].refs++;assert(!fsop(ATOP,U(&request),0,0)&&cur->cwd==d);copy(paths[0],"/",PATH);assert(!fsop(CHDIR,U(paths[0]),0,0)&&cur->cwd==1);
 puts("ABI73 errno, O_DIRECTORY, AT_EACCESS and fchdir PASS");
 shut(cur,dfd);shut(cur,hfd);
 int oldlive=live;allow=0;assert(op(SYMLINK,"/home/oom","dir/file",0)==-12&&lookup("/home/oom")<0&&live==oldlive);allow=-1;
 puts("VFS: absolute/relative links, loop bound, dangling create, nofollow/exclusive, link/rename/unlink, protected namespaces, dirfd and OOM PASS");
 saving=1;pos=end=0;assert(snapshot(1)==0&&end>0);cleanhome(home);assert(!live);saving=0;pos=0;assert(snapshot(0)==0);
 assert(lookup("/home/moved")==lookup("/home/dir/file")&&walkat(home,"moved",2,0)>0&&lookup("/home/loop1")<0);assert(lookup("/home/dangling")==lookup("/home/dir/new"));
 cleanhome(home);assert(!live);pos=0;end--;assert(snapshot(0)<0&&!live);assert(entry(home,"dir")<0);
 puts("Snapshot: symbolic links, dangling/loop paths, round trip and truncated-input rollback PASS");
}
'''
if __name__=='__main__':
 with tempfile.TemporaryDirectory() as t:
  p=Path(t)/'vfs.c';p.write_text(SRC.replace('#include "kernel/fs.c"',(ROOT/"kernel/fs.c").read_text().split("\n",1)[1]));exe=Path(t)/'vfs'
  subprocess.run(['cc','-O2','-no-pie','-fno-builtin','-ffunction-sections','-fdata-sections','-Wno-int-to-pointer-cast','-I',str(ROOT),str(p),'-Wl,--gc-sections','-o',str(exe)],check=True)
  subprocess.run([str(exe)],check=True)
