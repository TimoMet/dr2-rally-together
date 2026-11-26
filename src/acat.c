/*
 * ACAT-DR2 : Any Car Any Track pour DiRT Rally 2.0 (build Steam 1.18.130).
 * Réécriture indépendante, inspirée du mod ACAT de MC (2020-2021).
 *
 *  F5 : classes de voitures croisées (voitures RX en rally, voitures rally en RX)
 *  F6 : rally -> rallycross (course RX sur une spéciale de rally) :
 *       - type d'événement forcé à rallycross,
 *       - manche de type « invalide » (route rally) réglée en finale RX, sinon le jeu plante
 *         ou bloque (il cherche les données qualif/demi/finale propres aux circuits RX),
 *       - nombre de tours (1 par défaut),
 *       - reset : remet sur la route au lieu de la ligne de départ.
 *  Actif seulement en Custom et en Time Trial (pas de défis, carrière, ligues, Racenet).
 *
 * Chargement : renommer en dinput8.dll dans le dossier du jeu (proxy autonome)
 *              ou en ACAT.asi avec Ultimate ASI Loader.
 * Sous Proton : options de lancement Steam  WINEDLLOVERRIDES="dinput8=n,b" %command%
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmsystem.h>
#include <stdio.h>
#include <stdarg.h>
#include <stdint.h>
#include <string.h>
#include <math.h>
#include "acat.h"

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

/* ---------- journal et réglages ---------- */
static HMODULE self;
static char dir[MAX_PATH], log_path[MAX_PATH], ini_path[MAX_PATH];
void acat_log(const char *fmt, ...) {
    FILE *f = fopen(log_path, "a"); if (!f) return;
    SYSTEMTIME t; GetLocalTime(&t);
    fprintf(f, "%02d:%02d:%02d ", t.wHour, t.wMinute, t.wSecond);
    va_list a; va_start(a, fmt); vfprintf(f, fmt, a); va_end(a);
    fputc('\n', f); fclose(f);
}
static int ini(const char *key, int def) { return GetPrivateProfileIntA("ACAT", key, def, ini_path); }

/* ---------- recherche de signatures dans le module du jeu ---------- */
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
static uint8_t *alloc_near(uint8_t *target, size_t size) {   /* à moins de 2 Go pour un jmp rel32 */
    SYSTEM_INFO si; GetSystemInfo(&si);
    uintptr_t gran = si.dwAllocationGranularity, start = ((uintptr_t)target & ~(gran - 1));
    for (uintptr_t d = gran; d < 0x70000000; d += gran) {
        uint8_t *p = VirtualAlloc((void *)(start - d), size, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE);
        if (p) return p;
    }
    return NULL;
}
static void put_jmp(uint8_t *from, uint8_t *to, int total_len) {   /* jmp rel32 + NOP de bourrage */
    uint8_t b[16]; int32_t rel = (int32_t)(to - (from + 5));
    b[0] = 0xE9; memcpy(b + 1, &rel, 4);
    for (int i = 5; i < total_len; i++) b[i] = 0x90;
    write_code(from, b, total_len);
}

/* ---------- état visible par le bandeau ---------- */
volatile int g_cars_on, g_rx_on, g_allowed;
static volatile int g_in_race, g_overlay_on = 1; static volatile unsigned g_version; static volatile DWORD g_flash_until;
static uint8_t **gm_global;                 /* adresse de la variable globale du gestionnaire de jeu */
static uintptr_t ingame_vt;                 /* vtable de l'état « StateIngame » (build connue seulement) */
int overlay_visible(void) { return g_overlay_on && (!g_in_race || (int)(g_flash_until - GetTickCount()) > 0); }
unsigned overlay_version(void) { return g_version; }
static int rd(const void *a, void *out, size_t n) { SIZE_T got = 0; return ReadProcessMemory(GetCurrentProcess(), a, out, n, &got) && got == n; }
/* En course si le chemin courant de la machine à états du jeu contient l'état StateIngame. */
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

/* ---------- état partagé avec le code injecté ---------- */
typedef struct {
    volatile int32_t rx_active, laps, mode, mode_seen;   /* +0x00 +0x04 +0x08 +0x0c */
    volatile int32_t pacenotes, pad;                     /* +0x10 */
    void *gm_global;                                     /* +0x18 */
    const char *spotter_name, *codriver_name;            /* +0x20 +0x28 */
    volatile int32_t swaps, swap_refused;                /* +0x30 +0x34 */
} shared_t;
static shared_t *sh;
static uint8_t *cars_site, *reset_site, *rx_site, *mode_site, *create_site, *audio_site, *hudpost_site;

