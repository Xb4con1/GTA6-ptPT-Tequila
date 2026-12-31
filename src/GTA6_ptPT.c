#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include <stddef.h>

/*
 * GTA6_ptPT.dll — Tradução pt-PT em memória para GTA VI (1.0.2.1) no Tequila (Native & Classic).
 * Lê diretamente override_id.tsv (<hash>\t<texto>) sem alterar ficheiros .rpf nem saves.
 */

#define RVA_GET_TEXT              0x0375D280u
#define RVA_FIND_LOCKED           0x00C3F5D0u
#define RVA_PLAIN_VTABLE          0x06501A20u
#define RVA_PLAIN_VTABLE_SLOT1    0x06501A28u
#define RVA_CTEXTENTRY_GETSTRING  0x03756770u

#define HASH_TABLE_CAP            (1u << 20) /* 1,048,576 slots (~24 MiB) */
#define HASH_TABLE_MASK           (HASH_TABLE_CAP - 1u)

typedef struct TextEntry {
    const void* const* vtable;
    const char* words;
} TextEntry;

typedef struct PtSlot {
    TextEntry entry;
    uint32_t hash;
    uint32_t used;
} PtSlot;

typedef const char* (__fastcall *GetTextByHashFn)(uint64_t* table, uint32_t hash, uint8_t exact);
typedef TextEntry*  (__fastcall *FindTextEntryLockedFn)(uint64_t* table, uint32_t hash, void* table_found);

static const uint8_t PROLOGUE_GET_TEXT[12] = {
    0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x40, 0x45, 0x31, 0xC9, 0x31, 0xF6
};

static const uint8_t PROLOGUE_FIND_LOCKED[9] = {
    0x41, 0x56, 0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x28
};

static PtSlot* g_table = NULL;
static char* g_tsv_buf = NULL;
static uint32_t g_entry_count = 0;
static uint32_t g_line_count = 0;

static const void* const* g_plain_vtable = NULL;
static GetTextByHashFn g_orig_get_text = NULL;
static FindTextEntryLockedFn g_orig_find_locked = NULL;
static BOOL g_hooks_installed = FALSE;

static volatile LONG g_hit_get_logged = 0;
static volatile LONG g_hit_find_logged = 0;
static volatile LONG64 g_hits_get = 0;
static volatile LONG64 g_hits_find = 0;

static WCHAR g_log_path[MAX_PATH];
static CRITICAL_SECTION g_log_cs;
static BOOL g_log_cs_init = FALSE;

/* ---- Minimal helpers (zero external runtime dependencies) ---- */

static size_t cstr_len(const char* s) {
    size_t n = 0;
    while (s[n]) n++;
    return n;
}

static size_t wstr_len(const WCHAR* s) {
    size_t n = 0;
    while (s[n]) n++;
    return n;
}

static void mem_copy(void* dst, const void* src, size_t n) {
    uint8_t* d = (uint8_t*)dst;
    const uint8_t* s = (const uint8_t*)src;
    for (size_t i = 0; i < n; i++) d[i] = s[i];
}

static BOOL mem_equal(const void* a, const void* b, size_t n) {
    const uint8_t* pa = (const uint8_t*)a;
    const uint8_t* pb = (const uint8_t*)b;
    for (size_t i = 0; i < n; i++) {
        if (pa[i] != pb[i]) return FALSE;
    }
    return TRUE;
}

static void wstr_copy(WCHAR* dst, size_t cap, const WCHAR* src) {
    if (cap == 0) return;
    size_t i = 0;
    while (i + 1 < cap && src[i]) {
        dst[i] = src[i];
        i++;
    }
    dst[i] = L'\0';
}

static BOOL wstr_append(WCHAR* dst, size_t cap, const WCHAR* src) {
    size_t dlen = wstr_len(dst);
    size_t slen = wstr_len(src);
    if (dlen + slen + 1 > cap) return FALSE;
    for (size_t i = 0; i <= slen; i++) dst[dlen + i] = src[i];
    return TRUE;
}

