/* Leitor do PC: hardware e jogos instalados, em JSON. Só lê, não altera nada.
   O manifesto do programa usa UTF-8 como página de código: as funções ...A do Windows recebem e devolvem UTF-8. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <ctype.h>
#include <string.h>
#include <stdarg.h>
#include <strings.h>
#include "kv.h"
#include "scan.h"

/* ---------------- saída JSON ---------------- */
static char *J = NULL;
static size_t Jn = 0, Jcap = 0;

static void jraw(const char *s, size_t l)
{
    if (Jn + l + 1 > Jcap) {
        Jcap = (Jn + l + 1) * 2 + 4096;
        J = (char *)realloc(J, Jcap);
        if (!J) ExitProcess(2);
    }
    memcpy(J + Jn, s, l);
    Jn += l;
    J[Jn] = 0;
}
static void jputs(const char *s) { jraw(s, strlen(s)); }
static void jf(const char *fmt, ...)
{
    char b[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(b, sizeof b, fmt, ap);
    va_end(ap);
    jputs(b);
}
static void jstr(const char *s)
{
    jputs("\"");
    for (; *s; s++) {
        unsigned char c = (unsigned char)*s;
        if (c == '"') jputs("\\\"");
        else if (c == '\\') jputs("\\\\");
        else if (c < 0x20) { char t[8]; snprintf(t, sizeof t, "\\u%04x", c); jputs(t); }
        else jraw((const char *)&c, 1);
    }
    jputs("\"");
}

/* ---------------- utilidades ---------------- */
static void trim(char *s)
{
    char *a = s;
    while (*a == ' ' || *a == '\t') a++;
    if (a != s) memmove(s, a, strlen(a) + 1);
    size_t l = strlen(s);
    while (l && (s[l - 1] == ' ' || s[l - 1] == '\r' || s[l - 1] == '\n' || s[l - 1] == '\t')) s[--l] = 0;
}

static char *read_file(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (n < 0 || n > 8 * 1024 * 1024) { fclose(f); return NULL; }
    char *b = (char *)malloc((size_t)n + 1);
    if (!b) { fclose(f); return NULL; }
    size_t r = fread(b, 1, (size_t)n, f);
    b[r] = 0;
    fclose(f);
    return b;
}

static int dir_exists(const char *p)
{
    DWORD a = GetFileAttributesA(p);
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}

static int reg_sz(HKEY r, const char *sub, const char *val, char *out, DWORD n)
{
    HKEY k;
    if (RegOpenKeyExA(r, sub, 0, KEY_READ | KEY_WOW64_64KEY, &k) != ERROR_SUCCESS) return 0;
    DWORD t = 0, sz = n - 1;
    LONG rc = RegQueryValueExA(k, val, NULL, &t, (BYTE *)out, &sz);
    RegCloseKey(k);
    if (rc != ERROR_SUCCESS || (t != REG_SZ && t != REG_EXPAND_SZ)) return 0;
    out[sz < n ? sz : n - 1] = 0;
    return 1;
}

static int reg_dword(HKEY r, const char *sub, const char *val, DWORD *out)
{
    HKEY k;
    if (RegOpenKeyExA(r, sub, 0, KEY_READ | KEY_WOW64_64KEY, &k) != ERROR_SUCCESS) return 0;
    DWORD t = 0, sz = sizeof *out;
    LONG rc = RegQueryValueExA(k, val, NULL, &t, (BYTE *)out, &sz);
    RegCloseKey(k);
    return rc == ERROR_SUCCESS && t == REG_DWORD;
}

/* ---------------- PowerShell (RAM, GPU em uso, discos) ---------------- */
#define MAXLN 64
typedef struct { unsigned long long cap; int cfg, spd, type; } Dimm;
typedef struct { char name[200]; unsigned long long ram; char drv[64]; } CimGpu;
typedef struct { char letter; char media[24]; char bus[24]; } Disk;
static Dimm dimms[MAXLN]; static int ndimms;
static CimGpu cimgpus[8];  static int ncim;
static Disk disks[26];     static int ndisks;

/* Vai inteiro na linha de comando (sem arquivo temporário): por isso não pode ter aspas duplas. */
#define PS_SCRIPT \
    "$ErrorActionPreference='SilentlyContinue'; " \
    "Get-CimInstance Win32_PhysicalMemory | ForEach-Object { 'MEM|{0}|{1}|{2}|{3}' -f $_.Capacity,$_.ConfiguredClockSpeed,$_.Speed,$_.SMBIOSMemoryType }; " \
    "Get-CimInstance Win32_VideoController | ForEach-Object { 'GPU|{0}|{1}|{2}' -f $_.Name,$_.AdapterRAM,$_.DriverVersion }; " \
    "$pd = Get-PhysicalDisk; " \
    "Get-Partition | Where-Object { $_.DriveLetter } | ForEach-Object { $l=$_.DriveLetter; $n=[string]$_.DiskNumber; " \
    "$d = $pd | Where-Object { $_.DeviceId -eq $n } | Select-Object -First 1; 'DRV|{0}|{1}|{2}' -f $l,$d.MediaType,$d.BusType }"

static void parse_probe_line(char *ln)
{
    trim(ln);
    char *f1[6] = {0};
    int nf = 0;
    char *c = ln;
    f1[nf++] = c;
    while (*c && nf < 6) { if (*c == '|') { *c = 0; f1[nf++] = c + 1; } c++; }
    if (!strcmp(f1[0], "MEM") && nf >= 5 && ndimms < MAXLN) {
        dimms[ndimms].cap = _strtoui64(f1[1], NULL, 10);
        dimms[ndimms].cfg = atoi(f1[2]);
        dimms[ndimms].spd = atoi(f1[3]);
        dimms[ndimms].type = atoi(f1[4]);
        ndimms++;
    } else if (!strcmp(f1[0], "GPU") && nf >= 4 && ncim < 8) {
        snprintf(cimgpus[ncim].name, sizeof cimgpus[ncim].name, "%s", f1[1]);
        cimgpus[ncim].ram = _strtoui64(f1[2], NULL, 10);
        snprintf(cimgpus[ncim].drv, sizeof cimgpus[ncim].drv, "%s", f1[3]);
        ncim++;
    } else if (!strcmp(f1[0], "DRV") && nf >= 4 && ndisks < 26) {
        disks[ndisks].letter = (char)toupper((unsigned char)f1[1][0]);
        snprintf(disks[ndisks].media, sizeof disks[ndisks].media, "%s", f1[2]);
        snprintf(disks[ndisks].bus, sizeof disks[ndisks].bus, "%s", f1[3]);
        ndisks++;
    }
}

/* Roda o PowerShell sem abrir console e lê a saída, com limite de 12 s (o normal é 1 s) para nunca travar a abertura do app. */
static void run_powershell(void)
{
    static char cmd[] = "powershell.exe -NoProfile -NonInteractive -Command \"" PS_SCRIPT "\"";
    char sys[MAX_PATH], exe[MAX_PATH + 64];
    UINT k = GetSystemDirectoryA(sys, sizeof sys);            /* caminho completo: nunca roda um powershell.exe da pasta do app */
    if (!k || k >= sizeof sys) return;
    snprintf(exe, sizeof exe, "%s\\WindowsPowerShell\\v1.0\\powershell.exe", sys);

    SECURITY_ATTRIBUTES sa = {sizeof sa, NULL, TRUE};
    HANDLE rd = NULL, wr = NULL;
    if (!CreatePipe(&rd, &wr, &sa, 0)) return;
    SetHandleInformation(rd, HANDLE_FLAG_INHERIT, 0);
    HANDLE nul = CreateFileA("NUL", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, NULL);
    STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    memset(&si, 0, sizeof si);
    si.cb = sizeof si;
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = nul;
    si.hStdOutput = wr;
    si.hStdError = nul;
    BOOL ok = CreateProcessA(exe, cmd, NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi);
    CloseHandle(wr);
    if (nul != INVALID_HANDLE_VALUE) CloseHandle(nul);
    if (ok) {
        static char buf[65536];
        DWORD n = 0;
        ULONGLONG end = GetTickCount64() + 12000;
        for (;;) {
            DWORD avail = 0, got = 0;
            if (!PeekNamedPipe(rd, NULL, 0, NULL, &avail, NULL)) break;      /* o processo terminou e tudo foi lido */
            if (avail) {
                if (n >= sizeof buf - 1) break;
                if (avail > sizeof buf - 1 - n) avail = (DWORD)(sizeof buf - 1 - n);
                if (!ReadFile(rd, buf + n, avail, &got, NULL) || !got) break;
                n += got;
            } else {
                if (GetTickCount64() > end) { TerminateProcess(pi.hProcess, 1); break; }
                Sleep(15);
            }
        }
        buf[n] = 0;
        for (char *ln = strtok(buf, "\r\n"); ln; ln = strtok(NULL, "\r\n")) parse_probe_line(ln);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }
    CloseHandle(rd);
}

static const char *store_of_drive(char letter)
{
    letter = (char)toupper((unsigned char)letter);
    for (int i = 0; i < ndisks; i++) {
        if (disks[i].letter != letter) continue;
        if (!strcasecmp(disks[i].bus, "NVMe")) return "nvme";
        if (!strcasecmp(disks[i].media, "HDD")) return "hdd";
        if (!strcasecmp(disks[i].media, "SSD")) return "ssd";
        return "ssd";
    }
    return "";
}

/* ---------------- CPU / RAM / SO ---------------- */
static char cpu_name[200], os_name[120];
static int cpu_cores, cpu_threads;
static DWORD cpu_mhz;
static int ram_gb, ram_mhz, ram_modules;
static char ram_type[8];

static int popcount(ULONG_PTR m) { int c = 0; while (m) { c += (int)(m & 1); m >>= 1; } return c; }

static void scan_cpu_ram_os(void)
{
    cpu_name[0] = 0;
    reg_sz(HKEY_LOCAL_MACHINE, "HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0", "ProcessorNameString", cpu_name, sizeof cpu_name);
    trim(cpu_name);
    reg_dword(HKEY_LOCAL_MACHINE, "HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0", "~MHz", &cpu_mhz);

    DWORD len = 0;
    GetLogicalProcessorInformation(NULL, &len);
    if (len) {
        SYSTEM_LOGICAL_PROCESSOR_INFORMATION *b = (SYSTEM_LOGICAL_PROCESSOR_INFORMATION *)malloc(len);
        if (b && GetLogicalProcessorInformation(b, &len)) {
            for (DWORD i = 0; i < len / sizeof *b; i++)
                if (b[i].Relationship == RelationProcessorCore) { cpu_cores++; cpu_threads += popcount(b[i].ProcessorMask); }
        }
        free(b);
    }

    MEMORYSTATUSEX ms;
    ms.dwLength = sizeof ms;
    if (GlobalMemoryStatusEx(&ms)) {
        double g = (double)ms.ullTotalPhys / (1024.0 * 1024.0 * 1024.0);
        static const int std[] = {4, 8, 12, 16, 24, 32, 48, 64, 96, 128, 192, 256};
        ram_gb = (int)(g + 0.5);
        for (size_t i = 0; i < sizeof std / sizeof *std; i++) if (std[i] >= g) { ram_gb = std[i]; break; }
    }

    int maxmhz = 0, tp = 0;
    for (int i = 0; i < ndimms; i++) {
        int m = dimms[i].cfg > 0 ? dimms[i].cfg : dimms[i].spd;
        if (m > maxmhz) maxmhz = m;
        if (dimms[i].type > tp) tp = dimms[i].type;
    }
    ram_mhz = maxmhz;
    ram_modules = ndimms;
    if (tp == 34 || tp == 35) strcpy(ram_type, "DDR5");
    else if (tp == 26) strcpy(ram_type, "DDR4");
    else if (tp == 24) strcpy(ram_type, "DDR3");
    else if (maxmhz >= 4800) strcpy(ram_type, "DDR5");
    else if (maxmhz > 0) strcpy(ram_type, "DDR4");
    else ram_type[0] = 0;

    char pn[120] = "", bld[32] = "";
    reg_sz(HKEY_LOCAL_MACHINE, "SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", "ProductName", pn, sizeof pn);
    reg_sz(HKEY_LOCAL_MACHINE, "SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", "CurrentBuild", bld, sizeof bld);
    if (atoi(bld) >= 22000 && !strncmp(pn, "Windows 10", 10)) memcpy(pn + 8, "11", 2);
    snprintf(os_name, sizeof os_name, "%s (build %s)", pn, bld);
}

/* ---------------- GPU ---------------- */
typedef struct { char name[200]; char drv[64]; unsigned long long vram; } Gpu;
static Gpu gpus[10]; static int ngpus;
static int gpu_primary = -1;

static int gpu_noise(const char *n)
{
    static const char *bad[] = {"Microsoft", "Remote", "Virtual", "Parsec", "Idd", "Sunshine", "Basic Display", "Meta ", "Citrix", "Oculus"};
    for (size_t i = 0; i < sizeof bad / sizeof *bad; i++) if (strstr(n, bad[i])) return 1;
    return 0;
}

static unsigned long long reg_vram(HKEY k)
{
    BYTE b[8];
    DWORD t, sz = 8;
    memset(b, 0, 8);
    if (RegQueryValueExA(k, "HardwareInformation.qwMemorySize", NULL, &t, b, &sz) == ERROR_SUCCESS && sz >= 8) {
        unsigned long long v; memcpy(&v, b, 8); return v;
    }
    sz = 8; memset(b, 0, 8);
    if (RegQueryValueExA(k, "HardwareInformation.MemorySize", NULL, &t, b, &sz) == ERROR_SUCCESS && sz >= 4) {
        DWORD v; memcpy(&v, b, 4); return v;
    }
    return 0;
}

static void scan_gpu(void)
{
    Gpu reg[32];
    int nreg = 0;
    for (int i = 0; i < 32 && nreg < 32; i++) {
        char sub[160];
        snprintf(sub, sizeof sub, "SYSTEM\\CurrentControlSet\\Control\\Class\\{4d36e968-e325-11ce-bfc1-08002be10318}\\%04d", i);
        HKEY k;
        if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, sub, 0, KEY_READ | KEY_WOW64_64KEY, &k) != ERROR_SUCCESS) continue;
        char d[200] = "", v[64] = "";
        DWORD t, sz = sizeof d - 1;
        if (RegQueryValueExA(k, "DriverDesc", NULL, &t, (BYTE *)d, &sz) == ERROR_SUCCESS) {
            d[sz < sizeof d ? sz : sizeof d - 1] = 0;
            sz = sizeof v - 1;
            if (RegQueryValueExA(k, "DriverVersion", NULL, &t, (BYTE *)v, &sz) == ERROR_SUCCESS) v[sz < sizeof v ? sz : sizeof v - 1] = 0;
            snprintf(reg[nreg].name, sizeof reg[nreg].name, "%s", d);
            snprintf(reg[nreg].drv, sizeof reg[nreg].drv, "%s", v);
            reg[nreg].vram = reg_vram(k);
            nreg++;
        }
        RegCloseKey(k);
    }
    if (ncim > 0) {            /* placas realmente presentes: CIM; VRAM exata vem do registro */
        for (int i = 0; i < ncim && ngpus < 10; i++) {
            if (gpu_noise(cimgpus[i].name)) continue;
            Gpu *g = &gpus[ngpus++];
            snprintf(g->name, sizeof g->name, "%s", cimgpus[i].name);
            snprintf(g->drv, sizeof g->drv, "%s", cimgpus[i].drv);
            g->vram = cimgpus[i].ram;
            for (int j = 0; j < nreg; j++)
                if (!strcasecmp(reg[j].name, g->name) && reg[j].vram > g->vram) g->vram = reg[j].vram;
        }
    } else {
        for (int j = 0; j < nreg && ngpus < 10; j++) if (!gpu_noise(reg[j].name)) gpus[ngpus++] = reg[j];
    }
    unsigned long long best = 0;
    for (int i = 0; i < ngpus; i++) if (gpu_primary < 0 || gpus[i].vram > best) { gpu_primary = i; best = gpus[i].vram; }
}

