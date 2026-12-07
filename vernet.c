/* vernet.c - the "wifi" and "net" commands */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <signal.h>
#include <termios.h>
#include <sys/stat.h>
#include <sys/wait.h>
#define RST "\x1b[0m"
#define BLD "\x1b[1m"
#define RED "\x1b[31m"
#define GRN "\x1b[32m"
#define YLW "\x1b[33m"
#define CYN "\x1b[92m"
#include <dirent.h>

#define NET_CTRL "/run/wpa_supplicant"
#define NET_CONF "/etc/wpa_supplicant/wpa_supplicant.conf"

/* run a program directly (no shell), optionally capturing stdout */
static int net_run(char *const argv[], char *out, size_t outsz) {
    int p[2] = {-1,-1};
    if (out && pipe(p)) return -1;
    void (*old)(int) = signal(SIGCHLD, SIG_DFL);
    pid_t pid = fork();
    if (pid == 0) {
        int nul = open("/dev/null", O_RDWR);
        dup2(out ? p[1] : nul, 1); dup2(nul, 2);
        if (out) { close(p[0]); close(p[1]); }
        execvp(argv[0], argv); _exit(127);
    }
    if (out) {
        close(p[1]);
        size_t n = 0; ssize_t r;
        while (n < outsz-1 && (r = read(p[0], out+n, outsz-1-n)) > 0) n += r;
        out[n] = 0; close(p[0]);
    }
    int st = -1;
    if (pid > 0) waitpid(pid, &st, 0);
    signal(SIGCHLD, old);
    return (pid > 0 && WIFEXITED(st)) ? WEXITSTATUS(st) : -1;
}

static int net_has(const char *ifn, const char *what) {
    char p[300]; snprintf(p, sizeof(p), "/sys/class/net/%s/%s", ifn, what);
    return access(p, F_OK) == 0;
}

static int net_carrier(const char *ifn) {
    char p[300], c = '0'; snprintf(p, sizeof(p), "/sys/class/net/%s/carrier", ifn);
    int fd = open(p, O_RDONLY);
    if (fd >= 0) { if (read(fd, &c, 1) != 1) c = '0'; close(fd); }
    return c == '1';
}

/* first interface of the wanted kind; for wired, prefer one with a link */
static int net_find(int wifi, char *out, size_t sz) {
    DIR *d = opendir("/sys/class/net");
    if (!d) return -1;
    struct dirent *e; int found = 0;
    while ((e = readdir(d))) {
        if (e->d_name[0]=='.' || !net_has(e->d_name, "device")) continue;
        if (net_has(e->d_name, "phy80211") != wifi) continue;
        if (!wifi) {
            char *up[] = {"ip","link","set",e->d_name,"up",NULL};
            net_run(up, NULL, 0);
            for (int i=0; i<20 && !net_carrier(e->d_name); i++) usleep(100000);
        }
        if (!found || (wifi ? strcmp(e->d_name, out) < 0 : net_carrier(e->d_name))) { snprintf(out, sz, "%s", e->d_name); found = 1; }
    }
    closedir(d);
    return found ? 0 : -1;
}

static int net_dhcp(const char *ifn) {
    char pidf[64]; snprintf(pidf, sizeof(pidf), "/run/udhcpc.%s.pid", ifn);
    FILE *f = fopen(pidf, "r");
    if (f) { int pid = 0; if (fscanf(f, "%d", &pid) == 1 && pid > 1) kill(pid, SIGTERM); fclose(f); }
    /* stays in the background afterwards to renew the lease */
    char *a[] = {"udhcpc","-i",(char*)ifn,"-n","-t","5","-T","2","-p",pidf,NULL};
    return net_run(a, NULL, 0);
}

static int net_online(void) {
    FILE *f = fopen("/proc/net/route", "r");
    if (!f) return 0;
    char line[256], ifn[32]; unsigned long dst; int ok = 0;
    while (fgets(line, sizeof(line), f))
        if (sscanf(line, "%31s %lx", ifn, &dst) == 2 && dst == 0) ok = 1;
    fclose(f);
    return ok;
}

