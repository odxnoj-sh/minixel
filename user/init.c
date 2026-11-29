#include "u.h"
int main(int ac, char **av)
{
	(void)ac;
	(void)av;
	char *args[] = { "/bin/sh", 0 }, *environment[] =
	    { "PATH=/bin", "USER=root", "SHELL=/bin/sh", "HOME=/home", 0 };
	for (;;) {
		int p = fork();
		if (!p) {
			exec(args[0], args, environment);
			exit(127);
		}
		if (p < 0) {
			S(SLEEP, 100, 0, 0);
			continue;
		}
		int s = 0, child;
		while ((child = wait(-1, &s)) >= 0 && child != p);
		if (child < 0 || s == 127)
			S(SLEEP, 100, 0, 0);
	}
}