/* ---------------- tela ---------------- */
static int scr_w, scr_h, scr_hz, scr_hzmax;

static void scan_display(void)
{
    DISPLAY_DEVICEA dd;
    char devname[40] = "";
    for (DWORD i = 0;; i++) {
        memset(&dd, 0, sizeof dd);
        dd.cb = sizeof dd;
        if (!EnumDisplayDevicesA(NULL, i, &dd, 0)) break;
        if (dd.StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE) { snprintf(devname, sizeof devname, "%s", dd.DeviceName); break; }
    }
    DEVMODEA dm;
    memset(&dm, 0, sizeof dm);
    dm.dmSize = sizeof dm;
    if (!EnumDisplaySettingsA(devname[0] ? devname : NULL, ENUM_CURRENT_SETTINGS, &dm)) return;
    scr_w = (int)dm.dmPelsWidth;
    scr_h = (int)dm.dmPelsHeight;
    scr_hz = (int)dm.dmDisplayFrequency;
    scr_hzmax = scr_hz;
    for (DWORD i = 0; i < 6000; i++) {
        DEVMODEA m;
        memset(&m, 0, sizeof m);
        m.dmSize = sizeof m;
        if (!EnumDisplaySettingsA(devname[0] ? devname : NULL, i, &m)) break;
        if ((int)m.dmPelsWidth == scr_w && (int)m.dmPelsHeight == scr_h && m.dmBitsPerPel >= 24 &&
            !(m.dmDisplayFlags & DM_INTERLACED) && (int)m.dmDisplayFrequency > scr_hzmax)
            scr_hzmax = (int)m.dmDisplayFrequency;
    }
}

