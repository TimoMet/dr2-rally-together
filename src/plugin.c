/*
 * Rally Together for DiRT Rally 2.0 (Steam build 1.18.130).
 * Rallycross on rally stages, with the other cars on the road. Inspired by MC's ACAT mod (2020-2021).
 *
 *  F5: mixed car classes (RX cars in rally, rally cars in RX)
 *  F6: rally -> rallycross (an RX race on a rally stage):
 *       - event type forced to rallycross,
 *       - heat of type "invalid" (rally route) set to an RX final, otherwise the game crashes
 *         or hangs (it looks for the qualifying/semi/final data specific to RX circuits),
 *       - number of laps (1 by default),
 *       - reset: puts the car back on the road instead of the start line.
 *  Only active in Custom and Time Trial (no challenges, career, leagues, Racenet).
 *
 * Loading: rename to dinput8.dll in the game folder (standalone proxy)
 *          or to RallyTogether.asi with Ultimate ASI Loader.
 * Under Proton: Steam launch options  WINEDLLOVERRIDES="dinput8=n,b" %command%
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmsystem.h>
#include <stdio.h>
#include <stdarg.h>
#include <stdint.h>
#include <string.h>
#include <math.h>
#include "plugin.h"

/* ---------- proxy dinput8 ---------- */
static HMODULE real_dinput8;
static FARPROC real(const char *name) {
    if (!real_dinput8) {
        char p[MAX_PATH]; GetSystemDirectoryA(p, MAX_PATH); strcat(p, "\\dinput8.dll");
        real_dinput8 = LoadLibraryA(p);
    }
    return real_dinput8 ? GetProcAddress(real_dinput8, name) : NULL;
}
typedef HRESULT (WINAPI *DI8Create_t)(HINSTANCE, DWORD, REFIID, LPVOID *, LPVOID);
HRESULT WINAPI DirectInput8Create(HINSTANCE h, DWORD v, REFIID r, LPVOID *o, LPVOID u) {
    DI8Create_t f = (DI8Create_t)real("DirectInput8Create"); return f ? f(h, v, r, o, u) : E_FAIL;
}
HRESULT WINAPI DllCanUnloadNow(void) { FARPROC f = real("DllCanUnloadNow"); return f ? ((HRESULT (WINAPI *)(void))f)() : S_FALSE; }
HRESULT WINAPI DllGetClassObject(REFCLSID c, REFIID r, LPVOID *o) { FARPROC f = real("DllGetClassObject"); return f ? ((HRESULT (WINAPI *)(REFCLSID, REFIID, LPVOID *))f)(c, r, o) : E_FAIL; }
HRESULT WINAPI DllRegisterServer(void) { FARPROC f = real("DllRegisterServer"); return f ? ((HRESULT (WINAPI *)(void))f)() : E_FAIL; }
HRESULT WINAPI DllUnregisterServer(void) { FARPROC f = real("DllUnregisterServer"); return f ? ((HRESULT (WINAPI *)(void))f)() : E_FAIL; }
LPCVOID WINAPI GetdfDIJoystick(void) { FARPROC f = real("GetdfDIJoystick"); return f ? ((LPCVOID (WINAPI *)(void))f)() : NULL; }

/* ---------- log and settings ---------- */
static HMODULE self;
static char dir[MAX_PATH], log_path[MAX_PATH], ini_path[MAX_PATH];
void rt_log(const char *fmt, ...) {
    FILE *f = fopen(log_path, "a"); if (!f) return;
    SYSTEMTIME t; GetLocalTime(&t);
    fprintf(f, "%02d:%02d:%02d ", t.wHour, t.wMinute, t.wSecond);
    va_list a; va_start(a, fmt); vfprintf(f, fmt, a); va_end(a);
    fputc('\n', f); fclose(f);
}
static int ini(const char *key, int def) { return GetPrivateProfileIntA("RallyTogether", key, def, ini_path); }

/* ---------- signature scanning in the game module ---------- */
static uint8_t *mod_base; static size_t mod_size;
static uint8_t *find_sig(const char *sig, int nth) {
    uint8_t pat[128]; int msk[128], n = 0;
    for (const char *s = sig; *s && n < 128; ) {
        while (*s == ' ') s++;
        if (!*s) break;
        if (s[0] == '?') { msk[n] = 0; pat[n++] = 0; s += (s[1] == '?') ? 2 : 1; }
        else { msk[n] = 1; pat[n++] = (uint8_t)strtoul(s, NULL, 16); s += 2; }
    }
    IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS *)(mod_base + ((IMAGE_DOS_HEADER *)mod_base)->e_lfanew);
    IMAGE_SECTION_HEADER *sec = IMAGE_FIRST_SECTION(nt);
    for (int i = 0; i < nt->FileHeader.NumberOfSections; i++, sec++) {
        if (!(sec->Characteristics & IMAGE_SCN_MEM_EXECUTE)) continue;
        uint8_t *p = mod_base + sec->VirtualAddress, *end = p + sec->Misc.VirtualSize - n;
        for (; p < end; p++) {
            int k = 0;
            while (k < n && (!msk[k] || p[k] == pat[k])) k++;
            if (k == n && nth-- == 0) return p;
        }
    }
    return NULL;
}
static void write_code(uint8_t *at, const void *bytes, size_t n) {
    DWORD old; VirtualProtect(at, n, PAGE_EXECUTE_READWRITE, &old);
    memcpy(at, bytes, n);
    VirtualProtect(at, n, old, &old);
    FlushInstructionCache(GetCurrentProcess(), at, n);
}
static uint8_t *alloc_near(uint8_t *target, size_t size) {   /* within 2 GB for a jmp rel32 */
    SYSTEM_INFO si; GetSystemInfo(&si);
    uintptr_t gran = si.dwAllocationGranularity, start = ((uintptr_t)target & ~(gran - 1));
    for (uintptr_t d = gran; d < 0x70000000; d += gran) {
        uint8_t *p = VirtualAlloc((void *)(start - d), size, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE);
        if (p) return p;
    }
    return NULL;
}
static void put_jmp(uint8_t *from, uint8_t *to, int total_len) {   /* jmp rel32 + NOP padding */
    uint8_t b[16]; int32_t rel = (int32_t)(to - (from + 5));
    b[0] = 0xE9; memcpy(b + 1, &rel, 4);
    for (int i = 5; i < total_len; i++) b[i] = 0x90;
    write_code(from, b, total_len);
}