static void log_write_raw(const char* msg, size_t len) {
    if (!g_log_path[0] || !g_log_cs_init) return;
    EnterCriticalSection(&g_log_cs);
    HANDLE h = CreateFileW(
        g_log_path,
        FILE_APPEND_DATA,
        FILE_SHARE_READ | FILE_SHARE_WRITE,
        NULL,
        OPEN_ALWAYS,
        FILE_ATTRIBUTE_NORMAL,
        NULL
    );
    if (h != INVALID_HANDLE_VALUE) {
        DWORD written = 0;
        WriteFile(h, msg, (DWORD)len, &written, NULL);
        CloseHandle(h);
    }
    LeaveCriticalSection(&g_log_cs);
}

static void log_str(const char* s) {
    log_write_raw(s, cstr_len(s));
}

static char* append_cstr(char* p, const char* end, const char* s) {
    while (*s && p < end) *p++ = *s++;
    return p;
}

static char* append_u64(char* p, const char* end, uint64_t v) {
    char tmp[24];
    int i = 0;
    if (v == 0) {
        if (p < end) *p++ = '0';
        return p;
    }
    while (v > 0 && i < 24) {
        tmp[i++] = (char)('0' + (v % 10));
        v /= 10;
    }
    while (i > 0 && p < end) *p++ = tmp[--i];
    return p;
}

static char* append_hex64(char* p, const char* end, uint64_t v) {
    static const char hex[] = "0123456789ABCDEF";
    p = append_cstr(p, end, "0x");
    if (v == 0) {
        if (p < end) *p++ = '0';
        return p;
    }
    char tmp[16];
    int i = 0;
    while (v > 0 && i < 16) {
        tmp[i++] = hex[v & 0xF];
        v >>= 4;
    }
    while (i > 0 && p < end) *p++ = tmp[--i];
    return p;
}

static void log_kv_u64(const char* prefix, uint64_t v, const char* suffix) {
    char buf[256];
    char* p = buf;
    const char* end = buf + sizeof(buf);
    p = append_cstr(p, end, prefix);
    p = append_u64(p, end, v);
    p = append_cstr(p, end, suffix);
    log_write_raw(buf, (size_t)(p - buf));
}

static void log_kv_hex(const char* prefix, uint64_t v, const char* suffix) {
    char buf[256];
    char* p = buf;
    const char* end = buf + sizeof(buf);
    p = append_cstr(p, end, prefix);
    p = append_hex64(p, end, v);
    p = append_cstr(p, end, suffix);
    log_write_raw(buf, (size_t)(p - buf));
}

static void log_wpath(const char* prefix, const WCHAR* wpath, const char* suffix) {
    char utf8[MAX_PATH * 3];
    int n = WideCharToMultiByte(CP_UTF8, 0, wpath, -1, utf8, sizeof(utf8), NULL, NULL);
    char buf[MAX_PATH * 3 + 128];
    char* p = buf;
    const char* end = buf + sizeof(buf);
    p = append_cstr(p, end, prefix);
    if (n > 1) p = append_cstr(p, end, utf8);
    p = append_cstr(p, end, suffix);
    log_write_raw(buf, (size_t)(p - buf));
}

/* ---- Hash table ---- */

static inline uint32_t mix_hash(uint32_t h) {
    h ^= h >> 16;
    h *= 0x85EBCA6Bu;
    h ^= h >> 13;
    h *= 0xC2B2AE35u;
    h ^= h >> 16;
    return h;
}

static void pt_insert(uint32_t hash, const char* words) {
    uint32_t idx = mix_hash(hash) & HASH_TABLE_MASK;
    for (uint32_t probe = 0; probe < HASH_TABLE_CAP; probe++) {
        PtSlot* slot = &g_table[idx];
        if (!slot->used) {
            slot->entry.vtable = g_plain_vtable;
            slot->entry.words = words;
            slot->hash = hash;
            slot->used = 1u;
            g_entry_count++;
            return;
        }
        if (slot->hash == hash) {
            slot->entry.words = words;
            return;
        }
        idx = (idx + 1u) & HASH_TABLE_MASK;
    }
}