/* ---------------- jogos ---------------- */
typedef struct { char name[256]; char launcher[16]; char path[MAX_PATH]; } Game;
static Game games[600];
static int ngames;

static int game_noise(const char *n)
{
    static const char *bad[] = {"Steamworks Common", "Proton", "Steam Linux Runtime", "Wallpaper Engine", "Steam Controller",
                                "SteamVR", "Source SDK", "Redistributable", "Dedicated Server", "Soundtrack", "Benchmark Tool"};
    /* pastas de apoio dos launchers: só quando o nome é exatamente este */
    static const char *exact[] = {"EA Desktop", "EA app", "GameSave"};
    for (size_t i = 0; i < sizeof bad / sizeof *bad; i++) if (strstr(n, bad[i])) return 1;
    for (size_t i = 0; i < sizeof exact / sizeof *exact; i++) if (!strcasecmp(n, exact[i])) return 1;
    return 0;
}

/* Tira os símbolos de marca (UTF-8): "Battlefield(TM) 6" precisa virar "Battlefield 6" para o PresetCerto reconhecer. */
static void strip_marks(char *s)
{
    char *d = s;
    while (*s) {
        if (!strncmp(s, "\xE2\x84\xA2", 3)) s += 3;                                     /* TM */
        else if (!strncmp(s, "\xC2\xAE", 2) || !strncmp(s, "\xC2\xA9", 2)) s += 2;      /* (R), (C) */
        else *d++ = *s++;
    }
    *d = 0;
}