/* ---------- state visible to the banner ---------- */
volatile int g_cars_on, g_rx_on, g_allowed, g_ghosts_on;
static volatile int g_in_race, g_overlay_on = 1; static volatile unsigned g_version; static volatile DWORD g_flash_until;
static uint8_t **gm_global;                 /* address of the game manager's global variable */
static uint8_t **custom_root;               /* global holding the Custom event manager (current event, championship) */
static uint8_t **veh_root;                  /* global whose object holds the vehicle vector at +0x298 */
static uintptr_t ingame_vt;                 /* vtable of the "StateIngame" state (known build only) */
int overlay_visible(void) { return g_overlay_on && (!g_in_race || (int)(g_flash_until - GetTickCount()) > 0); }
unsigned overlay_version(void) { return g_version; }
static int rd(const void *a, void *out, size_t n) { SIZE_T got = 0; return ReadProcessMemory(GetCurrentProcess(), a, out, n, &got) && got == n; }
/* In a race if the current path of the game's state machine contains the StateIngame state. */
static int compute_in_race(void) {
    if (!gm_global || !ingame_vt) return 0;
    uint8_t *machine, *coord, *path, *nodes, *sf, *tbl, *tb, *te; uint64_t n;
    if (!rd((uint8_t *)gm_global - 8, &machine, 8) || !machine) return 0;
    if (!rd(machine + 0x28, &coord, 8) || !coord || !rd(coord + 0x38, &path, 8) || !path) return 0;
    if (!rd(path + 0x10, &nodes, 8) || !rd(path + 0x20, &n, 8) || n > 64) return 0;
    if (!rd(coord + 0x18, &sf, 8) || !sf || !rd(sf + 0x10, &tbl, 8) || !tbl) return 0;
    if (!rd(tbl + 8, &tb, 8) || !rd(tbl + 0x10, &te, 8) || te < tb || te - tb > 16 * 4096) return 0;
    static uint8_t buf[16 * 4096]; size_t sz = te - tb; if (!rd(tb, buf, sz)) return 0;
    for (uint64_t i = 0; i < n; i++) {
        uint8_t *node; uint32_t key; if (!rd(nodes + 8 * i, &node, 8) || !node || !rd(node + 0xc, &key, 4)) continue;
        for (size_t k = 0; k + 16 <= sz; k += 16) if (*(uint32_t *)(buf + k) == key) {
            uint8_t *st = *(uint8_t **)(buf + k + 8); uintptr_t vt;
            if (st && rd(st, &vt, 8) && vt == ingame_vt) return 1;
            break;
        }
    }
    return 0;
}

/* ---------- state shared with the injected code ---------- */
typedef struct {
    volatile int32_t rx_active, laps, mode, mode_seen;   /* +0x00 +0x04 +0x08 +0x0c */
    volatile int32_t pacenotes, rally_hud;               /* +0x10, +0x14 (bit 0 icons, bit 1 progress bar) */
    void *gm_global;                                     /* +0x18 */
    const char *spotter_name, *codriver_name;            /* +0x20 +0x28 */
    volatile int32_t swaps, swap_refused;                /* +0x30 +0x34 */
    volatile int32_t ghost_ctl, seen_mask, keep_mask;    /* +0x38 (0 game, 1 forced collisions, 2 ghosts) +0x3c +0x40 */
} shared_t;
static shared_t *sh;
static uint8_t *cars_site, *reset_site, *rx_site, *set_site, *joker_site, *mode_site, *create_site, *audio_site, *hudpost_site;

/* Code injected where the game copies each event of a Custom championship (rdx = event). */
static const uint8_t RX_CAVE[] = {
    0x50, 0x48,0xb8, 0,0,0,0,0,0,0,0,              /* push rax ; mov rax,&sh (imm64 at +3) */
    0x83,0x38,0x00, 0x74,0x54,                     /* cmp [rax],0 ; je orig */
    0xc7,0x42,0x18,0x01,0x00,0x00,0x00,            /* mov [rdx+18],1     RX event type */
    0x51, 0x41,0x50,                               /* push rcx ; push r8 */
    0x44,0x8b,0x40,0x04,                           /* mov r8d,[rax+4]    laps */
    0x48,0x8b,0x4a,0x60,                           /* mov rcx,[rdx+60]   heats */
    0x8b,0x42,0x70, 0x85,0xc0, 0x74,0x38,          /* mov eax,[rdx+70] ; test ; jz end */
    0x83,0x79,0x28,0x01, 0x75,0x27,                /* cmp [rcx+28],1 (Invalid) ; jne next */
    0xc7,0x41,0x28,0x04,0x00,0x00,0x00,            /* mov [rcx+28],4     Final */
    0xc7,0x81,0xb0,0x01,0x00,0x00,0x01,0x00,0x00,0x00,
    0xc7,0x81,0xb4,0x01,0x00,0x00,0x00,0x00,0x00,0x00,
    0x45,0x85,0xc0, 0x74,0x07,                     /* test r8d ; jz next */
    0x44,0x89,0x81,0x94,0x01,0x00,0x00,            /* mov [rcx+194],r8d  laps */
    0x48,0x81,0xc1,0x10,0x02,0x00,0x00,            /* add rcx,210 */
    0xff,0xc8, 0x75,0xc8,                          /* dec eax ; jnz loop */
    0x41,0x58, 0x59,                               /* pop r8 ; pop rcx */
    0x58,                                          /* orig: pop rax */
    0x8b,0x42,0x18, 0x89,0x44,0x24,0x38,           /* mov eax,[rdx+18] ; mov [rsp+38],eax (original instructions) */
    0xe9, 0,0,0,0                                  /* jmp back (rel32 at the end) */
};
/* Code injected into the game mode setter (Custom = 0, Time Trial = 4, ...). */
static const uint8_t MODE_CAVE[] = {
    0x89,0x91,0x50,0x01,0x00,0x00,                 /* mov [rcx+150],edx (original) */
    0x50, 0x48,0xb8, 0,0,0,0,0,0,0,0,              /* push rax ; mov rax,&sh->mode (imm64 at +9) */
    0x89,0x10,                                     /* mov [rax],edx */
    0xc7,0x40,0x04,0x01,0x00,0x00,0x00,            /* mov dword [rax+4],1 (mode known) */
    0x58, 0xc3                                     /* pop rax ; ret */
};