/* Code injecté au point où le jeu copie chaque événement d'un championnat Custom (rdx = événement). */
static const uint8_t RX_CAVE[] = {
    0x50, 0x48,0xb8, 0,0,0,0,0,0,0,0,              /* push rax ; mov rax,&sh (imm64 en +3) */
    0x83,0x38,0x00, 0x74,0x54,                     /* cmp [rax],0 ; je orig */
    0xc7,0x42,0x18,0x01,0x00,0x00,0x00,            /* mov [rdx+18],1     type d'événement RX */
    0x51, 0x41,0x50,                               /* push rcx ; push r8 */
    0x44,0x8b,0x40,0x04,                           /* mov r8d,[rax+4]    tours */
    0x48,0x8b,0x4a,0x60,                           /* mov rcx,[rdx+60]   manches */
    0x8b,0x42,0x70, 0x85,0xc0, 0x74,0x38,          /* mov eax,[rdx+70] ; test ; jz fin */
    0x83,0x79,0x28,0x01, 0x75,0x27,                /* cmp [rcx+28],1 (Invalid) ; jne suivante */
    0xc7,0x41,0x28,0x04,0x00,0x00,0x00,            /* mov [rcx+28],4     Final */
    0xc7,0x81,0xb0,0x01,0x00,0x00,0x01,0x00,0x00,0x00,
    0xc7,0x81,0xb4,0x01,0x00,0x00,0x00,0x00,0x00,0x00,
    0x45,0x85,0xc0, 0x74,0x07,                     /* test r8d ; jz suivante */
    0x44,0x89,0x81,0x94,0x01,0x00,0x00,            /* mov [rcx+194],r8d  tours */
    0x48,0x81,0xc1,0x10,0x02,0x00,0x00,            /* add rcx,210 */
    0xff,0xc8, 0x75,0xc8,                          /* dec eax ; jnz boucle */
    0x41,0x58, 0x59,                               /* pop r8 ; pop rcx */
    0x58,                                          /* orig: pop rax */
    0x8b,0x42,0x18, 0x89,0x44,0x24,0x38,           /* mov eax,[rdx+18] ; mov [rsp+38],eax (instructions d'origine) */
    0xe9, 0,0,0,0                                  /* jmp retour (rel32 en fin) */
};
/* Code injecté dans le setter du mode de jeu (Custom = 0, Time Trial = 4, ...). */
static const uint8_t MODE_CAVE[] = {
    0x89,0x91,0x50,0x01,0x00,0x00,                 /* mov [rcx+150],edx (d'origine) */
    0x50, 0x48,0xb8, 0,0,0,0,0,0,0,0,              /* push rax ; mov rax,&sh->mode (imm64 en +9) */
    0x89,0x10,                                     /* mov [rax],edx */
    0xc7,0x40,0x04,0x01,0x00,0x00,0x00,            /* mov dword [rax+4],1 (mode connu) */
    0x58, 0xc3                                     /* pop rax ; ret */
};

/* Code injecté à la création des moniteurs de course : en mode rally -> RX sur une route point à point,
   la définition « AudioSpeechSpotterMonitor » (spotter RX) instancie « CodriverMonitor » à la place,
   pour que le copilote lise les notes de la spéciale. Source : asm/cdcave.s. imm64 &sh en 15, 72, 146, 166. */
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

/* recherche d'une chaîne terminée par un zéro (et précédée d'un zéro) dans les sections non exécutables */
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