static void add_game(const char *name, const char *launcher, const char *path)
{
    char nm[256];
    snprintf(nm, sizeof nm, "%s", name);
    strip_marks(nm);
    trim(nm);
    if (!nm[0] || game_noise(nm) || ngames >= 600) return;
    for (int i = 0; i < ngames; i++) if (!strcasecmp(games[i].name, nm)) return;
    snprintf(games[ngames].name, sizeof games[ngames].name, "%s", nm);
    snprintf(games[ngames].launcher, sizeof games[ngames].launcher, "%s", launcher);
    snprintf(games[ngames].path, sizeof games[ngames].path, "%s", path);
    ngames++;
}

static void scan_steam(void)
{
    char sp[MAX_PATH] = "";
    if (!reg_sz(HKEY_CURRENT_USER, "Software\\Valve\\Steam", "SteamPath", sp, sizeof sp) &&
        !reg_sz(HKEY_LOCAL_MACHINE, "SOFTWARE\\WOW6432Node\\Valve\\Steam", "InstallPath", sp, sizeof sp))
        return;
    for (char *c = sp; *c; c++) if (*c == '/') *c = '\\';

    char libs[32][MAX_PATH];
    int nl = 0;
    snprintf(libs[nl++], MAX_PATH, "%s", sp);
    char vdfp[MAX_PATH + 40];
    snprintf(vdfp, sizeof vdfp, "%s\\steamapps\\libraryfolders.vdf", sp);
    char *vdf = read_file(vdfp);
    if (vdf) {
        const char *p = vdf;
        char o[MAX_PATH];
        while (nl < 32 && kv_next(&p, "path", o, sizeof o)) {
            int dup = 0;
            for (int i = 0; i < nl; i++) if (!strcasecmp(libs[i], o)) dup = 1;
            if (!dup) snprintf(libs[nl++], MAX_PATH, "%s", o);
        }
        free(vdf);
    }
    for (int i = 0; i < nl; i++) {
        char pat[MAX_PATH + 40];
        snprintf(pat, sizeof pat, "%s\\steamapps\\appmanifest_*.acf", libs[i]);
        WIN32_FIND_DATAA fd;
        HANDLE h = FindFirstFileA(pat, &fd);
        if (h == INVALID_HANDLE_VALUE) continue;
        do {
            char fp[MAX_PATH + 300];
            snprintf(fp, sizeof fp, "%s\\steamapps\\%s", libs[i], fd.cFileName);
            char *t = read_file(fp);
            if (!t) continue;
            char name[256], dir[260], fl[24];
            if (kv_first(t, "name", name, sizeof name) && kv_first(t, "installdir", dir, sizeof dir)) {
                int flags = kv_first(t, "StateFlags", fl, sizeof fl) ? atoi(fl) : 4;
                char full[MAX_PATH + 300];
                snprintf(full, sizeof full, "%s\\steamapps\\common\\%s", libs[i], dir);
                if ((flags & 4) && dir_exists(full)) add_game(name, "Steam", full);
            }
            free(t);
        } while (FindNextFileA(h, &fd));
        FindClose(h);
    }
}