/* Code injected where the race monitors are created: in rally -> RX mode on a point-to-point route,
   the "AudioSpeechSpotterMonitor" definition (RX spotter) instantiates "CodriverMonitor" instead,
   so the co-driver reads out the stage's pace notes. Source: asm/cdcave.s. imm64 &sh at 15, 72, 146, 166. */
static const uint8_t CD_CAVE[] = {
    0x4c, 0x8b, 0x45, 0xb7, 0x4d, 0x85, 0xc0, 0x0f, 0x84, 0xa5, 0x00, 0x00, 0x00, 0x48, 0xb8, 0x88,
    0x77, 0x66, 0x55, 0x44, 0x33, 0x22, 0x11, 0x83, 0x78, 0x10, 0x00, 0x0f, 0x84, 0x91, 0x00, 0x00,
    0x00, 0x83, 0x38, 0x00, 0x0f, 0x84, 0x88, 0x00, 0x00, 0x00, 0x48, 0x8b, 0x40, 0x20, 0x4d, 0x89,
    0xc1, 0x45, 0x8a, 0x11, 0x44, 0x3a, 0x10, 0x75, 0x79, 0x45, 0x84, 0xd2, 0x74, 0x08, 0x49, 0xff,
    0xc1, 0x48, 0xff, 0xc0, 0xeb, 0xeb, 0x48, 0xb8, 0x88, 0x77, 0x66, 0x55, 0x44, 0x33, 0x22, 0x11,
    0x48, 0x8b, 0x40, 0x18, 0x48, 0x8b, 0x00, 0x48, 0x85, 0xc0, 0x74, 0x48, 0x83, 0x78, 0x18, 0x01,
    0x75, 0x42, 0x48, 0x8b, 0x80, 0xa8, 0x32, 0x00, 0x00, 0x48, 0x85, 0xc0, 0x74, 0x36, 0x48, 0x8b,
    0x00, 0x48, 0x85, 0xc0, 0x74, 0x2e, 0x48, 0x8b, 0x80, 0x88, 0x00, 0x00, 0x00, 0x48, 0x85, 0xc0,
    0x74, 0x22, 0x48, 0x8b, 0x00, 0x48, 0x85, 0xc0, 0x74, 0x1a, 0x83, 0x78, 0x08, 0x02, 0x75, 0x14,
    0x48, 0xb8, 0x88, 0x77, 0x66, 0x55, 0x44, 0x33, 0x22, 0x11, 0x4c, 0x8b, 0x40, 0x28, 0xf0, 0xff,
    0x40, 0x30, 0xeb, 0x0e, 0x48, 0xb8, 0x88, 0x77, 0x66, 0x55, 0x44, 0x33, 0x22, 0x11, 0xf0, 0xff,
    0x40, 0x34, 0x48, 0x8d, 0x55, 0xcf, 0xe9, 0x00, 0x00, 0x00, 0x00,
};

/* Code injected at the entry of the game's "set current event" function (r8 = event). Every path that picks the
   event to run goes through it, so a new rally event becomes rallycross without editing and applying its settings.
   Source: asm/setcave.s. imm64 &sh at 6, rel32 back to entry+6 at the end. */
static const uint8_t SET_CAVE[] = {
    0x50, 0x51, 0x41, 0x51, 0x48, 0xb8, 0x88, 0x77, 0x66, 0x55, 0x44, 0x33, 0x22, 0x11, 0x83, 0x38,
    0x00, 0x74, 0x5a, 0x4d, 0x85, 0xc0, 0x74, 0x55, 0x41, 0xc7, 0x40, 0x18, 0x01, 0x00, 0x00, 0x00,
    0x44, 0x8b, 0x48, 0x04, 0x49, 0x8b, 0x48, 0x60, 0x41, 0x8b, 0x40, 0x70, 0x48, 0x85, 0xc9, 0x74,
    0x3c, 0x85, 0xc0, 0x74, 0x38, 0x83, 0x79, 0x28, 0x01, 0x75, 0x27, 0xc7, 0x41, 0x28, 0x04, 0x00,
    0x00, 0x00, 0xc7, 0x81, 0xb0, 0x01, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0xc7, 0x81, 0xb4, 0x01,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x45, 0x85, 0xc9, 0x74, 0x07, 0x44, 0x89, 0x89, 0x94, 0x01,
    0x00, 0x00, 0x48, 0x81, 0xc1, 0x10, 0x02, 0x00, 0x00, 0xff, 0xc8, 0x75, 0xc8, 0x41, 0x59, 0x59,
    0x58, 0x48, 0x89, 0x5c, 0x24, 0x08, 0x57, 0xe9, 0x00, 0x00, 0x00, 0x00,
};

/* Ghosts (build 1.18.130). Every reason the game has to make a car a ghost (no collisions, transparent) goes
   through one function that ORs a flag mask into the car physics (RVA 0xda6460). GHOST_CAVE (asm/ghostcave.s)
   filters that mask in a rally -> RX race: only keep_mask (start-grid overlap, respawn) passes.
   imm64: shared state at 2, return address at 38. For the optional ghost mode, the per-frame RX ghost update
   arms reason 9 (sticky ghost) instead of releasing it: byte at RVA 0x66ef47, 01 -> 00. */