/* make sure we have a route: already up, else cable / USB tether, else Wi-Fi */
static int net_ensure(void) {
    if (net_online()) return 0;
    char ifn[32];
    if (net_find(0, ifn, sizeof(ifn)) == 0 && net_carrier(ifn) && net_dhcp(ifn) == 0) return 0;
    if (net_find(1, ifn, sizeof(ifn)) == 0 && net_dhcp(ifn) == 0) return 0;
    return -1;
}

static int wpa(const char *ifn, const char *cmd, char *out, size_t sz) {
    char *a[] = {"wpa_cli","-p",NET_CTRL,"-i",(char*)ifn,(char*)cmd,NULL};
    return net_run(a, out, sz);
}

static int wifi_start(const char *ifn) {
    char out[256];
    char *up[] = {"ip","link","set",(char*)ifn,"up",NULL};
    net_run(up, NULL, 0);
    if (wpa(ifn, "ping", out, sizeof(out)) == 0 && strstr(out, "PONG")) return 0;
    mkdir("/etc/wpa_supplicant", 0700);
    if (access(NET_CONF, F_OK)) {
        int fd = open(NET_CONF, O_WRONLY|O_CREAT, 0600);
        if (fd < 0) return -1;
        dprintf(fd, "ctrl_interface=%s\nupdate_config=1\n", NET_CTRL);
        close(fd);
    }
    char *a[] = {"wpa_supplicant","-B","-i",(char*)ifn,"-c",NET_CONF,NULL};
    if (net_run(a, NULL, 0)) return -1;
    sleep(1);
    return 0;
}

typedef struct { char ssid[128]; int sig, secure, sae, psk; } Ap;

static int wifi_scan(const char *ifn, Ap *ap, int max) {
    static char out[32768];
    wpa(ifn, "scan", out, sizeof(out));
    /* slow adapters need a while: wait until results show up */
    for (int i=0; i<8; i++) {
        sleep(2);
        if (wpa(ifn, "scan_results", out, sizeof(out))) return -1;
        char *nl = strchr(out, '\n');
        if (i && nl && nl[1]) break;
        if (i == 3) { char t[64]; wpa(ifn, "scan", t, sizeof(t)); }
    }
    int n = 0;
    char *save, *line = strtok_r(out, "\n", &save);
    while ((line = strtok_r(NULL, "\n", &save)) && n < max) {
        char *f[5] = {line,0,0,0,0};
        for (int i=1; i<5 && f[i-1]; i++)
            if ((f[i] = strchr(f[i-1], '\t'))) *f[i]++ = 0;
        if (!f[4] || !*f[4]) continue;
        int dup = 0;
        for (int i=0; i<n; i++) if (!strcmp(ap[i].ssid, f[4])) dup = 1;
        if (dup) continue;
        snprintf(ap[n].ssid, sizeof(ap[n].ssid), "%s", f[4]);
        ap[n].sig = atoi(f[2]);
        ap[n].sae = strstr(f[3], "SAE") != NULL;
        ap[n].psk = strstr(f[3], "PSK") != NULL;
        ap[n].secure = ap[n].sae || ap[n].psk || strstr(f[3], "WEP") || strstr(f[3], "EAP");
        n++;
    }
    return n;
}

/* wpa_cli prints non-ASCII SSIDs with escapes; turn them back into bytes */
static size_t ssid_decode(const char *s, unsigned char *out) {
    size_t n = 0;
    while (*s) {
        unsigned v;
        if (s[0]=='\\' && s[1]=='x' && sscanf(s+2, "%2x", &v)==1 && s[3]) { out[n++]=v; s+=4; }
        else if (s[0]=='\\' && s[1]) { out[n++]=s[1]; s+=2; }
        else out[n++] = *s++;
    }
    return n;
}

static int wifi_save(const Ap *ap, const char *pass) {
    unsigned char raw[128]; size_t len = ssid_decode(ap->ssid, raw);
    /* one saved network at a time; the SSID is written as hex so no quoting issues */
    int fd = open(NET_CONF, O_WRONLY|O_CREAT|O_TRUNC, 0600);
    if (fd < 0) return -1;
    dprintf(fd, "ctrl_interface=%s\nupdate_config=1\nnetwork={\n\tssid=", NET_CTRL);
    for (size_t i=0; i<len; i++) dprintf(fd, "%02x", raw[i]);
    dprintf(fd, "\n\tscan_ssid=1\n");
    if (!ap->secure)           dprintf(fd, "\tkey_mgmt=NONE\n");
    else if (ap->sae && !ap->psk)
        dprintf(fd, "\tkey_mgmt=SAE\n\tieee80211w=2\n\tsae_password=\"%s\"\n", pass);
    else                       dprintf(fd, "\tkey_mgmt=WPA-PSK\n\tpsk=\"%s\"\n", pass);
    dprintf(fd, "}\n");
    close(fd);
    return 0;
}