static void scan_epic(void)
{
    const char *pd = getenv("ProgramData");
    if (!pd) return;
    char pat[MAX_PATH + 80];
    snprintf(pat, sizeof pat, "%s\\Epic\\EpicGamesLauncher\\Data\\Manifests\\*.item", pd);
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        char fp[MAX_PATH + 300];
        snprintf(fp, sizeof fp, "%s\\Epic\\EpicGamesLauncher\\Data\\Manifests\\%s", pd, fd.cFileName);
        char *t = read_file(fp);
        if (!t) continue;
        char name[256], loc[MAX_PATH], app[128], main_[128];
        if (kv_first(t, "DisplayName", name, sizeof name) && kv_first(t, "InstallLocation", loc, sizeof loc)) {
            int dlc = 0;
            if (kv_first(t, "AppName", app, sizeof app) && kv_first(t, "MainGameAppName", main_, sizeof main_) && strcmp(app, main_)) dlc = 1;
            for (char *c = loc; *c; c++) if (*c == '/') *c = '\\';
            if (!dlc && dir_exists(loc)) add_game(name, "Epic", loc);
        }
        free(t);
    } while (FindNextFileA(h, &fd));
    FindClose(h);
}

static void scan_gog(void)
{
    HKEY k;
    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, "SOFTWARE\\WOW6432Node\\GOG.com\\Games", 0, KEY_READ | KEY_WOW64_64KEY, &k) != ERROR_SUCCESS) return;
    for (DWORD i = 0;; i++) {
        char sk[128];
        DWORD n = sizeof sk;
        if (RegEnumKeyExA(k, i, sk, &n, NULL, NULL, NULL, NULL) != ERROR_SUCCESS) break;
        char sub[300], name[256], path[MAX_PATH];
        snprintf(sub, sizeof sub, "SOFTWARE\\WOW6432Node\\GOG.com\\Games\\%s", sk);
        if (reg_sz(HKEY_LOCAL_MACHINE, sub, "gameName", name, sizeof name) && reg_sz(HKEY_LOCAL_MACHINE, sub, "path", path, sizeof path) && dir_exists(path))
            add_game(name, "GOG", path);
    }
    RegCloseKey(k);
}