static const uint8_t GHOST_CAVE[] = {
    0x48, 0xb8, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x83, 0x78, 0x38, 0x01, 0x75, 0x0a,
    0xf0, 0x09, 0x50, 0x3c, 0x23, 0x50, 0x40, 0x75, 0x01, 0xc3, 0x48, 0x89, 0x5c, 0x24, 0x08, 0x48,
    0x89, 0x6c, 0x24, 0x10, 0x48, 0xb8, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0xff, 0xe0,
};
static uint8_t *ghost_r9;
static void install_ghosts(uint8_t *mem) {
    IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS *)(mod_base + ((IMAGE_DOS_HEADER *)mod_base)->e_lfanew);
    static const uint8_t SET_ORIG[] = { 0x48,0x89,0x5C,0x24,0x08,0x48,0x89,0x6C,0x24,0x10,0x48,0x89,0x74,0x24,0x18,0x57 };
    static const uint8_t R9_ORIG[] = { 0x48,0x8B,0x03,0x41,0xB8,0x09,0x00,0x00,0x00,0xB2,0x01,0x48,0x8B,0xCB,0xFF,0x50,0x40 };
    if (nt->FileHeader.TimeDateStamp != 0x605cbae3) { rt_log("ghosts: unknown game build, left to the game"); return; }
    uint8_t *set = mod_base + 0xda6460, *r9 = mod_base + 0x66ef3d;
    if (memcmp(set, SET_ORIG, sizeof SET_ORIG) || memcmp(r9, R9_ORIG, sizeof R9_ORIG)) { rt_log("ghosts: unexpected bytes, left to the game"); return; }
    uint8_t *c = mem + 0x880;
    memcpy(c, GHOST_CAVE, sizeof GHOST_CAVE);
    uint64_t v1 = (uint64_t)sh, v2 = (uint64_t)(set + 10); memcpy(c + 2, &v1, 8); memcpy(c + 38, &v2, 8);
    FlushInstructionCache(GetCurrentProcess(), c, sizeof GHOST_CAVE);
    put_jmp(set, c, 10);
    ghost_r9 = r9 + 10;
    rt_log("ghosts: hooks ready (cars that may still ghost: mask %#x)", (unsigned)sh->keep_mask);
}
static void set_ghost_mode(int ctl) {
    sh->ghost_ctl = ctl;
    if (ghost_r9) { uint8_t b = ctl == 2 ? 0 : 1; write_code(ghost_r9, &b, 1); }
}

/* looks for a zero-terminated string (preceded by a zero) in the non-executable sections */
static const char *find_cstr(const char *str) {
    size_t n = strlen(str) + 1;
    IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS *)(mod_base + ((IMAGE_DOS_HEADER *)mod_base)->e_lfanew);
    IMAGE_SECTION_HEADER *sec = IMAGE_FIRST_SECTION(nt);
    for (int i = 0; i < nt->FileHeader.NumberOfSections; i++, sec++) {
        if (sec->Characteristics & IMAGE_SCN_MEM_EXECUTE) continue;
        uint8_t *p = mod_base + sec->VirtualAddress + 1, *end = mod_base + sec->VirtualAddress + sec->Misc.VirtualSize - n;
        for (; p < end; p++) if (p[-1] == 0 && *p == (uint8_t)str[0] && !memcmp(p, str, n)) return (const char *)p;
    }
    return NULL;
}


/* ---------- pace note icons (build 1.18.130 only) ---------- */
/* Rally HUD in rally -> RX mode (build 1.18.130). The game shows the co-driver call icons, the stage progress bar
   and the splits only when the HUD manager's flag osd+0xb7 ("rally HUD") is set, and it sets it only for rally races.
   B7_CAVE (asm/b7cave.s) also sets it for an RX race on a point-to-point route while rally -> RX is on.
   imm64: shared state at 16, "route is a circuit" at 42, return address at 61. */
static const uint8_t B7_CAVE[] = {
    0x39, 0x73, 0x18, 0x0f, 0x94, 0xc0, 0x74, 0x33, 0x83, 0x7b, 0x18, 0x01, 0x75, 0x2d, 0x49, 0xbb,
    0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x41, 0x83, 0x3b, 0x00, 0x74, 0x1b, 0x41, 0x83,
    0x7b, 0x14, 0x00, 0x74, 0x14, 0x48, 0x89, 0xd9, 0x49, 0xbb, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22,
    0x22, 0x22, 0x41, 0xff, 0xd3, 0x34, 0x01, 0xeb, 0x02, 0x31, 0xc0, 0x49, 0xbb, 0x33, 0x33, 0x33,
    0x33, 0x33, 0x33, 0x33, 0x33, 0x41, 0xff, 0xe3,
};
/* OSD_CAVE (asm/osdcave.s), hooked in the HUD mode switch: adds the icons and the progress bar to the Rallycross
   element list. imm64: shared state at 2 and 41, type ids at 26 and 60, return at 82, find-in-list at 109,
   find-global at 132, push_back at 159. */