static int install(void) {
    cars_site  = find_sig("83 FA 08 77 7A 48 63 C2 4C 8D 05 ?? ?? ?? ?? 41 8B 94 80 ?? ?? ?? ?? 49 03 D0 FF E2 "
                          "B8 01 00 00 00 89 01 48 8B C1 C3 B8 02 00 00 00 89 01 48 8B C1 C3 "
                          "B8 03 00 00 00 89 01 48 8B C1 C3 B8 05 00 00 00 89 01 48 8B C1 C3 B8 08", 0);
    reset_site = find_sig("48 8B D8 E8 ?? ?? ?? ?? 83 7B 18 01 75 52 48 8B 47 78 48 63 0D", 0);
    rx_site    = find_sig("49 03 56 30 0F B6 42 08 88 44 24 28 48 8B 42 10 48 89 44 24 30 8B 42 18 89 44 24 38", 0);
    mode_site  = find_sig("89 91 50 01 00 00 C3", 0);
    create_site = find_sig("4C 8B 45 B7 48 8D 55 CF 48 8D 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? 48 8B 45 CF 48 3B 05", 0);
    hudpost_site = find_sig("48 8D 4C 24 50 E8 ?? ?? ?? ?? 48 8B C8 48 8D 55 C0 E8 ?? ?? ?? ?? 48 8D 4C 24 50", 0);
    audio_site  = find_sig("E8 ?? ?? ?? ?? 48 8B D8 48 85 C0 74 19 48 8B C8 E8 ?? ?? ?? ?? 83 7B 18 01 75 0B B8 01 00 00 00 48 83 C4 20 5B C3 33 C0", 0);
    acat_log("signatures : voitures=%p reset=%p rx=%p mode=%p", cars_site, reset_site, rx_site, mode_site);
    if (!cars_site || !reset_site || !rx_site || !mode_site) {
        acat_log("ERREUR : version du jeu non reconnue, rien n'est modifié."); return 0;
    }
    uint8_t *getter = find_sig("48 8B 05 ?? ?? ?? ?? C3 CC CC CC CC CC CC CC CC 40 53 48 83 EC 20 48 8B 05 ?? ?? ?? ?? 48 8B D9", 0);
    if (getter) gm_global = (uint8_t **)(getter + 7 + *(int32_t *)(getter + 3));
    IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS *)(mod_base + ((IMAGE_DOS_HEADER *)mod_base)->e_lfanew);
    if (nt->FileHeader.TimeDateStamp == 0x605cbae3) ingame_vt = (uintptr_t)mod_base + 0x124c2b8;
    acat_log("gestionnaire de jeu : %p, détection de course : %s", gm_global, ingame_vt ? "oui" : "non (build inconnue)");
    uint8_t *mem = alloc_near(rx_site, 0x1000);
    if (!mem) { acat_log("ERREUR : pas de mémoire près du module."); return 0; }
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
    /* pace notes : spotter -> copilote à la création des moniteurs */
    sh->pacenotes = ini("PaceNotes", 1);
    sh->gm_global = gm_global;
    sh->spotter_name = find_cstr("AudioSpeechSpotterMonitor");
    sh->codriver_name = find_cstr("CodriverMonitor");
    acat_log("pace notes : création=%p audio=%p chaînes=%p/%p", create_site, audio_site, sh->spotter_name, sh->codriver_name);
    if (create_site && audio_site && gm_global && sh->spotter_name && sh->codriver_name) {
        uint8_t *cd = mem + 0x300;
        memcpy(cd, CD_CAVE, sizeof CD_CAVE);
        static const int imm[] = { 15, 72, 146, 166 };
        for (int i = 0; i < 4; i++) memcpy(cd + imm[i], &p, 8);   /* p == sh */
        int32_t r2 = (int32_t)((create_site + 8) - (cd + sizeof CD_CAVE)); memcpy(cd + sizeof CD_CAVE - 4, &r2, 4);
        FlushInstructionCache(GetCurrentProcess(), cd, sizeof CD_CAVE);
        put_jmp(create_site, cd, 8);
        /* Le HUD RX poste un message à la boîte « spotterMonitor », que seul le spotter crée : sans spotter,
           la recherche renvoie NULL et le jeu plante. On saute l'envoi quand la boîte n'existe pas. */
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
            acat_log("HUD RX : envoi au spotter protégé (%p)", site);
        } else acat_log("HUD RX : signature d'envoi au spotter absente, risque de plantage avec les pace notes");
    } else { sh->pacenotes = 0; acat_log("pace notes : désactivées (signatures absentes)"); audio_site = NULL; }
    put_jmp(rx_site + 0x15, rx, 7);
    acat_log("crochets posés (code injecté à %p)", mem);
    return 1;
}

/* ---------- interrupteurs ---------- */
static void set_cars(int on) {              /* échange les catégories 1 et 2 renvoyées pour les classes */
    uint8_t a = on ? 2 : 1, b = on ? 1 : 2;
    write_code(cars_site + 0x1d, &a, 1); write_code(cars_site + 0x28, &b, 1);
}
static void set_reset(int on) { uint8_t op = on ? 0xEB : 0x75; write_code(reset_site + 0x0c, &op, 1); }
/* audio : tant que le mode rally -> RX est actif, les annonces ne sont plus routées vers le spotter RX
   (cmp [gm+18],1 devient cmp [gm+18],-1) et partent vers la voix du copilote */