/* Pastas conhecidas: EA App/Origin, Xbox, Battle.net (instalação padrão em Program Files) */
static void scan_subdirs(const char *root, const char *launcher)
{
    char pat[MAX_PATH + 8];
    snprintf(pat, sizeof pat, "%s\\*", root);
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || fd.cFileName[0] == '.') continue;
        char full[MAX_PATH + 300];
        snprintf(full, sizeof full, "%s\\%s", root, fd.cFileName);
        add_game(fd.cFileName, launcher, full);
    } while (FindNextFileA(h, &fd));
    FindClose(h);
}

static void scan_known_dirs(void)
{
    static const char *roots[][2] = {
        {"Program Files\\EA Games", "EA"}, {"Program Files (x86)\\EA Games", "EA"},
        {"Program Files (x86)\\Origin Games", "EA"}, {"Program Files\\Electronic Arts", "EA"},
        {"XboxGames", "Xbox"}};
    static const char *single[][2] = {
        {"Program Files (x86)\\Diablo IV", "Battle.net"}, {"Program Files (x86)\\Call of Duty", "Battle.net"},
        {"Program Files\\Diablo IV", "Battle.net"}, {"Program Files\\Call of Duty", "Battle.net"},
        {"Call of Duty", "Battle.net"}, {"Diablo IV", "Battle.net"}};
    DWORD mask = GetLogicalDrives();
    for (int d = 0; d < 26; d++) {
        if (!(mask & (1u << d))) continue;
        char drv[8];
        snprintf(drv, sizeof drv, "%c:\\", 'A' + d);
        if (GetDriveTypeA(drv) != DRIVE_FIXED) continue;
        for (size_t i = 0; i < sizeof roots / sizeof *roots; i++) {
            char p[MAX_PATH];
            snprintf(p, sizeof p, "%c:\\%s", 'A' + d, roots[i][0]);
            if (dir_exists(p)) scan_subdirs(p, roots[i][1]);
        }
        for (size_t i = 0; i < sizeof single / sizeof *single; i++) {
            char p[MAX_PATH];
            snprintf(p, sizeof p, "%c:\\%s", 'A' + d, single[i][0]);
            if (dir_exists(p)) {
                const char *nm = strrchr(single[i][0], '\\');
                add_game(nm ? nm + 1 : single[i][0], single[i][1], p);
            }
        }
    }
}