static const uint8_t OSD_CAVE[] = {
    0x48, 0xb8, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x83, 0x38, 0x00, 0x74, 0x3a, 0xf7,
    0x40, 0x14, 0x01, 0x00, 0x00, 0x00, 0x74, 0x0f, 0x48, 0xba, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22,
    0x22, 0x22, 0xe8, 0x35, 0x00, 0x00, 0x00, 0x48, 0xb8, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11,
    0x11, 0xf7, 0x40, 0x14, 0x02, 0x00, 0x00, 0x00, 0x74, 0x0f, 0x48, 0xba, 0x33, 0x33, 0x33, 0x33,
    0x33, 0x33, 0x33, 0x33, 0xe8, 0x13, 0x00, 0x00, 0x00, 0x48, 0x8d, 0x8f, 0x68, 0x02, 0x00, 0x00,
    0x48, 0xb8, 0x77, 0x77, 0x77, 0x77, 0x77, 0x77, 0x77, 0x77, 0xff, 0xe0, 0x53, 0x48, 0x83, 0xec,
    0x20, 0x48, 0x89, 0xd3, 0x48, 0x8d, 0x8f, 0x68, 0x02, 0x00, 0x00, 0x48, 0xb8, 0x44, 0x44, 0x44,
    0x44, 0x44, 0x44, 0x44, 0x44, 0xff, 0xd0, 0x48, 0x85, 0xc0, 0x75, 0x2d, 0x48, 0x89, 0xf9, 0x48,
    0x89, 0xda, 0x48, 0xb8, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55, 0xff, 0xd0, 0x48, 0x85,
    0xc0, 0x74, 0x16, 0x48, 0x8d, 0x8f, 0x68, 0x02, 0x00, 0x00, 0x48, 0x89, 0xc2, 0x48, 0xb8, 0x66,
    0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0xff, 0xd0, 0x48, 0x83, 0xc4, 0x20, 0x5b, 0xc3,
};
static uint8_t *osd_hook, *cdui_call; static int32_t cdui_call_orig, cdui_call_global;
static void put64(uint8_t *at, uint64_t v) { memcpy(at, &v, 8); }
static void install_rally_hud(uint8_t *mem, int icons, int bar) {
    IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS *)(mod_base + ((IMAGE_DOS_HEADER *)mod_base)->e_lfanew);
    static const uint8_t HOOK_ORIG[] = { 0x48,0x8D,0x8F,0x68,0x02,0x00,0x00,0xEB,0x22 };
    static const uint8_t CALL_ORIG[] = { 0xE8,0xD6,0xA9,0xC8,0xFF };
    static const uint8_t B7_ORIG[] = { 0x39,0x73,0x18,0x0F,0x94,0xC0,0xEB,0x02 };
    if (nt->FileHeader.TimeDateStamp != 0x605cbae3) { rt_log("rally HUD: unknown game build, disabled"); return; }
    uint8_t *hook = mod_base + 0x180c4a, *call = mod_base + 0x4f6cb5, *b7 = mod_base + 0x18793a;
    if (memcmp(hook, HOOK_ORIG, sizeof HOOK_ORIG) || memcmp(call, CALL_ORIG, sizeof CALL_ORIG) || memcmp(b7, B7_ORIG, sizeof B7_ORIG)) {
        rt_log("rally HUD: unexpected bytes, disabled"); return;
    }
    sh->rally_hud = (icons ? 1 : 0) | (bar ? 2 : 0);
    uint8_t *c = mem + 0x500;
    memcpy(c, OSD_CAVE, sizeof OSD_CAVE);
    put64(c + 2, (uint64_t)sh); put64(c + 41, (uint64_t)sh);
    put64(c + 26, (uint64_t)(mod_base + 0x15e2064));   /* OsdCodriverCallInterface */
    put64(c + 60, (uint64_t)(mod_base + 0x15e176c));   /* OsdProgressBarInterface */
    put64(c + 82, (uint64_t)(mod_base + 0x180c75));
    put64(c + 109, (uint64_t)(mod_base + 0x181800));
    put64(c + 132, (uint64_t)(mod_base + 0x181790));
    put64(c + 159, (uint64_t)(mod_base + 0x17a680));
    FlushInstructionCache(GetCurrentProcess(), c, sizeof OSD_CAVE);
    uint8_t *d = mem + 0x600;
    memcpy(d, B7_CAVE, sizeof B7_CAVE);
    put64(d + 16, (uint64_t)sh);
    put64(d + 42, (uint64_t)(mod_base + 0x42d620));
    put64(d + 61, (uint64_t)(mod_base + 0x187944));
    FlushInstructionCache(GetCurrentProcess(), d, sizeof B7_CAVE);
    put_jmp(hook, c, 9);
    put_jmp(b7, d, 8);
    osd_hook = hook;
    /* when the co-driver monitor looks up its HUD element, search all HUD elements instead of the
       current mode's list only (call 0x181690 -> 0x181790, same arguments) */
    if (icons) {
        cdui_call = call;
        cdui_call_orig = *(int32_t *)(call + 1);
        cdui_call_global = (int32_t)((mod_base + 0x181790) - (call + 5));
    }
    rt_log("rally HUD: hooks ready (pace note icons %s, stage progress bar %s)", icons ? "on" : "off", bar ? "on" : "off");
}
static void set_icons(int on) {
    if (!cdui_call) return;
    int32_t rel = on ? cdui_call_global : cdui_call_orig;
    write_code(cdui_call + 1, &rel, 4);
}