static void set_audio(int on) { if (!audio_site) return; uint8_t imm = on ? 0xFF : 0x01; write_code(audio_site + 0x18, &imm, 1); }

/* bip : petit son synthétisé (winmm), montant = activé, descendant = désactivé, grave = refusé */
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
static int game_focused(void) {
    DWORD pid = 0; GetWindowThreadProcessId(GetForegroundWindow(), &pid); return pid == GetCurrentProcessId();
}

static DWORD WINAPI worker(LPVOID unused) {
    int key_cars = ini("KeyCars", VK_F5), key_rx = ini("KeyRallyToRX", VK_F6), fix_reset = ini("FixResets", 1);
    int key_ov = ini("KeyOverlay", VK_F7), prev_o = 0, tick = 0;
    int cars_on = ini("CarsAtStart", 0), rx_on = ini("RallyToRXAtStart", 0);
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
                if (!allowed) { beep(2); acat_log("F5 refusé : seulement en Custom ou Time Trial (mode %d)", sh->mode); }
                else { cars_on = !cars_on; beep(cars_on); acat_log("classes croisées : %s", cars_on ? "ON" : "OFF"); }
            }
            if (r && !prev_r) {
                if (!allowed) { beep(2); acat_log("F6 refusé : seulement en Custom ou Time Trial (mode %d)", sh->mode); }
                else { rx_on = !rx_on; beep(rx_on); acat_log("rally -> RX : %s", rx_on ? "ON" : "OFF"); }
            }
        }
        int o = (GetAsyncKeyState(key_ov) & 0x8000) != 0;
        if (o && !prev_o && game_focused()) { g_overlay_on = !g_overlay_on; acat_log("bandeau : %s", g_overlay_on ? "affiché" : "masqué"); }
        prev_c = c; prev_r = r; prev_o = o;
        if (++tick % 8 == 0) g_in_race = compute_in_race();
        if (cars_on != g_cars_on || rx_on != g_rx_on || allowed != g_allowed) {
            if (cars_on != g_cars_on || rx_on != g_rx_on) g_flash_until = GetTickCount() + 4000;
            g_cars_on = cars_on; g_rx_on = rx_on; g_allowed = allowed; g_version++;
        }
        if (allowed != last_allowed) { acat_log("mode de jeu %d : %s", sh->mode, allowed ? "autorisé" : "désactivé"); last_allowed = allowed; }
        int want_cars = cars_on && allowed, want_rx = rx_on && allowed;
        if (want_cars != cur_cars) { set_cars(want_cars); cur_cars = want_cars; }
        if (want_rx != cur_rx) { sh->rx_active = want_rx; if (fix_reset) set_reset(want_rx); if (sh->pacenotes) set_audio(want_rx); cur_rx = want_rx; }
        if (sh->swaps != last_swaps || sh->swap_refused != last_refused) {
            acat_log("pace notes : copilote créé %d fois, refusé %d fois (pas une spéciale ?)", sh->swaps, sh->swap_refused);
            last_swaps = sh->swaps; last_refused = sh->swap_refused;
        }
    }
    return 0;
}

BOOL WINAPI DllMain(HINSTANCE h, DWORD reason, LPVOID r) {
    if (reason != DLL_PROCESS_ATTACH) return TRUE;
    self = h; DisableThreadLibraryCalls(h);
    GetModuleFileNameA(h, dir, MAX_PATH); char *s = strrchr(dir, '\\'); if (s) *s = 0;
    snprintf(log_path, MAX_PATH, "%s\\ACAT.log", dir); snprintf(ini_path, MAX_PATH, "%s\\ACAT.ini", dir);
    char exe[MAX_PATH]; GetModuleFileNameA(NULL, exe, MAX_PATH);
    const char *base = strrchr(exe, '\\'); base = base ? base + 1 : exe;
    if (_stricmp(base, "dirtrally2.exe") != 0) return TRUE;           /* autre programme : proxy seulement */
    DeleteFileA(log_path);
    acat_log("ACAT-DR2 chargé dans %s", exe);
    if (!ini("Enabled", 1)) { acat_log("désactivé dans ACAT.ini"); return TRUE; }
    mod_base = (uint8_t *)GetModuleHandleA(NULL);
    mod_size = ((IMAGE_NT_HEADERS *)(mod_base + ((IMAGE_DOS_HEADER *)mod_base)->e_lfanew))->OptionalHeader.SizeOfImage;
    if (install()) CloseHandle(CreateThread(NULL, 0, worker, NULL, 0, NULL));
    return TRUE;
}