static inline PtSlot* pt_lookup(uint32_t hash) {
    if (!g_table) return NULL;
    uint32_t idx = mix_hash(hash) & HASH_TABLE_MASK;
    for (uint32_t probe = 0; probe < HASH_TABLE_CAP; probe++) {
        PtSlot* slot = &g_table[idx];
        if (!slot->used) return NULL;
        if (slot->hash == hash) return slot;
        idx = (idx + 1u) & HASH_TABLE_MASK;
    }
    return NULL;
}

/* ---- TSV loader ---- */

static BOOL file_exists_w(const WCHAR* path) {
    DWORD attr = GetFileAttributesW(path);
    return (attr != INVALID_FILE_ATTRIBUTES) && ((attr & FILE_ATTRIBUTE_DIRECTORY) == 0);
}

static BOOL dir_exists_w(const WCHAR* path) {
    DWORD attr = GetFileAttributesW(path);
    return (attr != INVALID_FILE_ATTRIBUTES) && ((attr & FILE_ATTRIBUTE_DIRECTORY) != 0);
}

static void init_paths_and_clear_log(HMODULE hMod, WCHAR* tsv_out, size_t tsv_cap) {
    WCHAR dll_dir[MAX_PATH];
    DWORD len = GetModuleFileNameW(hMod, dll_dir, MAX_PATH);
    if (len == 0 || len >= MAX_PATH) {
        dll_dir[0] = L'.';
        dll_dir[1] = L'\0';
    } else {
        while (len > 0 && dll_dir[len - 1] != L'\\' && dll_dir[len - 1] != L'/') {
            len--;
        }
        if (len > 0) dll_dir[len - 1] = L'\0';
        else { dll_dir[0] = L'.'; dll_dir[1] = L'\0'; }
    }

    WCHAR sub_dir[MAX_PATH];
    wstr_copy(sub_dir, MAX_PATH, dll_dir);
    wstr_append(sub_dir, MAX_PATH, L"\\GTA6_ptPT");

    wstr_copy(g_log_path, MAX_PATH, dll_dir);
    if (dir_exists_w(sub_dir)) {
        wstr_append(g_log_path, MAX_PATH, L"\\GTA6_ptPT\\GTA6_ptPT.log");
    } else {
        wstr_append(g_log_path, MAX_PATH, L"\\GTA6_ptPT.log");
    }

    /* Truncate log at startup */
    HANDLE hl = CreateFileW(
        g_log_path,
        GENERIC_WRITE,
        FILE_SHARE_READ | FILE_SHARE_WRITE,
        NULL,
        CREATE_ALWAYS,
        FILE_ATTRIBUTE_NORMAL,
        NULL
    );
    if (hl != INVALID_HANDLE_VALUE) CloseHandle(hl);

    static const WCHAR* const candidates[] = {
        L"\\GTA6_ptPT\\override_id.tsv",
        L"\\override_id.tsv",
        L"\\data\\GTA6-ID\\overrides\\override_id.tsv"
    };
    tsv_out[0] = L'\0';
    for (size_t i = 0; i < sizeof(candidates) / sizeof(candidates[0]); i++) {
        WCHAR probe[MAX_PATH];
        wstr_copy(probe, MAX_PATH, dll_dir);
        if (wstr_append(probe, MAX_PATH, candidates[i]) && file_exists_w(probe)) {
            wstr_copy(tsv_out, tsv_cap, probe);
            return;
        }
    }
}