static int install(void) {
    cars_site  = find_sig("83 FA 08 77 7A 48 63 C2 4C 8D 05 ?? ?? ?? ?? 41 8B 94 80 ?? ?? ?? ?? 49 03 D0 FF E2 "
                          "B8 01 00 00 00 89 01 48 8B C1 C3 B8 02 00 00 00 89 01 48 8B C1 C3 "
                          "B8 03 00 00 00 89 01 48 8B C1 C3 B8 05 00 00 00 89 01 48 8B C1 C3 B8 08", 0);
    reset_site = find_sig("48 8B D8 E8 ?? ?? ?? ?? 83 7B 18 01 75 52 48 8B 47 78 48 63 0D", 0);
    rx_site    = find_sig("49 03 56 30 0F B6 42 08 88 44 24 28 48 8B 42 10 48 89 44 24 30 8B 42 18 89 44 24 38", 0);
    mode_site  = find_sig("89 91 50 01 00 00 C3", 0);
    joker_site = find_sig("83 7B 2C 00 7E 78 48 8B CE E8 ?? ?? ?? ?? 84 C0 75 5E", 0);
    set_site   = find_sig("48 89 5C 24 08 57 48 83 EC 20 8B FA 48 8B D9 48 81 C1 B0 8E 09 00 49 8B D0 E8", 0);
    create_site = find_sig("4C 8B 45 B7 48 8D 55 CF 48 8D 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? 48 8B 45 CF 48 3B 05", 0);
    hudpost_site = find_sig("48 8D 4C 24 50 E8 ?? ?? ?? ?? 48 8B C8 48 8D 55 C0 E8 ?? ?? ?? ?? 48 8D 4C 24 50", 0);
    audio_site  = find_sig("E8 ?? ?? ?? ?? 48 8B D8 48 85 C0 74 19 48 8B C8 E8 ?? ?? ?? ?? 83 7B 18 01 75 0B B8 01 00 00 00 48 83 C4 20 5B C3 33 C0", 0);
    rt_log("signatures: cars=%p reset=%p rx=%p mode=%p", cars_site, reset_site, rx_site, mode_site);
    if (!cars_site || !reset_site || !rx_site || !mode_site) {
        rt_log("ERROR: game version not recognized, nothing was modified."); return 0;
    }
    uint8_t *getter = find_sig("48 8B 05 ?? ?? ?? ?? C3 CC CC CC CC CC CC CC CC 40 53 48 83 EC 20 48 8B 05 ?? ?? ?? ?? 48 8B D9", 0);
    if (getter) gm_global = (uint8_t **)(getter + 7 + *(int32_t *)(getter + 3));
    IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS *)(mod_base + ((IMAGE_DOS_HEADER *)mod_base)->e_lfanew);
    if (nt->FileHeader.TimeDateStamp == 0x605cbae3) {
        ingame_vt = (uintptr_t)mod_base + 0x124c2b8;
        custom_root = (uint8_t **)(mod_base + 0x16953c0);
        veh_root = (uint8_t **)(mod_base + 0x16952f8);
    }
    rt_log("game manager: %p, race detection: %s", gm_global, ingame_vt ? "yes" : "no (unknown build)");
    uint8_t *mem = alloc_near(rx_site, 0x1000);
    if (!mem) { rt_log("ERROR: no memory near the module."); return 0; }
    sh = (shared_t *)mem;
    sh->laps = ini("Laps", 1);
    uint8_t *rx = mem + 0x100, *md = mem + 0x200;
    memcpy(rx, RX_CAVE, sizeof RX_CAVE);
    void *p = (void *)sh; memcpy(rx + 3, &p, 8);
    uint8_t *ret = rx_site + 0x15 + 7;
    int32_t rel = (int32_t)(ret - (rx + sizeof RX_CAVE)); memcpy(rx + sizeof RX_CAVE - 4, &rel, 4);
    memcpy(md, MODE_CAVE, sizeof MODE_CAVE);
    p = (void *)&sh->mode; memcpy(md + 9, &p, 8);
    p = (void *)sh;
    FlushInstructionCache(GetCurrentProcess(), mem, 0x1000);
    put_jmp(mode_site, md, 7);
    /* pace notes: spotter -> co-driver when the monitors are created */
    sh->pacenotes = ini("PaceNotes", 1);
    sh->gm_global = gm_global;
    sh->spotter_name = find_cstr("AudioSpeechSpotterMonitor");
    sh->codriver_name = find_cstr("CodriverMonitor");
    rt_log("pace notes: create=%p audio=%p strings=%p/%p", create_site, audio_site, sh->spotter_name, sh->codriver_name);
    if (create_site && audio_site && gm_global && sh->spotter_name && sh->codriver_name) {
        uint8_t *cd = mem + 0x300;
        memcpy(cd, CD_CAVE, sizeof CD_CAVE);
        static const int imm[] = { 15, 72, 146, 166 };
        for (int i = 0; i < 4; i++) memcpy(cd + imm[i], &p, 8);   /* p == sh */
        int32_t r2 = (int32_t)((create_site + 8) - (cd + sizeof CD_CAVE)); memcpy(cd + sizeof CD_CAVE - 4, &r2, 4);
        FlushInstructionCache(GetCurrentProcess(), cd, sizeof CD_CAVE);
        put_jmp(create_site, cd, 8);
        /* The RX HUD posts a message to the "spotterMonitor" mailbox, which only the spotter creates: without a spotter,
           the lookup returns NULL and the game crashes. We skip the send when the mailbox does not exist. */
        if (hudpost_site) {
            uint8_t *hp = mem + 0x400, *site = hudpost_site + 0x0a, *call = hudpost_site + 0x11;
            uint8_t *target = call + 5 + *(int32_t *)(call + 1);
            static const uint8_t HP[] = { 0x48,0x85,0xC0, 0x74,0x0C, 0x48,0x89,0xC1, 0x48,0x8D,0x55,0xC0,
                                          0xE8,0,0,0,0, 0xE9,0,0,0,0 };
            memcpy(hp, HP, sizeof HP);
            int32_t r3 = (int32_t)(target - (hp + 17)); memcpy(hp + 13, &r3, 4);
            int32_t r4 = (int32_t)((hudpost_site + 0x16) - (hp + 22)); memcpy(hp + 18, &r4, 4);
            FlushInstructionCache(GetCurrentProcess(), hp, sizeof HP);
            put_jmp(site, hp, 12);
            rt_log("RX HUD: spotter send guarded (%p)", site);
        } else rt_log("RX HUD: spotter send signature missing, risk of a crash with pace notes");
    } else { sh->pacenotes = 0; rt_log("pace notes: disabled (signatures missing)"); audio_site = NULL; }
    sh->keep_mask = ini("GhostKeepMask", 0x281);
    if (ini("ForceCollisions", 1)) install_ghosts(mem);
    {
        int icons = sh->pacenotes && ini("PaceNoteIcons", 1), bar = ini("GameProgressBar", 1);
        if (icons || bar) install_rally_hud(mem, icons, bar);
    }
    put_jmp(rx_site + 0x15, rx, 7);
    rt_log("joker rule: %s", joker_site ? "found (no DSQ for a missed joker in rally -> RX mode)" : "not found, you may be disqualified at the finish");
    if (set_site) {
        uint8_t *sc = mem + 0x700;
        memcpy(sc, SET_CAVE, sizeof SET_CAVE); memcpy(sc + 6, &p, 8);   /* p == sh */
        int32_t r5 = (int32_t)((set_site + 6) - (sc + sizeof SET_CAVE)); memcpy(sc + sizeof SET_CAVE - 4, &r5, 4);
        FlushInstructionCache(GetCurrentProcess(), sc, sizeof SET_CAVE);
        put_jmp(set_site, sc, 6);
        rt_log("rally -> RX: applied when the event is picked (%p)", set_site);
    } else rt_log("rally -> RX: event picker not found, apply the event settings once to switch it");
    rt_log("hooks installed (injected code at %p)", mem);
    return 1;
}

/* ---------- switches ---------- */
static void set_cars(int on) {              /* swaps categories 1 and 2 returned for the classes */
    uint8_t a = on ? 2 : 1, b = on ? 1 : 2;
    write_code(cars_site + 0x1d, &a, 1); write_code(cars_site + 0x28, &b, 1);
}
/* A rally stage has no joker lap, but RX requires one: at the finish of a final the game disqualifies every car
   that did not take it. In rally -> RX mode the "jokers left > 0" test (jle) becomes a jmp: no joker sanction. */
static void set_joker(int on) { if (joker_site) { uint8_t op = on ? 0xEB : 0x7E; write_code(joker_site + 4, &op, 1); } }
static void set_reset(int on) { uint8_t op = on ? 0xEB : 0x75; write_code(reset_site + 0x0c, &op, 1); }
/* audio: while rally -> RX mode is active, announcements are no longer routed to the RX spotter
   (cmp [gm+18],1 becomes cmp [gm+18],-1) and go to the co-driver's voice instead */
static void set_audio(int on) { if (!audio_site) return; uint8_t imm = on ? 0xFF : 0x01; write_code(audio_site + 0x18, &imm, 1); }