static int cmd_wifi(int status_only) {
    char ifn[32];
    if (net_find(1, ifn, sizeof(ifn))) { printf(RED "No Wi-Fi adapter found (check: dmesg | grep -i firmware)\n" RST); return 1; }
    if (wifi_start(ifn)) { printf(RED "Could not start wpa_supplicant on %s\n" RST, ifn); return 1; }
    if (status_only) {
        char out[2048]; wpa(ifn, "status", out, sizeof(out)); fputs(out, stdout); return 0;
    }
    printf(CYN "Scanning on %s...\n" RST, ifn); fflush(stdout);
    static Ap ap[40];
    int n = wifi_scan(ifn, ap, 40);
    if (n <= 0) { printf(RED "No networks found.\n" RST); return 1; }
    for (int i=0; i<n; i++)
        printf("  %2d) %-32s %4d dBm  %s\n", i+1, ap[i].ssid, ap[i].sig, ap[i].secure ? "secured" : "open");
    printf(YLW "Network number (Enter to cancel): " RST); fflush(stdout);
    char buf[128];
    if (!fgets(buf, sizeof(buf), stdin)) return 1;
    int k = atoi(buf);
    if (k < 1 || k > n) return 0;
    Ap *a = &ap[k-1];
    char pass[128] = "";
    if (a->secure) {
        if (!a->psk && !a->sae) { printf(RED "Enterprise/WEP networks are not supported.\n" RST); return 1; }
        struct termios t, off; tcgetattr(0, &t); off = t; off.c_lflag &= ~ECHO;
        tcsetattr(0, TCSAFLUSH, &off);
        printf(YLW "Password: " RST); fflush(stdout);
        if (!fgets(pass, sizeof(pass), stdin)) pass[0] = 0;
        tcsetattr(0, TCSAFLUSH, &t); printf("\n");
        pass[strcspn(pass, "\r\n")] = 0;
        if (strlen(pass) < 8 || strlen(pass) > 63) { printf(RED "Password must be 8-63 characters.\n" RST); return 1; }
    }
    char out[2048];
    if (wifi_save(a, pass) || wpa(ifn, "reconfigure", out, sizeof(out))) { printf(RED "Could not configure.\n" RST); return 1; }
    printf(CYN "Connecting...\n" RST); fflush(stdout);
    int ok = 0;
    for (int i=0; i<40 && !ok; i++) {
        usleep(500000);
        if (wpa(ifn, "status", out, sizeof(out)) == 0 && strstr(out, "wpa_state=COMPLETED")) ok = 1;
    }
    if (!ok) { printf(RED "Failed. Wrong password or weak signal?\n" RST); return 1; }
    if (net_dhcp(ifn)) { printf(RED "Joined, but got no IP address.\n" RST); return 1; }
    printf(GRN BLD "Connected to %s\n" RST, a->ssid);
    return 0;
}

static int cmd_net(void) {
    if (net_ensure()) { printf(RED "Offline. Plug in a cable, enable USB tethering, or run: wifi\n" RST); return 1; }
    printf(GRN "Online\n" RST); fflush(stdout);
    char out[2048]; char *a[] = {"ip","-4","-o","addr",NULL};
    if (net_run(a, out, sizeof(out)) == 0) fputs(out, stdout);
    return 0;
}

int main(int argc, char **argv) {
    const char *name = strrchr(argv[0], '/');
    name = name ? name + 1 : argv[0];
    if (!strcmp(name, "net")) return cmd_net();
    if (getuid() != 0) {   /* changing networks needs root */
        execlp("doas", "doas", "/usr/local/bin/wifi", argc > 1 ? argv[1] : NULL, (char *)NULL);
        perror("doas"); return 1;
    }
    return cmd_wifi(argc > 1 && !strcmp(argv[1], "status"));
}
