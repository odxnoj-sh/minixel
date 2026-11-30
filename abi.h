typedef unsigned int uint;
typedef unsigned short ushort;
typedef unsigned char uchar;
enum { READ =
	    1, WRITE, OPEN, CLOSE, FORK, EXEC, WAIT, EXIT, GETPID, PIPE, DUP, CHDIR, GETCWD, STAT,
	    MKDIR, UNLINK, LINK, READDIR, SLEEP, KILL, CHMOD, RMDIR, SBRK, ISATTY, READY, RENAME, JOBCTL, NSYS };
enum { RD = 0, WR = 1, RW = 2, CREATE = 4, TRUNC = 8, APPEND = 16, EXCL = 32 };
enum { KEY_UP=128,KEY_DOWN,KEY_LEFT,KEY_RIGHT,KEY_HOME,KEY_END,KEY_PGUP,KEY_PGDN,KEY_DEL,KEY_INS, KEY_WM_NEW,KEY_WM_CLOSE,KEY_WM_MIN,KEY_WM_MAX,KEY_WM_NEXT,KEY_WM_PREV,KEY_WM_UP,KEY_WM_DOWN,KEY_WM_LEFT,KEY_WM_RIGHT,KEY_WM_SETTINGS, KEY_WM_RESIZE_UP, KEY_WM_RESIZE_DOWN, KEY_WM_RESIZE_LEFT, KEY_WM_RESIZE_RIGHT, KEY_WM_FLOAT };
enum { REG = 1, DIR, DEV, INFO, FIFO };
struct stat {
	int type, mode, size, links, ino;
};
struct dirent {
	char name[32];
};
/* Low three bits: physical buttons; high bit: Super at packet time. */
#define MOUSE_SUPER 8
struct mouse_event { int dx,dy,buttons; };

/* /dev/fb mode request: write this structure before writing full frames. */
struct fbmode { uint width,height; };

/* Damage rectangles reference a complete, tightly packed 8-bit user frame. */
#define FB_DAMAGE_MAX 8
struct fbrect { uint x,y,w,h; };
struct fbupdate { uint pixels,count; struct fbrect rect[FB_DAMAGE_MAX]; };

/* Extended mode request, preserving the original fbmode request ABI. */
#define FB_BANKED 1u
struct fbconfig { uint width,height,flags; };

/* VGA DAC entries, supplied as RGB888; hardware quantizes to RGB666. */
#define FB_PALETTE_MAGIC 0x50414c31u
struct fbpalette { uint magic; uchar rgb[256][3]; };

/* Minimal foreground-session control, not POSIX signals or job control. */
enum { JOB_REGISTER, JOB_BEGIN, JOB_END, JOB_INTERRUPT, JOB_CLOSE };