/* beep: short synthesized sound (winmm), rising = enabled, falling = disabled, low = refused */
static uint8_t wav[44 + 2 * 22050];
static void beep(int kind) {
    if (!ini("Sound", 1)) return;
    int rate = 22050, n = rate * 22 / 100;
    float f0 = kind == 1 ? 660 : kind == 0 ? 990 : 220, f1 = kind == 1 ? 990 : kind == 0 ? 660 : 220;
    int16_t *s = (int16_t *)(wav + 44);
    for (int i = 0; i < n; i++) {
        float f = i < n / 2 ? f0 : f1, env = (i < 200 ? i / 200.f : 1) * (n - i < 400 ? (n - i) / 400.f : 1);
        s[i] = (int16_t)(sinf(2 * 3.14159265f * f * i / rate) * 9000 * env);
    }
    uint32_t data = n * 2, riff = 36 + data, fmt = 16, sr = rate, br = rate * 2; uint16_t pcm = 1, ch = 1, ba = 2, bits = 16;
    memcpy(wav, "RIFF", 4); memcpy(wav + 4, &riff, 4); memcpy(wav + 8, "WAVEfmt ", 8); memcpy(wav + 16, &fmt, 4);
    memcpy(wav + 20, &pcm, 2); memcpy(wav + 22, &ch, 2); memcpy(wav + 24, &sr, 4); memcpy(wav + 28, &br, 4);
    memcpy(wav + 32, &ba, 2); memcpy(wav + 34, &bits, 2); memcpy(wav + 36, "data", 4); memcpy(wav + 40, &data, 4);
    PlaySoundA((LPCSTR)wav, NULL, SND_MEMORY | SND_ASYNC | SND_NODEFAULT);
}

/* ---------- Custom events: rally -> RX already in the menu (build 1.18.130) ----------
   The race start copies the event stored in the Custom championship into the current event. Converting the event
   at that moment is too late (part of the race was already prepared as a rally and the game crashes), so the worker
   converts the stored events while we are in the menu, which is what "apply the event settings" used to do. */
static int wr(void *a, const void *in, size_t n) { SIZE_T put = 0; return WriteProcessMemory(GetCurrentProcess(), a, in, n, &put) && put == n; }
typedef struct { uint8_t *ev, *heats; } conv_t;
static conv_t conv[32]; static int nconv;
static void convert_event(uint8_t *e, int laps) {
    int32_t type, nh; uint8_t *h;
    if (!rd(e + 0x18, &type, 4) || type != 0) return;                 /* rally events only */
    if (!rd(e + 0x60, &h, 8) || !rd(e + 0x70, &nh, 4) || !h || nh <= 0 || nh > 32) return;
    int32_t one = 1, four = 4, zero = 0;
    wr(e + 0x18, &one, 4);
    for (int i = 0; i < nh; i++) {
        uint8_t *x = h + i * 0x210; int32_t t;
        if (!rd(x + 0x28, &t, 4) || t != 1) continue;                 /* RallycrossStageType Invalid -> Final */
        wr(x + 0x28, &four, 4); wr(x + 0x1b0, &one, 4); wr(x + 0x1b4, &zero, 4);
        if (laps > 0) wr(x + 0x194, &laps, 4);
    }
    int k; for (k = 0; k < nconv && conv[k].ev != e; k++) ;
    if (k == nconv && nconv < 32) nconv++;
    if (k < 32) conv[k] = (conv_t){ e, h };
}
/* the events the game currently holds (current event + championship); only valid pointers are returned */
static int custom_events(uint8_t **out, int max) {
    uint8_t *g; int n = 0;
    if (!custom_root || !rd(custom_root, &g, 8) || !g) return 0;
    out[n++] = g + 0x98eb0;
    uint8_t *list; uint64_t cnt;
    if (rd(g + 0x380, &list, 8) && rd(g + 0x390, &cnt, 8) && list && cnt <= 16)
        for (uint64_t i = 0; i < cnt && n < max; i++) out[n++] = list + i * 0x1940;
    return n;
}
static void convert_custom_events(int laps) {
    uint8_t *ev[20]; int n = custom_events(ev, 20);
    for (int i = 0; i < n; i++) convert_event(ev[i], laps);
}
/* F6 off: puts back the events we converted, if the game still holds them unchanged */
static void restore_custom_events(void) {
    uint8_t *ev[20]; int n = custom_events(ev, 20), done = 0;
    for (int i = 0; i < n; i++) for (int k = 0; k < nconv; k++) {
        uint8_t *h; int32_t type, nh, zero = 0, one = 1;
        if (conv[k].ev != ev[i] || !rd(ev[i] + 0x60, &h, 8) || h != conv[k].heats || !rd(ev[i] + 0x18, &type, 4) || type != 1) continue;
        wr(ev[i] + 0x18, &zero, 4);
        if (rd(ev[i] + 0x70, &nh, 4) && nh > 0 && nh <= 32)
            for (int j = 0; j < nh; j++) { int32_t t; if (rd(h + j * 0x210 + 0x28, &t, 4) && t == 4) wr(h + j * 0x210 + 0x28, &one, 4); }
        done++;
    }
    if (nconv) rt_log("rally -> RX off: %d event(s) put back to rally", done);
    nconv = 0;
}

/* ---------- stage progress of every car (build 1.18.130) ---------- */
volatile int g_prog_n, g_prog_show; volatile float g_prog[16];   /* 0..1 along the stage, < 0 = no car */
static void update_progress(void) {
    uint8_t *o, *b, *e; int n = 0;
    if (veh_root && rd(veh_root, &o, 8) && o && rd(o + 0x2a0, &b, 8) && rd(o + 0x2a8, &e, 8) && b && e >= b && e - b <= 16 * 8) {
        for (uint8_t *p = b; p < e; p += 8) {
            uint8_t *v, *a, *c; float dist = 0, ratio = -1;
            if (!rd(p, &v, 8) || !v) { g_prog[n++] = -1; continue; }
            rd(v + 0x374, &dist, 4);
            if (rd(v + 0xb0, &a, 8) && a && rd(a + 0x120, &c, 8) && c) rd(c + 0x44, &ratio, 4);
            g_prog[n++] = (dist > 0 && ratio >= 0 && ratio <= 1.05f) ? (ratio > 1 ? 1 : ratio) : -1;
        }
    }
    g_prog_n = n;
}

static int game_focused(void) {
    DWORD pid = 0; GetWindowThreadProcessId(GetForegroundWindow(), &pid); return pid == GetCurrentProcessId();
}