static BOOL load_tsv(const WCHAR* tsv_path) {
    HANDLE hf = CreateFileW(tsv_path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hf == INVALID_HANDLE_VALUE) return FALSE;

    LARGE_INTEGER li;
    if (!GetFileSizeEx(hf, &li) || li.QuadPart <= 0 || li.QuadPart > (LONGLONG)(256u * 1024u * 1024u)) {
        CloseHandle(hf);
        return FALSE;
    }
    size_t fsize = (size_t)li.QuadPart;

    g_tsv_buf = (char*)VirtualAlloc(NULL, fsize + 1, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    g_table = (PtSlot*)VirtualAlloc(NULL, (size_t)HASH_TABLE_CAP * sizeof(PtSlot), MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    if (!g_tsv_buf || !g_table) {
        CloseHandle(hf);
        return FALSE;
    }

    size_t total = 0;
    while (total < fsize) {
        DWORD chunk = (DWORD)((fsize - total) > (16u * 1024u * 1024u) ? (16u * 1024u * 1024u) : (fsize - total));
        DWORD got = 0;
        if (!ReadFile(hf, g_tsv_buf + total, chunk, &got, NULL) || got == 0) break;
        total += got;
    }
    CloseHandle(hf);
    if (total != fsize) return FALSE;
    g_tsv_buf[fsize] = '\0';

    char* p = g_tsv_buf;
    char* end = g_tsv_buf + fsize;
    if (fsize >= 3 && (uint8_t)p[0] == 0xEF && (uint8_t)p[1] == 0xBB && (uint8_t)p[2] == 0xBF) {
        p += 3;
    }

    while (p < end) {
        char* line = p;
        while (p < end && *p != '\n') p++;
        char* line_end = p;
        if (p < end && *p == '\n') p++;
        if (line_end > line && line_end[-1] == '\r') line_end--;
        *line_end = '\0';

        if (line[0] == '\0' || line[0] == '#') continue;

        char* c = line;
        if (c[0] == '0' && (c[1] == 'x' || c[1] == 'X')) c += 2;

        uint32_t hash = 0;
        int digits = 0;
        while (*c && *c != '\t') {
            char ch = *c;
            uint32_t val;
            if (ch >= '0' && ch <= '9') val = (uint32_t)(ch - '0');
            else if (ch >= 'a' && ch <= 'f') val = (uint32_t)(ch - 'a' + 10);
            else if (ch >= 'A' && ch <= 'F') val = (uint32_t)(ch - 'A' + 10);
            else { digits = 0; break; }
            hash = (hash << 4) | val;
            digits++;
            c++;
        }
        if (digits == 0 || digits > 8 || *c != '\t') continue;

        char* words = c + 1;
        g_line_count++;
        pt_insert(hash, words);
    }

    return g_entry_count > 0;
}

/* ---- Game image discovery & verification ---- */

static BOOL is_readable_prot(DWORD prot) {
    if (prot & (PAGE_NOACCESS | PAGE_GUARD)) return FALSE;
    DWORD low = prot & 0xFFu;
    return (low == PAGE_READONLY || low == PAGE_READWRITE || low == PAGE_WRITECOPY ||
            low == PAGE_EXECUTE_READ || low == PAGE_EXECUTE_READWRITE || low == PAGE_EXECUTE_WRITECOPY);
}

static BOOL safe_region_ok(uintptr_t addr, size_t size) {
    MEMORY_BASIC_INFORMATION mbi;
    if (VirtualQuery((LPCVOID)addr, &mbi, sizeof(mbi)) == 0) return FALSE;
    if (mbi.State != MEM_COMMIT || !is_readable_prot(mbi.Protect)) return FALSE;
    uintptr_t reg_start = (uintptr_t)mbi.BaseAddress;
    uintptr_t reg_end = reg_start + mbi.RegionSize;
    return (addr >= reg_start && addr + size >= addr && addr + size <= reg_end);
}

static BOOL verify_game_image(uintptr_t base) {
    if (!safe_region_ok(base, 0x1000)) return FALSE;
    const uint8_t* p = (const uint8_t*)base;
    if (p[0] != 'M' || p[1] != 'Z') return FALSE;
    uint32_t e_lfanew = *(const uint32_t*)(p + 0x3C);
    if (e_lfanew < 0x40 || e_lfanew > 0xE00) return FALSE;
    if (!safe_region_ok(base + e_lfanew, 0x108)) return FALSE;
    const uint8_t* nt = p + e_lfanew;
    if (nt[0] != 'P' || nt[1] != 'E' || nt[2] != 0 || nt[3] != 0) return FALSE;
    uint16_t magic = *(const uint16_t*)(nt + 0x18);
    if (magic != 0x020Bu) return FALSE;
    uint32_t size_of_image = *(const uint32_t*)(nt + 0x50);
    if (size_of_image < 0x06502000u) return FALSE;

    if (!safe_region_ok(base + RVA_GET_TEXT, sizeof(PROLOGUE_GET_TEXT))) return FALSE;
    if (!mem_equal((const void*)(base + RVA_GET_TEXT), PROLOGUE_GET_TEXT, sizeof(PROLOGUE_GET_TEXT))) return FALSE;

    if (!safe_region_ok(base + RVA_FIND_LOCKED, sizeof(PROLOGUE_FIND_LOCKED))) return FALSE;
    if (!mem_equal((const void*)(base + RVA_FIND_LOCKED), PROLOGUE_FIND_LOCKED, sizeof(PROLOGUE_FIND_LOCKED))) return FALSE;

    if (!safe_region_ok(base + RVA_PLAIN_VTABLE_SLOT1, sizeof(uintptr_t))) return FALSE;
    uintptr_t slot1 = *(const uintptr_t*)(base + RVA_PLAIN_VTABLE_SLOT1);
    if (slot1 != base + RVA_CTEXTENTRY_GETSTRING) return FALSE;

    return TRUE;
}

static uintptr_t find_game_image(void) {
    HMODULE main_mod = GetModuleHandleW(NULL);
    if (main_mod && verify_game_image((uintptr_t)main_mod)) {
        return (uintptr_t)main_mod;
    }

    uintptr_t addr = 0x10000u;
    const uintptr_t max_addr = 0x00007FFFFFFF0000ULL;
    MEMORY_BASIC_INFORMATION mbi;
    while (addr < max_addr && VirtualQuery((LPCVOID)addr, &mbi, sizeof(mbi)) != 0) {
        uintptr_t reg_base = (uintptr_t)mbi.BaseAddress;
        uintptr_t next = reg_base + mbi.RegionSize;
        if (mbi.State == MEM_COMMIT &&
            mbi.AllocationBase == mbi.BaseAddress &&
            mbi.RegionSize >= 0x1000 &&
            is_readable_prot(mbi.Protect)) {
            if (verify_game_image(reg_base)) {
                return reg_base;
            }
        }
        if (next <= addr) break;
        addr = next;
    }
    return 0;
}

/* ---- Hooks ---- */

static const char* __fastcall hook_get_text(uint64_t* table, uint32_t hash, uint8_t exact) {
    const char* orig = g_orig_get_text(table, hash, exact);
    if (orig != NULL) {
        PtSlot* slot = pt_lookup(hash);
        if (slot) {
            InterlockedIncrement64(&g_hits_get);
            if (InterlockedCompareExchange(&g_hit_get_logged, 1, 0) == 0) {
                log_kv_hex("primeira traducao GetTextByHash hash=", hash, "\r\n");
            }
            return slot->entry.words;
        }
    }
    return orig;
}

static TextEntry* __fastcall hook_find_locked(uint64_t* table, uint32_t hash, void* table_found) {
    TextEntry* orig = g_orig_find_locked(table, hash, table_found);
    if (orig != NULL && orig->vtable == g_plain_vtable) {
        PtSlot* slot = pt_lookup(hash);
        if (slot) {
            InterlockedIncrement64(&g_hits_find);
            if (InterlockedCompareExchange(&g_hit_find_logged, 1, 0) == 0) {
                log_kv_hex("primeira traducao FindTextEntryLocked hash=", hash, "\r\n");
            }
            return &slot->entry;
        }
    }
    return orig;
}

/* ---- Near relay & patching ---- */

static BOOL within_rel32(uintptr_t from_next, uintptr_t to) {
    int64_t diff = (int64_t)to - (int64_t)from_next;
    return diff >= -0x70000000LL && diff <= 0x70000000LL;
}

static uint8_t* alloc_near_page(uintptr_t target_a, uintptr_t target_b) {
    const uintptr_t step = 0x10000u; /* 64 KiB allocation granularity */
    const uintptr_t base_aligned = target_a & ~(step - 1u);
    const uintptr_t max_dist = 0x70000000ULL;

    for (uintptr_t delta = step; delta < max_dist; delta += step) {
        uintptr_t candidates[2];
        int count = 0;
        if (base_aligned > delta + 0x10000u) candidates[count++] = base_aligned - delta;
        if (base_aligned + delta < 0x00007FFFFFFE0000ULL) candidates[count++] = base_aligned + delta;

        for (int i = 0; i < count; i++) {
            uintptr_t cand = candidates[i];
            if (!within_rel32(target_a + 5u, cand)) continue;
            if (target_b && !within_rel32(target_b + 5u, cand)) continue;

            MEMORY_BASIC_INFORMATION mbi;
            if (VirtualQuery((LPCVOID)cand, &mbi, sizeof(mbi)) != 0 &&
                mbi.State == MEM_FREE &&
                mbi.RegionSize >= 0x1000) {
                uint8_t* mem = (uint8_t*)VirtualAlloc((LPVOID)cand, 0x1000, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE);
                if (mem) return mem;
            }
        }
    }
    return NULL;
}

static void write_abs_jmp(uint8_t* dst, uintptr_t target) {
    dst[0] = 0xFF;
    dst[1] = 0x25;
    dst[2] = 0x00;
    dst[3] = 0x00;
    dst[4] = 0x00;
    dst[5] = 0x00;
    mem_copy(dst + 6, &target, sizeof(target));
}

static BOOL patch_site_with_cc(uintptr_t site, size_t site_len, uintptr_t relay) {
    uint8_t patch[16];
    int64_t rel = (int64_t)relay - (int64_t)(site + 5u);
    if (rel < INT32_MIN || rel > INT32_MAX || site_len < 5 || site_len > sizeof(patch)) return FALSE;
    int32_t rel32 = (int32_t)rel;
    patch[0] = 0xE9;
    mem_copy(patch + 1, &rel32, 4);
    for (size_t i = 5; i < site_len; i++) patch[i] = 0xCC;

    DWORD old_prot = 0;
    if (!VirtualProtect((LPVOID)site, site_len, PAGE_EXECUTE_READWRITE, &old_prot)) return FALSE;
    mem_copy((void*)site, patch, site_len);
    DWORD dummy = 0;
    VirtualProtect((LPVOID)site, site_len, old_prot, &dummy);
    FlushInstructionCache(GetCurrentProcess(), (LPCVOID)site, site_len);
    return TRUE;
}

static void update_table_vtable(const void* const* vtable) {
    for (uint32_t i = 0; i < HASH_TABLE_CAP; i++) {
        if (g_table[i].used) g_table[i].entry.vtable = vtable;
    }
}

static BOOL install_hooks(uintptr_t base) {
    uintptr_t site0 = base + RVA_GET_TEXT;
    uintptr_t site1 = base + RVA_FIND_LOCKED;

    g_plain_vtable = (const void* const*)(base + RVA_PLAIN_VTABLE);
    update_table_vtable(g_plain_vtable);

    uint8_t* page0 = alloc_near_page(site0, site1);
    uint8_t* page1 = page0;
    if (!page0) {
        page0 = alloc_near_page(site0, 0);
        page1 = alloc_near_page(site1, 0);
        if (!page0 || !page1) {
            if (page0) VirtualFree(page0, 0, MEM_RELEASE);
            if (page1) VirtualFree(page1, 0, MEM_RELEASE);
            return FALSE;
        }
    }

    /* Relay 0 + Trampoline 0 on page0 (offsets 0x00 and 0x20) */
    uint8_t* relay0 = page0 + 0x00;
    uint8_t* tramp0 = page0 + 0x20;
    write_abs_jmp(relay0, (uintptr_t)&hook_get_text);
    mem_copy(tramp0, PROLOGUE_GET_TEXT, sizeof(PROLOGUE_GET_TEXT));
    write_abs_jmp(tramp0 + sizeof(PROLOGUE_GET_TEXT), site0 + sizeof(PROLOGUE_GET_TEXT));
    g_orig_get_text = (GetTextByHashFn)(void*)tramp0;

    /* Relay 1 + Trampoline 1 on page1 (offsets 0x60 and 0x80) */
    uint8_t* relay1 = page1 + 0x60;
    uint8_t* tramp1 = page1 + 0x80;
    write_abs_jmp(relay1, (uintptr_t)&hook_find_locked);
    mem_copy(tramp1, PROLOGUE_FIND_LOCKED, sizeof(PROLOGUE_FIND_LOCKED));
    write_abs_jmp(tramp1 + sizeof(PROLOGUE_FIND_LOCKED), site1 + sizeof(PROLOGUE_FIND_LOCKED));
    g_orig_find_locked = (FindTextEntryLockedFn)(void*)tramp1;

    DWORD old0 = 0;
    VirtualProtect(page0, 0x1000, PAGE_EXECUTE_READ, &old0);
    FlushInstructionCache(GetCurrentProcess(), page0, 0x1000);
    if (page1 != page0) {
        DWORD old1 = 0;
        VirtualProtect(page1, 0x1000, PAGE_EXECUTE_READ, &old1);
        FlushInstructionCache(GetCurrentProcess(), page1, 0x1000);
    }

    if (!patch_site_with_cc(site0, sizeof(PROLOGUE_GET_TEXT), (uintptr_t)relay0)) return FALSE;
    if (!patch_site_with_cc(site1, sizeof(PROLOGUE_FIND_LOCKED), (uintptr_t)relay1)) return FALSE;
    return TRUE;
}

BOOL WINAPI DllMain(HINSTANCE hinstDLL, DWORD fdwReason, LPVOID lpvReserved) {
    if (fdwReason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(hinstDLL);
        InitializeCriticalSection(&g_log_cs);
        g_log_cs_init = TRUE;

        WCHAR tsv_path[MAX_PATH];
        init_paths_and_clear_log(hinstDLL, tsv_path, MAX_PATH);
        log_str("GTA6_ptPT v1.0 iniciado\r\n");

        if (!tsv_path[0]) {
            log_str("ERRO: override_id.tsv nao encontrado\r\n");
            return TRUE;
        }
        log_wpath("TSV: ", tsv_path, "\r\n");

        if (!load_tsv(tsv_path)) {
            log_str("ERRO: falha ao carregar override_id.tsv\r\n");
            return TRUE;
        }
        log_kv_u64("Linhas TSV lidas: ", g_line_count, "\r\n");
        log_kv_u64("Entradas ativas (hashes unicos): ", g_entry_count, "\r\n");

        uintptr_t base = find_game_image();
        if (!base) {
            log_str("AVISO: imagem do jogo (1.0.2.1) nao encontrada neste processo\r\n");
            return TRUE;
        }
        log_kv_hex("Imagem do jogo encontrada em ", base, "\r\n");

        if (install_hooks(base)) {
            g_hooks_installed = TRUE;
            log_str("Hooks instalados com sucesso (0x0375D280 + 0x00C3F5D0)\r\n");
        } else {
            log_str("ERRO: falha ao instalar hooks de texto\r\n");
        }
    } else if (fdwReason == DLL_PROCESS_DETACH) {
        if (g_hooks_installed) {
            log_kv_u64("Resumo GetTextByHash hits: ", (uint64_t)g_hits_get, "\r\n");
            log_kv_u64("Resumo FindTextEntryLocked hits: ", (uint64_t)g_hits_find, "\r\n");
        }
        if (lpvReserved == NULL && !g_hooks_installed) {
            if (g_table) { VirtualFree(g_table, 0, MEM_RELEASE); g_table = NULL; }
            if (g_tsv_buf) { VirtualFree(g_tsv_buf, 0, MEM_RELEASE); g_tsv_buf = NULL; }
        }
        if (g_log_cs_init) {
            DeleteCriticalSection(&g_log_cs);
            g_log_cs_init = FALSE;
        }
    }
    return TRUE;
}
