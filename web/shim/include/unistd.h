#ifndef _UNISTD_H
#define _UNISTD_H
#define _SC_NPROCESSORS_ONLN 84
long sysconf(int name);
int usleep(unsigned usec);
int close(int fd);
int unlink(const char *path);
long read(int fd, void *buf, unsigned long n);
long write(int fd, const void *buf, unsigned long n);
#endif