static DWORD WINAPI worker(LPVOID unused) {
    int key_cars = ini("KeyCars", VK_F5), key_rx = ini("KeyRallyToRX", VK_F6), fix_reset = ini("FixResets", 1);
    int key_ov = ini("KeyOverlay", VK_F7), prev_o = 0, tick = 0, progress = ini("ProgressBar", 0);
    int cars_on = ini("CarsAtStart", 0), rx_on = ini("RallyToRXAtStart", 0);
    int key_gh = ini("KeyGhosts", VK_F8), ghosts_on = ini("GhostsAtStart", 0), prev_g = 0, cur_ghost = -1, was_in_race = 0;
    g_overlay_on = ini("Overlay", 1);
    g_cars_on = cars_on; g_rx_on = rx_on;
    Sleep(2000);
    if (ini("Overlay", 1) >= 0) overlay_install();
    int last_swaps = 0, last_refused = 0;
    int cur_cars = -1, cur_rx = -1, prev_c = 0, prev_r = 0, last_allowed = -1;
    for (;;) {
        Sleep(30);
        int allowed = sh->mode_seen && (sh->mode == 0 || sh->mode == 4);
        int c = (GetAsyncKeyState(key_cars) & 0x8000) != 0, r = (GetAsyncKeyState(key_rx) & 0x8000) != 0;
        if (game_focused()) {
            if (c && !prev_c) {
                if (!allowed) { beep(2); rt_log("F5 refused: only in Custom or Time Trial (mode %d)", sh->mode); }
                else { cars_on = !cars_on; beep(cars_on); rt_log("mixed classes: %s", cars_on ? "ON" : "OFF"); }
            }
            if (r && !prev_r) {
                if (!allowed) { beep(2); rt_log("F6 refused: only in Custom or Time Trial (mode %d)", sh->mode); }
                else { rx_on = !rx_on; beep(rx_on); rt_log("rally -> RX: %s", rx_on ? "ON" : "OFF"); }
            }
        }
        int gk = (GetAsyncKeyState(key_gh) & 0x8000) != 0;
        if (gk && !prev_g && game_focused()) {
            if (!allowed || g_in_race) { beep(2); rt_log("F8 refused: only in the Custom / Time Trial menus"); }
            else { ghosts_on = !ghosts_on; beep(ghosts_on); rt_log("ghosts: %s", ghosts_on ? "ON" : "OFF (collisions)"); }
        }
        prev_g = gk;
        int o = (GetAsyncKeyState(key_ov) & 0x8000) != 0;
        if (o && !prev_o && game_focused()) { g_overlay_on = !g_overlay_on; rt_log("banner: %s", g_overlay_on ? "shown" : "hidden"); }
        prev_c = c; prev_r = r; prev_o = o;
        if (++tick % 8 == 0) g_in_race = compute_in_race();
        if (cars_on != g_cars_on || rx_on != g_rx_on || allowed != g_allowed || ghosts_on != g_ghosts_on) {
            if (cars_on != g_cars_on || rx_on != g_rx_on || ghosts_on != g_ghosts_on) g_flash_until = GetTickCount() + 4000;
            g_cars_on = cars_on; g_rx_on = rx_on; g_allowed = allowed; g_ghosts_on = ghosts_on; g_version++;
        }
        if (allowed != last_allowed) { rt_log("game mode %d: %s", sh->mode, allowed ? "allowed" : "disabled"); last_allowed = allowed; }
        int want_cars = cars_on && allowed, want_rx = rx_on && allowed;
        if (want_cars != cur_cars) { set_cars(want_cars); cur_cars = want_cars; }
        if (want_rx && sh->mode == 0 && !g_in_race && tick % 8 == 4) convert_custom_events(sh->laps);
        /* ghost control is only changed outside a race (flags already set during a race would stay) */
        int want_ghost = want_rx ? (ghosts_on ? 2 : 1) : 0;
        if (!g_in_race && want_ghost != cur_ghost) { set_ghost_mode(want_ghost); cur_ghost = want_ghost; }
        if (was_in_race && !g_in_race) {
            if (sh->seen_mask) rt_log("ghosts: the game tried ghost flags %#x during the race (kept: %#x)", (unsigned)sh->seen_mask, (unsigned)(sh->seen_mask & sh->keep_mask));
            sh->seen_mask = 0;
        }
        was_in_race = g_in_race;
        if (progress && want_rx && g_in_race) update_progress();
        g_prog_show = progress && want_rx && g_in_race && g_prog_n > 0;
        if (want_rx != cur_rx) { if (!want_rx && cur_rx == 1) restore_custom_events(); sh->rx_active = want_rx; set_joker(want_rx); if (fix_reset) set_reset(want_rx); if (sh->pacenotes) { set_audio(want_rx); set_icons(want_rx); } cur_rx = want_rx; }
        if (sh->swaps != last_swaps || sh->swap_refused != last_refused) {
            rt_log("pace notes: co-driver created %d times, refused %d times (not a stage?)", sh->swaps, sh->swap_refused);
            last_swaps = sh->swaps; last_refused = sh->swap_refused;
        }
    }
    return 0;
}

BOOL WINAPI DllMain(HINSTANCE h, DWORD reason, LPVOID r) {
    if (reason != DLL_PROCESS_ATTACH) return TRUE;
    self = h; DisableThreadLibraryCalls(h);
    GetModuleFileNameA(h, dir, MAX_PATH); char *s = strrchr(dir, '\\'); if (s) *s = 0;
    snprintf(log_path, MAX_PATH, "%s\\RallyTogether.log", dir); snprintf(ini_path, MAX_PATH, "%s\\RallyTogether.ini", dir);
    char exe[MAX_PATH]; GetModuleFileNameA(NULL, exe, MAX_PATH);
    const char *base = strrchr(exe, '\\'); base = base ? base + 1 : exe;
    if (_stricmp(base, "dirtrally2.exe") != 0) return TRUE;           /* another program: proxy only */
    DeleteFileA(log_path);
    rt_log("Rally Together loaded in %s", exe);
    if (!ini("Enabled", 1)) { rt_log("disabled in RallyTogether.ini"); return TRUE; }
    mod_base = (uint8_t *)GetModuleHandleA(NULL);
    mod_size = ((IMAGE_NT_HEADERS *)(mod_base + ((IMAGE_DOS_HEADER *)mod_base)->e_lfanew))->OptionalHeader.SizeOfImage;
    if (install()) CloseHandle(CreateThread(NULL, 0, worker, NULL, 0, NULL));
    return TRUE;
}
