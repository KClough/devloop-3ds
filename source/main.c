// Dev Loop: waits on Wi-Fi for devloop.py. Takes files, gives files, starts a program, installs CIAs.
// Only in /3ds/ and /cias/, and only for a computer that has this console's pairing code.
// SPDX-License-Identifier: MIT
#include "../devloop_return.h"
#include <arpa/inet.h>
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <malloc.h>
#include <netinet/in.h>
#include <poll.h>
#include <stdlib.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

#define PORT 5050
#define CHUNK 0x10000
#define KEY_FILE "sdmc:/3ds/devloop.key"
#define IDS_FILE "sdmc:/3ds/devloop.ids"

static u8 buf[CHUNK];
static u64 boot;     // tells one start of the receiver from the next
static char key[33]; // 8 to 32 characters, then zeros

// ---- The pairing code: made by the console on the first start, kept on the card

static bool key_good(void) {
    const size_t n = strlen(key);
    for (size_t i = 0; i < n; ++i) if (!isalnum((unsigned char)key[i])) return false;
    return n >= 8;
}

static void key_show(void) {
    if (strlen(key) == 12) printf("\nPairing code: %.4s-%.4s-%.4s\n\n", key, key + 4, key + 8);
    else printf("\nPairing code: %s\n\n", key);
}

static bool key_load(void) {
    struct stat st;
    if (!stat(KEY_FILE, &st)) { // never replaced here: a computer may be paired with it
        FILE *f = fopen(KEY_FILE, "r");
        const int got = f ? fscanf(f, "%32s", key) : 0;
        if (f) fclose(f);
        if (got == 1 && key_good()) return true;
        printf("/3ds/devloop.key is damaged. Delete it to get\na new pairing code.\n");
        return false;
    }
    static const char letters[] = "abcdefghijkmnpqrstuvwxyz23456789"; // 32, without l, o, 0 and 1
    u8 r[12];
    Result rc = sslcInit(0);
    if (R_SUCCEEDED(rc)) { rc = sslcGenerateRandomData(r, sizeof r); sslcExit(); }
    if (R_FAILED(rc)) { printf("No random numbers for a pairing code: %08lx\n", rc); return false; }
    for (int i = 0; i < 12; ++i) key[i] = letters[r[i] & 31];
    FILE *f = fopen(KEY_FILE, "w");
    bool ok = f && fprintf(f, "%s\n", key) > 0;
    if (f && fclose(f)) ok = false;
    if (!ok) { remove(KEY_FILE); printf("The pairing code can't be saved on the card.\n"); return false; }
    key_show();
    return true;
}

// ---- Sockets

// Every byte, or false. 15 s without any: the other side is gone.
static bool all(int s, void *p, size_t n, bool out) {
    u8 *b = p;
    while (n) {
        struct pollfd f = {s, out ? POLLOUT : POLLIN, 0};
        if (poll(&f, 1, 15000) <= 0) return false;
        const size_t want = n > 0x8000 ? 0x8000 : n;
        const int k = out ? send(s, b, want, 0) : recv(s, b, want, 0);
        if (k < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) continue;
        if (k <= 0) return false;
        b += k;
        n -= k;
    }
    return true;
}

static bool reply(int s, u32 status, u32 size) {
    u32 r[2] = {status, size};
    return all(s, r, sizeof r, true);
}

// Closing at once can drop the last bytes of an answer, so wait until the computer has closed its side.
static void hang_up(int s) {
    shutdown(s, SHUT_WR);
    char rest[64];
    for (const u64 t = osGetTime(); osGetTime() - t < 2000;) {
        struct pollfd f = {s, POLLIN, 0};
        if (poll(&f, 1, 200) > 0 && recv(s, rest, sizeof rest, 0) <= 0) break;
    }
    close(s);
}

// ---- Installing a CIA

// Only applications whose unique ID is in the range from /3ds/devloop.ids ("F7E00 F7EFF"). Without that file: none.
static bool id_allowed(u64 title) {
    unsigned lo, hi;
    FILE *f = fopen(IDS_FILE, "r");
    const bool ok = f && fscanf(f, "%x %x", &lo, &hi) == 2;
    if (f) fclose(f);
    const u32 unique = (title >> 8) & 0xFFFFF;
    return ok && (title & ~0xFFFFF00ULL) == 0x0004000000000000ULL && unique >= lo && unique <= hi;
}

enum { DONE, CANT_READ, BAD_CIA, NOT_ALLOWED, CANT_START, BROKE_OFF, CANT_FINISH, NOT_THERE };
typedef struct {
    Result rc; // a Result, not a u32: R_FAILED looks at the sign
    u32 step;  // the step that failed, or DONE
    u64 id;
    u32 version, size, there, pad; // there: a version was installed before
} Installed;