/* ---------------- JSON final ---------------- */
static int gb_round(unsigned long long b) { return (int)((double)b / (1024.0 * 1024.0 * 1024.0) + 0.5); }

static void build_json(void)
{
    SYSTEMTIME st;
    GetLocalTime(&st);
    jputs("{\n  \"version\": 1,\n");
    jf("  \"generated\": \"%04d-%02d-%02d %02d:%02d\",\n", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute);
    jputs("  \"os\": "); jstr(os_name); jputs(",\n");
    jputs("  \"cpu\": {\"name\": "); jstr(cpu_name);
    jf(", \"cores\": %d, \"threads\": %d, \"mhz\": %lu},\n", cpu_cores, cpu_threads, (unsigned long)cpu_mhz);
    jf("  \"ram\": {\"gb\": %d, \"type\": ", ram_gb); jstr(ram_type);
    jf(", \"mhz\": %d, \"modules\": %d, \"channels\": \"%s\"},\n", ram_mhz, ram_modules, ram_modules >= 2 ? "dual" : "single");
    jputs("  \"gpu\": {");
    if (gpu_primary >= 0) {
        jputs("\"name\": "); jstr(gpus[gpu_primary].name);
        jf(", \"vram_gb\": %d, \"driver\": ", gb_round(gpus[gpu_primary].vram)); jstr(gpus[gpu_primary].drv); jputs(", ");
    }
    jputs("\"all\": [");
    for (int i = 0; i < ngpus; i++) {
        if (i) jputs(", ");
        jputs("{\"name\": "); jstr(gpus[i].name); jf(", \"vram_gb\": %d}", gb_round(gpus[i].vram));
    }
    jputs("]},\n");
    jf("  \"display\": {\"width\": %d, \"height\": %d, \"hz\": %d, \"hz_max\": %d},\n", scr_w, scr_h, scr_hz, scr_hzmax);
    jputs("  \"disks\": [");
    for (int i = 0; i < ndisks; i++) {
        if (i) jputs(", ");
        jf("{\"drive\": \"%c\", \"store\": \"%s\"}", disks[i].letter, store_of_drive(disks[i].letter));
    }
    jputs("],\n  \"games\": [\n");
    for (int i = 0; i < ngames; i++) {
        char dl = games[i].path[0];
        jputs("    {\"name\": "); jstr(games[i].name);
        jputs(", \"launcher\": "); jstr(games[i].launcher);
        jputs(", \"path\": "); jstr(games[i].path);
        jf(", \"store\": \"%s\"}%s\n", store_of_drive(dl), i + 1 < ngames ? "," : "");
    }
    jputs("  ]\n}\n");
}

const char *scan_run(scan_progress cb)
{
    char msg[96];
    if (cb) cb("Lendo memória, placa de vídeo e discos…");
    run_powershell();
    if (cb) cb("Lendo processador e tela…");
    scan_cpu_ram_os();
    scan_gpu();
    scan_display();
    if (cb) cb("Procurando jogos instalados…");
    scan_steam();
    scan_epic();
    scan_gog();
    scan_known_dirs();
    build_json();
    snprintf(msg, sizeof msg, ngames == 1 ? "%d jogo encontrado. Abrindo…" : "%d jogos encontrados. Abrindo…", ngames);
    if (cb) cb(msg);
    return cpu_name[0] && gpu_primary >= 0 ? J : NULL;      /* sem processador ou placa a leitura não serve */
}

const char *scan_partial(void) { return J; }
