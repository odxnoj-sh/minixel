typedef unsigned int uint;
typedef unsigned short ushort;
typedef unsigned char uchar;
enum { READ =
	    1, WRITE, OPEN, CLOSE, FORK, EXEC, WAIT, EXIT, GETPID, PIPE, DUP, CHDIR, GETCWD, STAT,
	    MKDIR, UNLINK, LINK, READDIR, SLEEP, KILL, CHMOD, RMDIR, SBRK, ISATTY, NSYS };
enum { RD = 0, WR = 1, RW = 2, CREATE = 4, TRUNC = 8, APPEND = 16 };
enum { REG = 1, DIR, DEV, INFO, FIFO, NET };
struct stat {
	int type, mode, size, links, ino;
};
struct dirent {
	char name[32];
};