static Result copy_cia(Handle from, Handle to, u64 size) {
    u32 shown = 0;
    for (u64 at = 0; at < size;) {
        u32 n = 0, out = 0;
        const u32 want = size - at < CHUNK ? size - at : CHUNK;
        Result rc = FSFILE_Read(from, &n, at, buf, want);
        if (R_FAILED(rc)) return rc;
        if (n != want) return -1;
        rc = FSFILE_Write(to, &out, at, buf, n, 0);
        if (R_FAILED(rc)) return rc;
        if (out != n) return -1;
        at += n;
        if (at * 10 / size != shown) {
            shown = at * 10 / size;
            printf("\rinstalling: %lu %%", shown * 10);
            gfxFlushBuffers();
            gspWaitForVBlank();
        }
    }
    printf("\n");
    return 0;
}

// The CIA is whole on the card already. It goes over the installed version; nothing is deleted first.
static void install_open(Handle from, const char *path, Installed *r) {
    AM_TitleInfo cia = {0}, was;
    u64 size = 0;
    Handle to = 0;

    r->step = CANT_READ;
    if (R_FAILED(r->rc = FSFILE_GetSize(from, &size))) return;
    r->step = BAD_CIA;
    if (R_FAILED(r->rc = AM_GetCiaFileInfo(MEDIATYPE_SD, &cia, from))) return;
    r->id = cia.titleID;
    r->version = cia.version;
    r->size = size;
    r->step = NOT_ALLOWED;
    if (!id_allowed(r->id)) return;

    r->step = CANT_START;
    r->there = R_SUCCEEDED(AM_GetTitleInfo(MEDIATYPE_SD, 1, &r->id, &was));
    r->rc = r->there ? AM_StartCiaInstallOverwrite(&to, MEDIATYPE_SD) : AM_StartCiaInstall(MEDIATYPE_SD, &to);
    if (R_FAILED(r->rc)) return;
    r->step = BROKE_OFF;
    if (R_FAILED(r->rc = copy_cia(from, to, size))) { AM_CancelCIAInstall(to); return; }
    r->step = CANT_FINISH;
    if (R_FAILED(r->rc = AM_FinishCiaInstall(to))) { AM_CancelCIAInstall(to); return; }
    r->step = NOT_THERE;
    if (R_SUCCEEDED(r->rc = AM_GetTitleInfo(MEDIATYPE_SD, 1, &r->id, &was))) r->step = DONE;
}

static void install(const char *path, Installed *r) {
    Handle from = 0;
    r->step = CANT_READ;
    r->rc = FSUSER_OpenFileDirectly(&from, ARCHIVE_SDMC, fsMakePath(PATH_EMPTY, ""), fsMakePath(PATH_ASCII, path), FS_OPEN_READ, 0);
    if (R_FAILED(r->rc)) return;
    if (R_SUCCEEDED(r->rc = amInit())) { install_open(from, path, r); amExit(); }
    FSFILE_Close(from);
}

// ---- Requests. See PROTOCOL.md

enum { GOOD, BAD_PATH, CARD_ERROR, NO_FILE, NO_LOADER, NO_COMMAND };

static bool in(const char *path, const char *folder) { return !strncmp(path, folder, strlen(folder)); }

static bool allowed(char cmd, const char *p) {
    if (strstr(p, "..") || strchr(p, '\\')) return false;
    if (cmd == 'X') return in(p, "/3ds/");
    if (cmd == 'I') return in(p, "/cias/");
    return (in(p, "/3ds/") || in(p, "/cias/")) && p[strlen(p) - 1] != '/';
}

static void take_file(int s, const char *path, char *full, u32 size) {
    char part[310];
    snprintf(part, sizeof part, "%s.part", full);
    for (char *p = full + 6; (p = strchr(p, '/')); ++p) { *p = 0; mkdir(full, 0777); *p = '/'; }

    FILE *f = fopen(part, "wb");
    bool ok = f != NULL;
    const u64 t = osGetTime();
    for (u32 left = size; left;) {
        const u32 n = left < CHUNK ? left : CHUNK;
        if (!all(s, buf, n, false)) {
            if (f) fclose(f);
            remove(part);
            printf("lost: %s\n", path);
            return;
        }
        ok = ok && fwrite(buf, 1, n, f) == n;
        left -= n;
    }
    if (f && fclose(f)) ok = false;
    if (ok) { remove(full); ok = !rename(part, full); } // the old file stays until the new one is whole
    else remove(part);
    const u32 ms = osGetTime() - t;
    printf("%s %s, %lu KB, %lu KB/s\n", ok ? "got" : "CARD ERROR", path, size / 1024, ms ? size / ms : 0);
    reply(s, ok ? GOOD : CARD_ERROR, 0);
}

