CC     = gcc
CFLAGS = -O2 -static -Wall

vernet: vernet.c
	$(CC) $(CFLAGS) -o $@ vernet.c

# must run as root on x86_64 Alpine Linux (see distro/build.sh)
iso:
	sh distro/build.sh

clean:
	rm -f vernet vermilion-os.iso
