#include "abi.h"
extern char **env;
int sys(int, uint, uint, uint);
#define S(n,a,b,c) sys(n,(uint)(a),(uint)(b),(uint)(c))
#define open(p,f) S(OPEN,p,f,0)
#define close(f) S(CLOSE,f,0,0)
#define read(f,b,n) S(READ,f,b,n)
#define write(f,b,n) S(WRITE,f,b,n)
#define fork() S(FORK,0,0,0)
#define exec(p,a,e) S(EXEC,p,a,e)
#define wait(p,s) S(WAIT,p,s,0)
#define stat(p,s) S(STAT,p,s,0)
#define readdir(f,d) S(READDIR,f,d,1)
#define dup(f,d) S(DUP,f,d,0)
int len(const char *);
int eq(const char *, const char *);
int cmp(const char *, const char *);
int put(int, const char *);
int send(int, const void *, int);
void number(int, uint);
int integer(const char *);
int stream(int, int);
int show(const char *);
void exit(int) __attribute__((noreturn));
char *getenv(const char *);
int join(char *, int, const char *, const char *);
int run(char **, char **);
int main(int, char **);
void *sbrk(int);void *malloc(uint);void *calloc(uint,uint);void *realloc(void*,uint);void free(void*);