static void give_file(int s, const char *path, const char *full) {
    struct stat st;
    FILE *f = stat(full, &st) ? NULL : fopen(full, "rb");
    if (!f) { reply(s, NO_FILE, 0); return; }
    printf("sent %s\n", path);
    if (reply(s, GOOD, st.st_size))
        for (u32 left = st.st_size; left;) {
            const u32 n = fread(buf, 1, left < CHUNK ? left : CHUNK, f);
            if (!n || !all(s, buf, n, true)) break;
            left -= n;
        }
    fclose(f);
}

// True: leave the receiver, the next program is set.
static bool serve(int s) {
    struct { char key[32]; u8 cmd, zero[3]; u32 path, size; } q;
    char path[256], full[300];
    if (!all(s, &q, sizeof q, false) || memcmp(q.key, key, 32)) { printf("refused: wrong pairing code\n"); return false; }
    if (q.path >= sizeof path || !all(s, path, q.path, false)) return false;
    path[q.path] = 0;

    if (q.cmd == 'P') {
        u32 v[3] = {(u32)boot, (u32)(boot >> 32), osGetWifiStrength()};
        if (reply(s, GOOD, sizeof v)) all(s, v, sizeof v, true);
        return false;
    }
    if (!allowed(q.cmd, path)) { printf("refused: %s\n", path); reply(s, BAD_PATH, 0); return false; }
    snprintf(full, sizeof full, "sdmc:%s", path);

    struct stat st;
    switch (q.cmd) {
    case 'W': take_file(s, path, full, q.size); break;
    case 'R': give_file(s, path, full); break;
    case 'D': reply(s, remove(full) ? NO_FILE : GOOD, 0); break;
    case 'X': {
        if (stat(full, &st)) { reply(s, NO_FILE, 0); break; }
        const Result rc = devloop_start(path);
        printf("start %s: %08lx\n", path, rc);
        reply(s, R_FAILED(rc) ? NO_LOADER : GOOD, 0);
        return R_SUCCEEDED(rc);
    }
    case 'I': {
        Installed r = {0};
        install(path, &r);
        printf("%s %s, title %016llx (step %lu, %08lx)\n", r.step ? "NOT installed:" : "installed", path, r.id, r.step, r.rc);
        if (reply(s, GOOD, sizeof r)) all(s, &r, sizeof r, true);
        break;
    }
    default: reply(s, NO_COMMAND, 0);
    }
    return false;
}

static void nonblocking(int s) { fcntl(s, F_SETFL, fcntl(s, F_GETFL, 0) | O_NONBLOCK); }

static int listen_on(u32 ip) {
    const int l = socket(AF_INET, SOCK_STREAM, 0);
    if (l < 0) return -1;
    struct sockaddr_in a = {.sin_family = AF_INET, .sin_port = htons(PORT), .sin_addr.s_addr = ip};
    int one = 1;
    setsockopt(l, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    if (bind(l, (struct sockaddr *)&a, sizeof a) || listen(l, 4)) {
        printf("port %d: error %d\n", PORT, errno);
        close(l);
        return -1;
    }
    nonblocking(l);
    printf("ready at %s\n", inet_ntoa((struct in_addr){ip}));
    return l;
}

int main(void) {
    boot = svcGetSystemTick();
    gfxInitDefault();
    consoleInit(GFX_TOP, NULL);
    aptSetSleepAllowed(false);
    osSetSpeedupEnable(true);
    printf("Dev Loop\n\nSTART: leave   Y: show the pairing code\n\n");

    const bool paired = key_load();
    void *soc = memalign(0x1000, 0x100000);
    bool net = false, leave = false;
    int l = -1;
    u64 tried = 0;
    while (aptMainLoop() && !leave) {
        hidScanInput();
        const u32 down = hidKeysDown();
        if (down & KEY_START) break;
        if ((down & KEY_Y) && paired) key_show();
        if (paired && l < 0 && osGetTime() - tried > 3000) { // Wi-Fi may need a moment
            tried = osGetTime();
            if (!net) net = soc && R_SUCCEEDED(socInit(soc, 0x100000));
            const u32 ip = net ? gethostid() : 0;
            if (!ip || ip == 0xFFFFFFFF) printf("no Wi-Fi yet\n");
            else l = listen_on(ip);
        }
        const int s = l >= 0 ? accept(l, NULL, NULL) : -1;
        if (s >= 0) {
            nonblocking(s);
            leave = serve(s);
            hang_up(s);
        }
        gfxFlushBuffers();
        gspWaitForVBlank();
    }
    if (l >= 0) close(l);
    if (net) socExit();
    gfxExit();
    return 0;
}
