// Windows metrics for Device Monitor (Blood). Compiled by Blood when building for Windows.
// Every function takes plain arrays so Blood can call it through an extern service.
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif
#ifndef WINVER
#define WINVER 0x0601
#endif
#include <winsock2.h>
#include <windows.h>
#include <shellapi.h>
#include <math.h>
#include <psapi.h>
#include <iphlpapi.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void dm_utf8(const wchar_t *w, char *out, int cap) {
    if (cap <= 0) return;
    int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, out, cap, NULL, NULL);
    if (n <= 0) out[0] = 0;
    else out[cap - 1] = 0;
}

static int dm_reg_str(const wchar_t *sub, const wchar_t *name, char *out, int cap) {
    wchar_t buf[512];
    DWORD sz = sizeof(buf);
    if (RegGetValueW(HKEY_LOCAL_MACHINE, sub, name, RRF_RT_REG_SZ, NULL, buf, &sz) != ERROR_SUCCESS) {
        if (cap > 0) out[0] = 0;
        return 0;
    }
    dm_utf8(buf, out, cap);
    return (int)strlen(out);
}

// out = [idle, kernel, user] in 100 ns units. Kernel includes idle.
int dm_win_cpu_times(uint64_t *out, uint64_t cap) {
    if (!out || cap < 3) return 0;
    FILETIME idle, kernel, user;
    if (!GetSystemTimes(&idle, &kernel, &user)) return 0;
    out[0] = ((uint64_t)idle.dwHighDateTime << 32) | idle.dwLowDateTime;
    out[1] = ((uint64_t)kernel.dwHighDateTime << 32) | kernel.dwLowDateTime;
    out[2] = ((uint64_t)user.dwHighDateTime << 32) | user.dwLowDateTime;
    return 3;
}

typedef struct {
    LARGE_INTEGER IdleTime;
    LARGE_INTEGER KernelTime;
    LARGE_INTEGER UserTime;
    LARGE_INTEGER DpcTime;
    LARGE_INTEGER InterruptTime;
    ULONG InterruptCount;
} DM_SPI;

typedef LONG (WINAPI *DM_NtQSI)(ULONG, PVOID, ULONG, PULONG);

// out = [idle, kernel, user] per core; returns the number of cores.
int dm_win_cpu_cores(uint64_t *out, uint64_t cap) {
    if (!out || cap < 3) return 0;
    HMODULE nt = GetModuleHandleW(L"ntdll.dll");
    if (!nt) return 0;
    DM_NtQSI q = (DM_NtQSI)(void *)GetProcAddress(nt, "NtQuerySystemInformation");
    if (!q) return 0;
    ULONG size = 0;
    q(8, NULL, 0, &size);
    if (size == 0) return 0;
    unsigned char *buf = (unsigned char *)malloc(size);
    if (!buf) return 0;
    ULONG ret = 0;
    LONG st = q(8, buf, size, &ret);
    if (st != 0) { free(buf); return 0; }
    int n = (int)(size / sizeof(DM_SPI));
    int max = (int)(cap / 3);
    if (n > max) n = max;
    DM_SPI *p = (DM_SPI *)buf;
    for (int i = 0; i < n; i++) {
        out[i * 3 + 0] = (uint64_t)p[i].IdleTime.QuadPart;
        out[i * 3 + 1] = (uint64_t)p[i].KernelTime.QuadPart;
        out[i * 3 + 2] = (uint64_t)p[i].UserTime.QuadPart;
    }
    free(buf);
    return n;
}

// out = [total_phys, avail_phys].
int dm_win_mem(uint64_t *out, uint64_t cap) {
    if (!out || cap < 2) return 0;
    MEMORYSTATUSEX ms;
    ms.dwLength = sizeof(ms);
    if (!GlobalMemoryStatusEx(&ms)) return 0;
    out[0] = ms.ullTotalPhys;
    out[1] = ms.ullAvailPhys;
    return 2;
}

uint64_t dm_win_uptime_ms(void) {
    return (uint64_t)GetTickCount64();
}

int dm_win_hostname(uint8_t *out, uint64_t cap) {
    wchar_t buf[256];
    DWORD n = 256;
    if (!GetComputerNameW(buf, &n)) { if (cap > 0) out[0] = 0; return 0; }
    dm_utf8(buf, (char *)out, (int)cap);
    return (int)strlen((char *)out);
}

int dm_win_cpu_name(uint8_t *out, uint64_t cap) {
    return dm_reg_str(L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0", L"ProcessorNameString", (char *)out, (int)cap);
}

int dm_win_os_name(uint8_t *out, uint64_t cap) {
    const wchar_t *sub = L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion";
    char product[256];
    char build[64];
    char disp[64];
    dm_reg_str(sub, L"ProductName", product, sizeof(product));
    dm_reg_str(sub, L"CurrentBuildNumber", build, sizeof(build));
    dm_reg_str(sub, L"DisplayVersion", disp, sizeof(disp));
    char name[320];
    int b = atoi(build);
    if (b >= 22000) {
        const char *p = strstr(product, "Windows 10");
        if (p) snprintf(name, sizeof(name), "%.*sWindows 11%s", (int)(p - product), product, p + 10);
        else snprintf(name, sizeof(name), "%s", product);
    } else {
        snprintf(name, sizeof(name), "%s", product);
    }
    if (disp[0]) snprintf((char *)out, (size_t)cap, "%s %s", name, disp);
    else snprintf((char *)out, (size_t)cap, "%s", name);
    return (int)strlen((char *)out);
}

// names: 16 bytes per disk ("C:"); sizes: [total, used] per disk. Returns disk count.
int dm_win_disks(uint8_t *names, uint64_t names_len, uint64_t *sizes, uint64_t sizes_len) {
    if (!names || !sizes || sizes_len < 2) return 0;
    int max_disks = (int)(sizes_len / 2);
    int stride = max_disks > 0 ? (int)(names_len / (uint64_t)max_disks) : 0;
    if (stride < 4) return 0;
    wchar_t drives[512];
    DWORD n = GetLogicalDriveStringsW(511, drives);
    if (n == 0) return 0;
    int count = 0;
    wchar_t *p = drives;
    while (*p && count < max_disks) {
        UINT type = GetDriveTypeW(p);
        if (type == DRIVE_FIXED || type == DRIVE_REMOVABLE) {
            ULARGE_INTEGER total, freeb, avail;
            if (GetDiskFreeSpaceExW(p, &avail, &total, &freeb) && total.QuadPart > 0) {
                wchar_t nm[8];
                int k = 0;
                while (p[k] && p[k] != L'\\' && k < 7) { nm[k] = p[k]; k++; }
                nm[k] = 0;
                char *dst = (char *)(names + (uint64_t)count * (uint64_t)stride);
                dm_utf8(nm, dst, stride);
                sizes[count * 2 + 0] = total.QuadPart;
                sizes[count * 2 + 1] = total.QuadPart - avail.QuadPart;
                count++;
            }
        }
        p += wcslen(p) + 1;
    }
    return count;
}

// out = [rx_bytes, tx_bytes] over non-loopback interfaces that are up.
// Uses GetIfTable (32-bit counters) because netioapi.h is not in this SDK.
int dm_win_net(uint64_t *out, uint64_t cap) {
    if (!out || cap < 2) return 0;
    DWORD size = 0;
    if (GetIfTable(NULL, &size, FALSE) != ERROR_INSUFFICIENT_BUFFER || size == 0) return 0;
    MIB_IFTABLE *t = (MIB_IFTABLE *)malloc(size);
    if (!t) return 0;
    if (GetIfTable(t, &size, FALSE) != NO_ERROR) { free(t); return 0; }
    uint64_t rx = 0, tx = 0;
    for (DWORD i = 0; i < t->dwNumEntries; i++) {
        MIB_IFROW *r = &t->table[i];
        if (r->dwType == IF_TYPE_SOFTWARE_LOOPBACK) continue;
        if (r->dwOperStatus != 4 && r->dwOperStatus != 5) continue;
        rx += (uint64_t)r->dwInOctets;
        tx += (uint64_t)r->dwOutOctets;
    }
    free(t);
    out[0] = rx;
    out[1] = tx;
    return 2;
}

// names: stride bytes per process (basename, UTF-8); rows: [pid, mem_bytes, cpu_100ns] per process.
int dm_win_procs(uint8_t *names, uint64_t names_len, uint64_t *rows, uint64_t rows_len) {
    if (!names || !rows || rows_len < 3) return 0;
    int max_procs = (int)(rows_len / 3);
    int stride = max_procs > 0 ? (int)(names_len / (uint64_t)max_procs) : 0;
    if (stride < 16) return 0;
    DWORD pids[2048];
    DWORD needed = 0;
    if (!EnumProcesses(pids, sizeof(pids), &needed)) return 0;
    int count = (int)(needed / sizeof(DWORD));
    int out_n = 0;
    for (int i = 0; i < count && out_n < max_procs; i++) {
        DWORD pid = pids[i];
        if (pid == 0) continue;
        HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_VM_READ, FALSE, pid);
        if (!h) h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
        if (!h) continue;
        PROCESS_MEMORY_COUNTERS pmc;
        pmc.cb = sizeof(pmc);
        uint64_t mem = 0;
        if (GetProcessMemoryInfo(h, &pmc, sizeof(pmc))) mem = (uint64_t)pmc.WorkingSetSize;
        FILETIME c, e, k, u;
        uint64_t cpu = 0;
        if (GetProcessTimes(h, &c, &e, &k, &u)) {
            cpu = (((uint64_t)k.dwHighDateTime << 32) | k.dwLowDateTime)
                + (((uint64_t)u.dwHighDateTime << 32) | u.dwLowDateTime);
        }
        wchar_t path[512];
        DWORD psz = 512;
        char name[128];
        name[0] = 0;
        if (QueryFullProcessImageNameW(h, 0, path, &psz)) {
            wchar_t *base = path;
            for (wchar_t *q = path; *q; q++) if (*q == L'\\') base = q + 1;
            dm_utf8(base, name, sizeof(name));
        }
        CloseHandle(h);
        if (!name[0]) continue;
        char *dst = (char *)(names + (uint64_t)out_n * (uint64_t)stride);
        strncpy(dst, name, (size_t)stride - 1);
        dst[stride - 1] = 0;
        if (stride > 64) {
            char full[512];
            full[0] = 0;
            if (path[0]) dm_utf8(path, full, sizeof(full));
            strncpy(dst + 64, full, (size_t)stride - 65);
            dst[stride - 1] = 0;
        }
        rows[out_n * 3 + 0] = (uint64_t)pid;
        rows[out_n * 3 + 1] = mem;
        rows[out_n * 3 + 2] = cpu;
        out_n++;
    }
    return out_n;
}

int dm_win_laptop(void) {
    SYSTEM_POWER_STATUS sps;
    if (GetSystemPowerStatus(&sps) && sps.BatteryFlag != 128) return 1;
    return 0;
}

// ---- GPUs: NVML (usage, memory, power, fan, clocks, processes) + NVAPI (hot spot, memory junction) ----
#include <winioctl.h>

#define DM_NONE 0xFFFFFFFFFFFFFFFFull

typedef int (*DM_NVML_INIT)(void);
typedef int (*DM_NVML_COUNT)(unsigned int *);
typedef int (*DM_NVML_HANDLE)(unsigned int, void **);
typedef int (*DM_NVML_NAME)(void *, char *, unsigned int);
typedef struct { unsigned int gpu; unsigned int memory; } DM_NVML_UTIL_T;
typedef int (*DM_NVML_UTIL)(void *, DM_NVML_UTIL_T *);
typedef int (*DM_NVML_TEMP)(void *, int, unsigned int *);
typedef int (*DM_NVML_U32)(void *, unsigned int *);
typedef int (*DM_NVML_CLOCK)(void *, int, unsigned int *);
typedef struct { unsigned long long total, free, used; } DM_NVML_MEM;
typedef int (*DM_NVML_MEMINFO)(void *, DM_NVML_MEM *);
typedef struct { unsigned int pid; unsigned int pad; unsigned long long usedGpuMemory; unsigned int gpuInstanceId; unsigned int computeInstanceId; } DM_NVML_PROC;
typedef int (*DM_NVML_PROCS)(void *, unsigned int *, DM_NVML_PROC *);

typedef struct {
    HMODULE lib;
    int init_ok;
    void *p_init;
    DM_NVML_COUNT count;
    DM_NVML_HANDLE handle;
    DM_NVML_NAME name;
    DM_NVML_UTIL util;
    DM_NVML_TEMP temp;
    DM_NVML_U32 power;
    DM_NVML_U32 power_limit;
    DM_NVML_U32 fan;
    DM_NVML_CLOCK clock;
    DM_NVML_MEMINFO meminfo;
    DM_NVML_PROCS procs;
    int ok;
    int tried;
} DM_NVML;

static DM_NVML g_nvml;

static void dm_nvml_load(void) {
    if (g_nvml.tried) return;
    g_nvml.tried = 1;
    HMODULE lib = LoadLibraryW(L"nvml.dll");
    if (!lib) return;
    g_nvml.lib = lib;
    g_nvml.p_init = (void *)GetProcAddress(lib, "nvmlInit_v2");
    g_nvml.count = (DM_NVML_COUNT)(void *)GetProcAddress(lib, "nvmlDeviceGetCount_v2");
    g_nvml.handle = (DM_NVML_HANDLE)(void *)GetProcAddress(lib, "nvmlDeviceGetHandleByIndex_v2");
    g_nvml.name = (DM_NVML_NAME)(void *)GetProcAddress(lib, "nvmlDeviceGetName");
    g_nvml.util = (DM_NVML_UTIL)(void *)GetProcAddress(lib, "nvmlDeviceGetUtilizationRates");
    g_nvml.temp = (DM_NVML_TEMP)(void *)GetProcAddress(lib, "nvmlDeviceGetTemperature");
    g_nvml.power = (DM_NVML_U32)(void *)GetProcAddress(lib, "nvmlDeviceGetPowerUsage");
    g_nvml.power_limit = (DM_NVML_U32)(void *)GetProcAddress(lib, "nvmlDeviceGetPowerManagementLimit");
    g_nvml.fan = (DM_NVML_U32)(void *)GetProcAddress(lib, "nvmlDeviceGetFanSpeed");
    g_nvml.clock = (DM_NVML_CLOCK)(void *)GetProcAddress(lib, "nvmlDeviceGetClockInfo");
    g_nvml.meminfo = (DM_NVML_MEMINFO)(void *)GetProcAddress(lib, "nvmlDeviceGetMemoryInfo");
    g_nvml.procs = (DM_NVML_PROCS)(void *)GetProcAddress(lib, "nvmlDeviceGetGraphicsRunningProcesses_v2");
    if (!g_nvml.procs) g_nvml.procs = (DM_NVML_PROCS)(void *)GetProcAddress(lib, "nvmlDeviceGetGraphicsRunningProcesses");
    if (!g_nvml.p_init || !g_nvml.count || !g_nvml.handle) return;
    DM_NVML_INIT init = (DM_NVML_INIT)g_nvml.p_init;
    if (init() != 0) return;
    g_nvml.ok = 1;
}

// ---- NVAPI: hot spot and memory junction ----
typedef void *(*DM_NVAPI_QUERY)(unsigned int);
typedef struct { unsigned int version; unsigned int mask; int reserved[8]; int temps[32]; } DM_NVAPI_THERMAL;
typedef int (*DM_NVAPI_GET_THERMAL)(void *, DM_NVAPI_THERMAL *);
typedef int (*DM_NVAPI_ENUM)(void **, unsigned int *);

static HMODULE g_nvapi_lib;
static int g_nvapi_tried;
static int g_nvapi_ok;
static DM_NVAPI_GET_THERMAL g_nvapi_get;
static void *g_nvapi_handles[64];
static unsigned int g_nvapi_mask[64];
static unsigned int g_nvapi_count;

static int dm_nvapi_reading(DM_NVAPI_THERMAL *d, int index, float *out) {
    int raw = d->temps[index];
    if (raw == 0) return 0;
    float c = (float)raw / 256.0f;
    if (c < 5.0f || c > 130.0f) return 0;
    *out = c;
    return 1;
}

static void dm_nvapi_load(void) {
    if (g_nvapi_tried) return;
    g_nvapi_tried = 1;
    g_nvapi_lib = LoadLibraryW(L"nvapi64.dll");
    if (!g_nvapi_lib) return;
    DM_NVAPI_QUERY query = (DM_NVAPI_QUERY)(void *)GetProcAddress(g_nvapi_lib, "nvapi_QueryInterface");
    if (!query) return;
    DM_NVML_INIT init = (DM_NVML_INIT)query(0x0150E828);
    if (!init || init() != 0) return;
    g_nvapi_get = (DM_NVAPI_GET_THERMAL)query(0x65FE3AAD);
    DM_NVAPI_ENUM list = (DM_NVAPI_ENUM)query(0xE5AC921F);
    if (!g_nvapi_get || !list) return;
    unsigned int count = 0;
    if (list(g_nvapi_handles, &count) != 0 || count == 0) return;
    if (count > 64) count = 64;
    for (unsigned int i = 0; i < count; i++) {
        unsigned int mask = 0;
        for (int bit = 0; bit < 32; bit++) {
            DM_NVAPI_THERMAL data;
            memset(&data, 0, sizeof(data));
            data.version = 0x200A8u;
            data.mask = 1u << bit;
            if (g_nvapi_get(g_nvapi_handles[i], &data) != 0) break;
            mask |= 1u << bit;
        }
        g_nvapi_mask[i] = mask;
    }
    g_nvapi_count = count;
    g_nvapi_ok = 1;
}

static int dm_nvapi_thermal(unsigned int index, const char *name, float *hotspot, float *mem) {
    if (!g_nvapi_ok || index >= g_nvapi_count || g_nvapi_mask[index] == 0) return 0;
    DM_NVAPI_THERMAL data;
    memset(&data, 0, sizeof(data));
    data.version = 0x200A8u;
    data.mask = g_nvapi_mask[index];
    if (g_nvapi_get(g_nvapi_handles[index], &data) != 0) return 0;
    char up[96];
    int n = 0;
    for (; name[n] && n < 95; n++) {
        char ch = name[n];
        up[n] = (ch >= 'a' && ch <= 'z') ? (char)(ch - 32) : ch;
    }
    up[n] = 0;
    int got = 0;
    float v = 0.0f;
    if (strstr(up, "RTX 50")) {
        if (dm_nvapi_reading(&data, 2, &v) && mem) { *mem = v; got = 1; }
    } else if (strstr(up, "RTX 40")) {
        if (dm_nvapi_reading(&data, 1, &v) && hotspot) { *hotspot = v; got = 1; }
        if (dm_nvapi_reading(&data, 7, &v) && mem) { *mem = v; got = 1; }
    } else if (strstr(up, "RTX") || strstr(up, "GTX 16")) {
        if (dm_nvapi_reading(&data, 1, &v) && hotspot) { *hotspot = v; got = 1; }
        if (dm_nvapi_reading(&data, 9, &v) && mem) { *mem = v; got = 1; }
    }
    return got;
}

// names: stride bytes per GPU; rows: 10 u64 per GPU:
// [usage*100, temp_core*100, temp_hotspot*100, temp_mem*100, mem_used, mem_total, power_mw, power_limit_mw, fan, clock_mhz]
int dm_win_gpus(uint8_t *names, uint64_t names_len, uint64_t *rows, uint64_t rows_len) {
    if (!names || !rows || rows_len < 10) return 0;
    dm_nvml_load();
    dm_nvapi_load();
    if (!g_nvml.ok) return 0;
    unsigned int count = 0;
    if (g_nvml.count(&count) != 0) return 0;
    int max = (int)(rows_len / 10);
    if (max > (int)(names_len / 8)) max = (int)(names_len / 8);
    if ((int)count > max) count = (unsigned int)max;
    int stride = (int)(names_len / (uint64_t)count);
    int out_n = 0;
    for (unsigned int i = 0; i < count; i++) {
        void *dev = NULL;
        if (g_nvml.handle(i, &dev) != 0 || !dev) continue;
        char name[128];
        name[0] = 0;
        if (g_nvml.name) g_nvml.name(dev, name, sizeof(name));
        if (!name[0]) snprintf(name, sizeof(name), "NVIDIA GPU");
        const char *nm = name;
        if (strncmp(nm, "NVIDIA ", 7) == 0) nm += 7;
        uint64_t *r = rows + (uint64_t)out_n * 10;
        for (int k = 0; k < 10; k++) r[k] = DM_NONE;
        DM_NVML_UTIL_T u;
        if (g_nvml.util && g_nvml.util(dev, &u) == 0) r[0] = (uint64_t)u.gpu * 100ull;
        unsigned int t = 0;
        if (g_nvml.temp && g_nvml.temp(dev, 0, &t) == 0) r[1] = (uint64_t)t * 100ull;
        float hot = 0.0f, memt = 0.0f;
        if (dm_nvapi_thermal(i, nm, &hot, &memt)) {
            if (hot > 0.0f) r[2] = (uint64_t)(hot * 100.0f);
            if (memt > 0.0f) r[3] = (uint64_t)(memt * 100.0f);
        }
        DM_NVML_MEM m;
        if (g_nvml.meminfo && g_nvml.meminfo(dev, &m) == 0) { r[4] = m.used; r[5] = m.total; }
        unsigned int w = 0;
        if (g_nvml.power && g_nvml.power(dev, &w) == 0) r[6] = w;
        if (g_nvml.power_limit && g_nvml.power_limit(dev, &w) == 0) r[7] = w;
        if (g_nvml.fan && g_nvml.fan(dev, &w) == 0) r[8] = w;
        if (g_nvml.clock && g_nvml.clock(dev, 0, &w) == 0) r[9] = w;
        char *dst = (char *)(names + (uint64_t)out_n * (uint64_t)stride);
        int j = 0;
        for (; nm[j] && j < stride - 1; j++) dst[j] = nm[j];
        dst[j] = 0;
        out_n++;
    }
    return out_n;
}

// pids/bytes: up to cap entries; the max dedicated GPU memory per pid across cards.
int dm_win_gpu_procs(uint64_t *pids, uint64_t pids_len, uint64_t *bytes, uint64_t bytes_len) {
    if (!pids || !bytes || pids_len == 0 || bytes_len == 0) return 0;
    uint64_t cap = pids_len < bytes_len ? pids_len : bytes_len;
    dm_nvml_load();
    if (!g_nvml.ok || !g_nvml.procs) return 0;
    unsigned int count = 0;
    if (g_nvml.count(&count) != 0) return 0;
    static DM_NVML_PROC buf[512];
    int out_n = 0;
    for (unsigned int i = 0; i < count; i++) {
        void *dev = NULL;
        if (g_nvml.handle(i, &dev) != 0 || !dev) continue;
        unsigned int n = 512;
        if (g_nvml.procs(dev, &n, buf) != 0) continue;
        if (n > 512) n = 512;
        for (unsigned int k = 0; k < n; k++) {
            unsigned long long b = buf[k].usedGpuMemory;
            // NVML reports NVML_VALUE_NOT_AVAILABLE (unsigned -1, 64-bit) on WDDM.
            if (b == 0 || b == 0xFFFFFFFFFFFFFFFFull) continue;
            unsigned long long pid = buf[k].pid;
            int found = -1;
            for (int j = 0; j < out_n; j++) if (pids[j] == pid) { found = j; break; }
            if (found >= 0) { if (b > bytes[found]) bytes[found] = b; }
            else if ((uint64_t)out_n < cap) { pids[out_n] = pid; bytes[out_n] = b; out_n++; }
        }
    }
    return out_n;
}

// Cumulative bytes read/written across physical drives, via IOCTL_DISK_PERFORMANCE.
int dm_win_diskio(uint64_t *out, uint64_t cap) {
    if (!out || cap < 2) return 0;
    uint64_t rd = 0, wr = 0;
    int any = 0;
    for (int i = 0; i < 32; i++) {
        wchar_t path[48];
        swprintf(path, 48, L"\\\\.\\PhysicalDrive%d", i);
        HANDLE h = CreateFileW(path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
        if (h == INVALID_HANDLE_VALUE) continue;
        DISK_PERFORMANCE dp;
        DWORD got = 0;
        if (DeviceIoControl(h, IOCTL_DISK_PERFORMANCE, NULL, 0, &dp, sizeof(dp), &got, NULL)) {
            rd += (uint64_t)dp.BytesRead.QuadPart;
            wr += (uint64_t)dp.BytesWritten.QuadPart;
            any = 1;
        }
        CloseHandle(h);
    }
    out[0] = rd;
    out[1] = wr;
    return any ? 2 : 0;
}

uint64_t dm_win_clock_mhz(void) {
    DWORD mhz = 0;
    DWORD sz = sizeof(mhz);
    if (RegGetValueW(HKEY_LOCAL_MACHINE, L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0", L"~MHz", RRF_RT_REG_DWORD, NULL, &mhz, &sz) == ERROR_SUCCESS) {
        return (uint64_t)mhz;
    }
    return 0;
}

// UTF-8 text to the Windows clipboard as CF_UNICODETEXT. Returns 1 on success.
int dm_win_clipboard(const uint8_t *text, uint64_t len) {
    if (!text) return 0;
    int wlen = MultiByteToWideChar(CP_UTF8, 0, (const char *)text, (int)len, NULL, 0);
    if (wlen <= 0) return 0;
    HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, ((size_t)wlen + 1u) * sizeof(wchar_t));
    if (!h) return 0;
    wchar_t *p = (wchar_t *)GlobalLock(h);
    if (!p) { GlobalFree(h); return 0; }
    MultiByteToWideChar(CP_UTF8, 0, (const char *)text, (int)len, p, wlen);
    p[wlen] = 0;
    GlobalUnlock(h);
    if (!OpenClipboard(NULL)) { GlobalFree(h); return 0; }
    EmptyClipboard();
    if (!SetClipboardData(CF_UNICODETEXT, h)) { CloseClipboard(); GlobalFree(h); return 0; }
    CloseClipboard();
    return 1;
}

/* ---------- SSH child processes (non-blocking) ---------------------------- */
// ssh runs with piped stdout/stderr and no console window; the widget polls it
// from its frame loop so a slow or unreachable host never freezes the window.

#define DM_SSH_MAX 8

typedef struct {
    int used;
    HANDLE proc;
    HANDLE out_r;
    HANDLE err_r;
    int exited;
    unsigned long exit_code;
    char *out;
    uint64_t out_len;
    uint64_t out_cap;
    char *err;
    uint64_t err_len;
    uint64_t err_cap;
} DmSshJob;

static DmSshJob g_ssh[DM_SSH_MAX];
static char g_ssh_last_err[512] = "";

static void dm_ssh_append(char **buf, uint64_t *len, uint64_t *cap, const char *data, DWORD n) {
    if (n == 0) return;
    if (*len + (uint64_t)n + 1u > *cap) {
        uint64_t nc = *cap ? *cap : 512u;
        while (nc < *len + (uint64_t)n + 1u) nc *= 2u;
        char *nb = (char *)realloc(*buf, (size_t)nc);
        if (!nb) return;
        *buf = nb;
        *cap = nc;
    }
    memcpy(*buf + *len, data, (size_t)n);
    *len += (uint64_t)n;
    (*buf)[*len] = 0;
}

static void dm_ssh_drain_one(HANDLE *h, char **buf, uint64_t *len, uint64_t *cap) {
    char tmp[8192];
    while (*h != INVALID_HANDLE_VALUE) {
        DWORD avail = 0;
        if (!PeekNamedPipe(*h, NULL, 0, NULL, &avail, NULL)) {
            CloseHandle(*h);
            *h = INVALID_HANDLE_VALUE;
            break;
        }
        if (avail == 0) break;
        DWORD want = avail > (DWORD)sizeof(tmp) ? (DWORD)sizeof(tmp) : avail;
        DWORD got = 0;
        if (!ReadFile(*h, tmp, want, &got, NULL) || got == 0) {
            CloseHandle(*h);
            *h = INVALID_HANDLE_VALUE;
            break;
        }
        dm_ssh_append(buf, len, cap, tmp, got);
    }
}

static void dm_ssh_drain(DmSshJob *j) {
    dm_ssh_drain_one(&j->out_r, &j->out, &j->out_len, &j->out_cap);
    dm_ssh_drain_one(&j->err_r, &j->err, &j->err_len, &j->err_cap);
}

static DmSshJob *dm_ssh_slot(int id) {
    if (id < 0 || id >= DM_SSH_MAX || !g_ssh[id].used) return NULL;
    return &g_ssh[id];
}

static void dm_ssh_set_last_err(DWORD code) {
    wchar_t wbuf[400];
    DWORD n = FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, NULL, code, 0, wbuf, 400, NULL);
    if (n > 0) {
        while (n > 0 && (wbuf[n - 1] == L'\r' || wbuf[n - 1] == L'\n' || wbuf[n - 1] == L' ' || wbuf[n - 1] == L'\t')) n--;
        wbuf[n] = 0;
    }
    char utf[400];
    if (n > 0) dm_utf8(wbuf, utf, (int)sizeof(utf)); else utf[0] = 0;
    snprintf(g_ssh_last_err, sizeof(g_ssh_last_err), "%s (os error %lu)", utf, (unsigned long)code);
}

static void dm_ssh_append_w(wchar_t *dst, size_t *pos, size_t cap, const wchar_t *s) {
    for (const wchar_t *p = s; *p && *pos + 1u < cap; ++p) dst[(*pos)++] = *p;
}

static void dm_ssh_quote(wchar_t *dst, size_t *pos, size_t cap, const wchar_t *arg) {
    int need = (*arg == 0);
    for (const wchar_t *p = arg; *p; ++p) {
        if (*p == L' ' || *p == L'\t' || *p == L'"') { need = 1; break; }
    }
    if (!need) {
        dm_ssh_append_w(dst, pos, cap, arg);
        return;
    }
    if (*pos + 1u < cap) dst[(*pos)++] = L'"';
    size_t bs = 0;
    for (const wchar_t *p = arg; *p; ++p) {
        if (*p == L'\\') { bs++; continue; }
        if (*p == L'"') {
            for (size_t i = 0; i < bs * 2u + 1u && *pos + 1u < cap; ++i) dst[(*pos)++] = L'\\';
            if (*pos + 1u < cap) dst[(*pos)++] = L'"';
            bs = 0;
            continue;
        }
        for (size_t i = 0; i < bs && *pos + 1u < cap; ++i) dst[(*pos)++] = L'\\';
        bs = 0;
        if (*pos + 1u < cap) dst[(*pos)++] = *p;
    }
    for (size_t i = 0; i < bs * 2u && *pos + 1u < cap; ++i) dst[(*pos)++] = L'\\';
    if (*pos + 1u < cap) dst[(*pos)++] = L'"';
}

// Starts `ssh -o BatchMode=yes -o StrictHostKeyChecking=accept-new -o ConnectTimeout=6 [-p port] target command`
// hidden, with stdout and stderr on pipes. Returns the job id or -1 (see dm_win_ssh_last_error).
int32_t dm_win_ssh_start(const uint8_t *target, uint64_t tlen, const uint8_t *cmd, uint64_t clen, int32_t port) {
    int slot = -1;
    for (int i = 0; i < DM_SSH_MAX; i++) { if (!g_ssh[i].used) { slot = i; break; } }
    if (slot < 0) { snprintf(g_ssh_last_err, sizeof(g_ssh_last_err), "too many ssh jobs"); return -1; }
    wchar_t wtarget[1024], wcmd[2048];
    int tn = MultiByteToWideChar(CP_UTF8, 0, (const char *)target, (int)tlen, wtarget, 1023);
    if (tn < 0) tn = 0;
    wtarget[tn] = 0;
    int cn = MultiByteToWideChar(CP_UTF8, 0, (const char *)cmd, (int)clen, wcmd, 2047);
    if (cn < 0) cn = 0;
    wcmd[cn] = 0;

    wchar_t line[8192];
    size_t pos = 0;
    dm_ssh_append_w(line, &pos, 8192u, L"ssh -o BatchMode=yes -o StrictHostKeyChecking=accept-new -o ConnectTimeout=6");
    if (port > 0) {
        wchar_t pbuf[24];
        _snwprintf(pbuf, 23, L"%d", (int)port);
        pbuf[23] = 0;
        dm_ssh_append_w(line, &pos, 8192u, L" -p ");
        dm_ssh_append_w(line, &pos, 8192u, pbuf);
    }
    dm_ssh_append_w(line, &pos, 8192u, L" ");
    dm_ssh_quote(line, &pos, 8192u, wtarget);
    dm_ssh_append_w(line, &pos, 8192u, L" ");
    dm_ssh_quote(line, &pos, 8192u, wcmd);
    line[pos] = 0;

    SECURITY_ATTRIBUTES sa;
    ZeroMemory(&sa, sizeof(sa));
    sa.nLength = (DWORD)sizeof(sa);
    sa.bInheritHandle = TRUE;
    HANDLE out_r = INVALID_HANDLE_VALUE, out_w = INVALID_HANDLE_VALUE;
    HANDLE err_r = INVALID_HANDLE_VALUE, err_w = INVALID_HANDLE_VALUE;
    if (!CreatePipe(&out_r, &out_w, &sa, 0)) { dm_ssh_set_last_err(GetLastError()); return -1; }
    SetHandleInformation(out_r, HANDLE_FLAG_INHERIT, 0);
    if (!CreatePipe(&err_r, &err_w, &sa, 0)) {
        DWORD e = GetLastError();
        CloseHandle(out_r);
        CloseHandle(out_w);
        dm_ssh_set_last_err(e);
        return -1;
    }
    SetHandleInformation(err_r, HANDLE_FLAG_INHERIT, 0);
    HANDLE nul = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, NULL);

    STARTUPINFOW si;
    ZeroMemory(&si, sizeof(si));
    si.cb = (DWORD)sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    si.hStdInput = nul;
    si.hStdOutput = out_w;
    si.hStdError = err_w;
    PROCESS_INFORMATION pi;
    ZeroMemory(&pi, sizeof(pi));
    BOOL ok = CreateProcessW(NULL, line, NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi);
    DWORD cerr = ok ? 0u : GetLastError();
    CloseHandle(out_w);
    CloseHandle(err_w);
    if (nul != INVALID_HANDLE_VALUE) CloseHandle(nul);
    if (!ok) {
        CloseHandle(out_r);
        CloseHandle(err_r);
        dm_ssh_set_last_err(cerr);
        return -1;
    }
    CloseHandle(pi.hThread);
    DmSshJob *j = &g_ssh[slot];
    ZeroMemory(j, sizeof(*j));
    j->used = 1;
    j->proc = pi.hProcess;
    j->out_r = out_r;
    j->err_r = err_r;
    return (int32_t)slot;
}

// Reads what the child wrote so far. Returns 0 while it runs, 1 once it exited, -1 for a bad id.
int32_t dm_win_ssh_pump(int32_t id) {
    DmSshJob *j = dm_ssh_slot(id);
    if (!j) return -1;
    dm_ssh_drain(j);
    if (!j->exited) {
        if (WaitForSingleObject(j->proc, 0) == WAIT_OBJECT_0) {
            j->exited = 1;
            DWORD code = 0;
            GetExitCodeProcess(j->proc, &code);
            j->exit_code = (unsigned long)code;
        }
    }
    if (j->exited) {
        dm_ssh_drain(j);
        return 1;
    }
    return 0;
}

uint64_t dm_win_ssh_out_len(int32_t id) { DmSshJob *j = dm_ssh_slot(id); return j ? j->out_len : 0u; }
uint64_t dm_win_ssh_err_len(int32_t id) { DmSshJob *j = dm_ssh_slot(id); return j ? j->err_len : 0u; }

uint64_t dm_win_ssh_out_copy(int32_t id, uint8_t *out, uint64_t cap) {
    DmSshJob *j = dm_ssh_slot(id);
    if (!j || !out) return 0u;
    uint64_t n = j->out_len < cap ? j->out_len : cap;
    if (n) memcpy(out, j->out, (size_t)n);
    return n;
}

uint64_t dm_win_ssh_err_copy(int32_t id, uint8_t *out, uint64_t cap) {
    DmSshJob *j = dm_ssh_slot(id);
    if (!j || !out) return 0u;
    uint64_t n = j->err_len < cap ? j->err_len : cap;
    if (n) memcpy(out, j->err, (size_t)n);
    return n;
}

// Ends the child if it still runs, frees its buffers and releases the slot.
void dm_win_ssh_close(int32_t id) {
    DmSshJob *j = dm_ssh_slot(id);
    if (!j) return;
    if (j->proc) {
        if (!j->exited) {
            TerminateProcess(j->proc, 1);
            WaitForSingleObject(j->proc, 1000);
        }
        CloseHandle(j->proc);
    }
    if (j->out_r != INVALID_HANDLE_VALUE) CloseHandle(j->out_r);
    if (j->err_r != INVALID_HANDLE_VALUE) CloseHandle(j->err_r);
    free(j->out);
    free(j->err);
    ZeroMemory(j, sizeof(*j));
    j->out_r = INVALID_HANDLE_VALUE;
    j->err_r = INVALID_HANDLE_VALUE;
}

int32_t dm_win_ssh_last_error(uint8_t *out, uint64_t cap) {
    if (!out || cap == 0u) return 0;
    uint64_t n = strlen(g_ssh_last_err);
    if (n >= cap) n = cap - 1u;
    memcpy(out, g_ssh_last_err, (size_t)n);
    out[n] = 0;
    return (int32_t)n;
}

/* ---------- Notification-area icon (tray), LLM switch, single instance ------ */
// The tray icon lives on its own thread with a hidden window and its own
// message loop; clicks post a small action code that the frame loop polls.

static HWND dm_main_window(void);
static volatile LONG g_tray_action = 0; /* 1 show, 2 hide, 3 toggle llm, 4 quit */
static volatile LONG g_tray_ready = 0;
static wchar_t g_tray_show[128] = L"Show Device Monitor";
static wchar_t g_tray_hide[128] = L"Hide";
static wchar_t g_tray_llm_start[128] = L"Start local LLM";
static wchar_t g_tray_llm_stop[128] = L"Stop local LLM";
static wchar_t g_tray_quit[128] = L"Quit";
static int g_tray_llm_on = 0;
static HWND g_tray_hwnd = NULL;
static HICON g_tray_icon = NULL;
static HANDLE g_tray_thread = NULL;
static NOTIFYICONDATAW g_tray_nid;
static UINT g_tray_taskbar_msg = 0;
#define DM_TRAY_CB (WM_APP + 71u)
#define DM_TRAY_ID 1u

// Posts a no-op to the widget window so the frame loop leaves its wait at once
// and picks the queued tray action on the next turn.
static void dm_tray_wake(void) {
    HWND m = dm_main_window();
    if (m) PostMessageW(m, WM_NULL, 0u, 0);
}

static void dm_widen(const uint8_t *s, uint64_t len, wchar_t *dst, int cap) {
    if (cap <= 0) return;
    int n = 0;
    if (s && len > 0u) {
        n = MultiByteToWideChar(CP_UTF8, 0, (const char *)s, (int)len, dst, cap - 1);
        if (n < 0) n = 0;
    }
    dst[n] = 0;
}

// 32x32 rounded square with the blue accent ring, drawn heavier so it still
// reads at 16 px in the notification area (same shape as the Rust tray icon).
static HICON dm_make_tray_icon(void) {
    const int size = 32;
    const float center = 16.0f, inner_r = 7.0f, ring_r = 11.0f, ring_half = 2.0f, corner = 5.0f;
    BITMAPV5HEADER bi;
    ZeroMemory(&bi, sizeof(bi));
    bi.bV5Size = (DWORD)sizeof(BITMAPV5HEADER);
    bi.bV5Width = size;
    bi.bV5Height = -size;
    bi.bV5Planes = 1;
    bi.bV5BitCount = 32;
    bi.bV5Compression = BI_BITFIELDS;
    bi.bV5RedMask = 0x00FF0000u;
    bi.bV5GreenMask = 0x0000FF00u;
    bi.bV5BlueMask = 0x000000FFu;
    bi.bV5AlphaMask = 0xFF000000u;
    void *bits = NULL;
    HDC dc = GetDC(NULL);
    HBITMAP color = CreateDIBSection(dc, (BITMAPINFO *)&bi, DIB_RGB_COLORS, &bits, NULL, 0);
    ReleaseDC(NULL, dc);
    if (!color || !bits) return NULL;
    uint8_t *px = (uint8_t *)bits;
    for (int y = 0; y < size; y++) {
        for (int x = 0; x < size; x++) {
            float dx = (float)x - center;
            float dy = (float)y - center;
            float r = sqrtf(dx * dx + dy * dy);
            float ax = fabsf(dx) - (center - corner);
            float ay = fabsf(dy) - (center - corner);
            float qx = ax > 0.0f ? ax : 0.0f;
            float qy = ay > 0.0f ? ay : 0.0f;
            if (sqrtf(qx * qx + qy * qy) > corner) continue;
            uint8_t rr, gg, bb;
            if (fabsf(r - ring_r) < ring_half) { rr = 0x39; gg = 0x87; bb = 0xe5; }
            else if (r < inner_r) { rr = 0x1a; gg = 0x1a; bb = 0x19; }
            else { rr = 0x0d; gg = 0x0d; bb = 0x0d; }
            uint8_t *o = px + ((size_t)y * (size_t)size + (size_t)x) * 4u;
            o[0] = bb; o[1] = gg; o[2] = rr; o[3] = 255u;
        }
    }
    HBITMAP mask = CreateBitmap(size, size, 1, 1, NULL);
    ICONINFO ii;
    ZeroMemory(&ii, sizeof(ii));
    ii.fIcon = TRUE;
    ii.hbmMask = mask;
    ii.hbmColor = color;
    HICON ic = CreateIconIndirect(&ii);
    DeleteObject(color);
    if (mask) DeleteObject(mask);
    return ic;
}

static int dm_tray_add(HWND hwnd) {
    ZeroMemory(&g_tray_nid, sizeof(g_tray_nid));
    g_tray_nid.cbSize = (DWORD)sizeof(NOTIFYICONDATAW);
    g_tray_nid.hWnd = hwnd;
    g_tray_nid.uID = DM_TRAY_ID;
    g_tray_nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    g_tray_nid.uCallbackMessage = DM_TRAY_CB;
    g_tray_nid.hIcon = g_tray_icon;
    wcscpy_s(g_tray_nid.szTip, sizeof(g_tray_nid.szTip) / sizeof(wchar_t), L"Device Monitor");
    if (Shell_NotifyIconW(NIM_ADD, &g_tray_nid)) {
        InterlockedExchange(&g_tray_ready, 1);
        KillTimer(hwnd, 1u);
        return 1;
    }
    SetTimer(hwnd, 1u, 500u, NULL);
    return 0;
}

static void dm_tray_menu(HWND hwnd) {
    HMENU m = CreatePopupMenu();
    if (!m) return;
    AppendMenuW(m, MF_STRING, 1u, g_tray_show);
    AppendMenuW(m, MF_STRING, 2u, g_tray_hide);
    AppendMenuW(m, MF_SEPARATOR, 0u, NULL);
    AppendMenuW(m, MF_STRING, 3u, g_tray_llm_on ? g_tray_llm_stop : g_tray_llm_start);
    AppendMenuW(m, MF_SEPARATOR, 0u, NULL);
    AppendMenuW(m, MF_STRING, 4u, g_tray_quit);
    POINT pt;
    GetCursorPos(&pt);
    SetForegroundWindow(hwnd);
    TrackPopupMenu(m, TPM_RIGHTBUTTON | TPM_BOTTOMALIGN | TPM_LEFTALIGN, pt.x, pt.y, 0, hwnd, NULL);
    PostMessageW(hwnd, WM_NULL, 0u, 0);
    DestroyMenu(m);
}

static LRESULT CALLBACK dm_tray_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (g_tray_taskbar_msg != 0u && msg == g_tray_taskbar_msg) {
        InterlockedExchange(&g_tray_ready, 0);
        dm_tray_add(hwnd);
        return 0;
    }
    if (msg == DM_TRAY_CB) {
        UINT ev = (UINT)lp;
        if (ev == WM_LBUTTONDBLCLK) {
            InterlockedExchange(&g_tray_action, 1);
            dm_tray_wake();
        } else if (ev == WM_RBUTTONUP || ev == WM_CONTEXTMENU) {
            dm_tray_menu(hwnd);
            dm_tray_wake();
        }
        return 0;
    }
    if (msg == WM_COMMAND) {
        UINT id = (UINT)(wp & 0xFFFFu);
        if (id >= 1u && id <= 4u) {
            InterlockedExchange(&g_tray_action, (LONG)id);
            dm_tray_wake();
        }
        return 0;
    }
    if (msg == WM_TIMER && wp == 1u) {
        dm_tray_add(hwnd);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static DWORD WINAPI dm_tray_thread(LPVOID param) {
    (void)param;
    HINSTANCE hi = GetModuleHandleW(NULL);
    WNDCLASSEXW wc;
    ZeroMemory(&wc, sizeof(wc));
    wc.cbSize = (UINT)sizeof(wc);
    wc.lpfnWndProc = dm_tray_proc;
    wc.hInstance = hi;
    wc.lpszClassName = L"DevMonTrayWndClass";
    RegisterClassExW(&wc);
    g_tray_taskbar_msg = RegisterWindowMessageW(L"TaskbarCreated");
    g_tray_icon = dm_make_tray_icon();
    if (!g_tray_icon) return 0;
    HWND hwnd = CreateWindowExW(0, L"DevMonTrayWndClass", L"DevMonTray", 0, 0, 0, 0, 0, NULL, NULL, hi, NULL);
    if (!hwnd) return 0;
    g_tray_hwnd = hwnd;
    dm_tray_add(hwnd);
    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return 0;
}

void dm_win_tray_start(void) {
    if (g_tray_thread) return;
    g_tray_thread = CreateThread(NULL, 0, dm_tray_thread, NULL, 0, NULL);
}

int32_t dm_win_tray_ready(void) { return (int32_t)InterlockedCompareExchange(&g_tray_ready, 0, 0); }

int32_t dm_win_tray_poll(void) { return (int32_t)InterlockedExchange(&g_tray_action, 0); }

void dm_win_tray_set_labels(const uint8_t *show, uint64_t slen, const uint8_t *hide, uint64_t hlen,
                            const uint8_t *lstart, uint64_t l1len, const uint8_t *lstop, uint64_t l2len,
                            const uint8_t *quit, uint64_t qlen, int32_t llm_on) {
    dm_widen(show, slen, g_tray_show, 128);
    dm_widen(hide, hlen, g_tray_hide, 128);
    dm_widen(lstart, l1len, g_tray_llm_start, 128);
    dm_widen(lstop, l2len, g_tray_llm_stop, 128);
    dm_widen(quit, qlen, g_tray_quit, 128);
    g_tray_llm_on = llm_on ? 1 : 0;
}

/* ---------- Local LLM server switch (llama-server on 127.0.0.1:8080) --------- */

static HANDLE g_llm_child = NULL;
static const wchar_t *DM_LLM_SCRIPT = L"G:\\Dev\\llama-b12870\\start-inkling.ps1";

// On when somebody accepts connections on the loopback port (120 ms budget).
int32_t dm_win_llm_running(void) {
    WSADATA wd;
    if (WSAStartup(MAKEWORD(2, 2), &wd) != 0) return 0;
    int on = 0;
    SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s != INVALID_SOCKET) {
        u_long nb = 1;
        ioctlsocket(s, FIONBIO, &nb);
        struct sockaddr_in a;
        ZeroMemory(&a, sizeof(a));
        a.sin_family = AF_INET;
        a.sin_port = htons(8080);
        a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        int r = connect(s, (struct sockaddr *)&a, sizeof(a));
        if (r == 0) {
            on = 1;
        } else if (WSAGetLastError() == WSAEWOULDBLOCK) {
            fd_set wf, ef;
            FD_ZERO(&wf);
            FD_ZERO(&ef);
            FD_SET(s, &wf);
            FD_SET(s, &ef);
            struct timeval tv;
            tv.tv_sec = 0;
            tv.tv_usec = 120000;
            int sr = select(0, NULL, &wf, &ef, &tv);
            if (sr > 0 && FD_ISSET(s, &wf)) {
                int err = 0, el = (int)sizeof(err);
                getsockopt(s, SOL_SOCKET, SO_ERROR, (char *)&err, &el);
                if (err == 0) on = 1;
            }
        }
        closesocket(s);
    }
    WSACleanup();
    return on;
}

void dm_win_llm_start(void) {
    if (dm_win_llm_running()) return;
    if (g_llm_child) {
        DWORD code = 0;
        if (GetExitCodeProcess(g_llm_child, &code) && code != STILL_ACTIVE) {
            CloseHandle(g_llm_child);
            g_llm_child = NULL;
        }
    }
    wchar_t line[2048];
    _snwprintf(line, 2047,
               L"powershell.exe -NoProfile -ExecutionPolicy Bypass -File \"%ls\" -Port 8080",
               DM_LLM_SCRIPT);
    line[2047] = 0;
    SECURITY_ATTRIBUTES sa;
    ZeroMemory(&sa, sizeof(sa));
    sa.nLength = (DWORD)sizeof(sa);
    sa.bInheritHandle = TRUE;
    HANDLE nulr = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, NULL);
    HANDLE nulw = CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, NULL);
    STARTUPINFOW si;
    ZeroMemory(&si, sizeof(si));
    si.cb = (DWORD)sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    si.hStdInput = nulr;
    si.hStdOutput = nulw;
    si.hStdError = nulw;
    PROCESS_INFORMATION pi;
    ZeroMemory(&pi, sizeof(pi));
    if (CreateProcessW(NULL, line, NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi)) {
        CloseHandle(pi.hThread);
        g_llm_child = pi.hProcess;
    }
    if (nulr != INVALID_HANDLE_VALUE) CloseHandle(nulr);
    if (nulw != INVALID_HANDLE_VALUE) CloseHandle(nulw);
}

void dm_win_llm_stop(void) {
    wchar_t line[256];
    wcscpy_s(line, 256, L"taskkill.exe /F /T /IM llama-server.exe");
    STARTUPINFOW si;
    ZeroMemory(&si, sizeof(si));
    si.cb = (DWORD)sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION pi;
    ZeroMemory(&pi, sizeof(pi));
    if (CreateProcessW(NULL, line, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi)) {
        WaitForSingleObject(pi.hProcess, 4000u);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }
    if (g_llm_child) {
        if (WaitForSingleObject(g_llm_child, 0u) != WAIT_OBJECT_0) {
            TerminateProcess(g_llm_child, 1u);
            WaitForSingleObject(g_llm_child, 2000u);
        }
        CloseHandle(g_llm_child);
        g_llm_child = NULL;
    }
}

/* ---------- One widget per user: lock file + show request ------------------ */

static HANDLE g_instance_handle = INVALID_HANDLE_VALUE;

// 1 = this process owns the lock, 0 = another instance holds it, -1 = cannot lock.
int32_t dm_win_instance_claim(const uint8_t *path, uint64_t len) {
    wchar_t wpath[1024];
    dm_widen(path, len, wpath, 1024);
    HANDLE h = CreateFileW(wpath, GENERIC_READ | GENERIC_WRITE,
                           FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                           OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return -1;
    OVERLAPPED ov;
    ZeroMemory(&ov, sizeof(ov));
    if (LockFileEx(h, LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY, 0u, 0xFFFFFFFFu, 0xFFFFFFFFu, &ov)) {
        g_instance_handle = h;
        return 1;
    }
    DWORD e = GetLastError();
    CloseHandle(h);
    return e == ERROR_LOCK_VIOLATION ? 0 : -1;
}

void dm_win_show_flag_write(const uint8_t *path, uint64_t len) {
    wchar_t wpath[1024];
    dm_widen(path, len, wpath, 1024);
    HANDLE h = CreateFileW(wpath, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                           CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return;
    DWORD wr = 0;
    WriteFile(h, "1", 1u, &wr, NULL);
    CloseHandle(h);
}

// 1 when a pending request was consumed.
int32_t dm_win_show_flag_take(const uint8_t *path, uint64_t len) {
    wchar_t wpath[1024];
    dm_widen(path, len, wpath, 1024);
    if (GetFileAttributesW(wpath) == INVALID_FILE_ATTRIBUTES) return 0;
    DeleteFileW(wpath);
    return 1;
}

/* ---------- Window helpers: minimize, restore/focus, always on top ---------- */

static DWORD g_main_pid = 0;
static HWND g_main_hwnd = NULL;

static BOOL CALLBACK dm_enum_main(HWND h, LPARAM lp) {
    (void)lp;
    DWORD pid = 0;
    GetWindowThreadProcessId(h, &pid);
    if (pid != g_main_pid) return TRUE;
    wchar_t cls[64];
    cls[0] = 0;
    GetClassNameW(h, cls, 64);
    if (wcscmp(cls, L"BloodUiWindowClass") == 0) {
        g_main_hwnd = h;
        return FALSE;
    }
    return TRUE;
}

static HWND dm_main_window(void) {
    g_main_pid = GetCurrentProcessId();
    g_main_hwnd = NULL;
    EnumWindows(dm_enum_main, 0);
    return g_main_hwnd;
}

int32_t dm_win_window_minimize(void) {
    HWND h = dm_main_window();
    if (!h) return 0;
    ShowWindow(h, SW_MINIMIZE);
    return 1;
}

// Un-minimizes and focuses the widget (tray Show, second launch, double click).
int32_t dm_win_window_restore(void) {
    HWND h = dm_main_window();
    if (!h) return 0;
    if (IsIconic(h)) ShowWindow(h, SW_RESTORE);
    if (IsWindowVisible(h)) SetForegroundWindow(h);
    return 1;
}

int32_t dm_win_set_topmost(int32_t on) {
    HWND h = dm_main_window();
    if (!h) return 0;
    SetWindowPos(h, on ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    return 1;
}

/* ---------- Edge resizing on the borderless panel --------------------------- */
// The window has no frame, so the outer 6 pt on each side answer as non-client
// in WM_NCHITTEST; a press there runs our own sizing loop (the style stays a
// plain WS_POPUP, so the pkg/ui AdjustWindowRect sizing never adds a frame).

static WNDPROC g_orig_wndproc = NULL;
static HWND g_resize_hwnd = NULL;
static int g_prev_cursor = 0;

static UINT dm_dpi_of(HWND h) {
    typedef UINT (WINAPI *DmGetDpi)(HWND);
    DmGetDpi f = (DmGetDpi)(void *)GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetDpiForWindow");
    if (!f) return 96u;
    UINT d = f(h);
    return d >= 48u ? d : 96u;
}

static int dm_edge_hit(HWND h, int x, int y) {
    RECT rc;
    if (!GetWindowRect(h, &rc)) return HTCLIENT;
    if (x < rc.left || x > rc.right || y < rc.top || y > rc.bottom) return HTCLIENT;
    UINT dpi = dm_dpi_of(h);
    int b = (int)((6u * dpi + 48u) / 96u);
    if (b < 4) b = 4;
    int left = x >= rc.left && x < rc.left + b;
    int right = x <= rc.right && x > rc.right - b;
    int top = y >= rc.top && y < rc.top + b;
    int bottom = y <= rc.bottom && y > rc.bottom - b;
    if (top && left) return HTTOPLEFT;
    if (top && right) return HTTOPRIGHT;
    if (bottom && left) return HTBOTTOMLEFT;
    if (bottom && right) return HTBOTTOMRIGHT;
    if (left) return HTLEFT;
    if (right) return HTRIGHT;
    if (top) return HTTOP;
    if (bottom) return HTBOTTOM;
    return HTCLIENT;
}

static void dm_resize_loop(HWND h, int code, POINT start) {
    RECT rc;
    GetWindowRect(h, &rc);
    UINT dpi = dm_dpi_of(h);
    int min_w = MulDiv(340, (int)dpi, 96);
    int min_h = MulDiv(400, (int)dpi, 96);
    if (min_w < 200) min_w = 200;
    if (min_h < 200) min_h = 200;
    int cur_l = rc.left, cur_t = rc.top, cur_r = rc.right, cur_b = rc.bottom;
    SetCapture(h);
    int cancel = 0;
    for (;;) {
        POINT pt;
        GetCursorPos(&pt);
        int dx = pt.x - start.x;
        int dy = pt.y - start.y;
        int l = rc.left, t = rc.top, r = rc.right, b = rc.bottom;
        if (code == HTLEFT || code == HTTOPLEFT || code == HTBOTTOMLEFT) l = rc.left + dx;
        if (code == HTRIGHT || code == HTTOPRIGHT || code == HTBOTTOMRIGHT) r = rc.right + dx;
        if (code == HTTOP || code == HTTOPLEFT || code == HTTOPRIGHT) t = rc.top + dy;
        if (code == HTBOTTOM || code == HTBOTTOMLEFT || code == HTBOTTOMRIGHT) b = rc.bottom + dy;
        if (r - l < min_w) {
            if (code == HTLEFT || code == HTTOPLEFT || code == HTBOTTOMLEFT) l = r - min_w;
            else r = l + min_w;
        }
        if (b - t < min_h) {
            if (code == HTTOP || code == HTTOPLEFT || code == HTTOPRIGHT) t = b - min_h;
            else b = t + min_h;
        }
        if (!cancel && (l != cur_l || t != cur_t || r != cur_r || b != cur_b)) {
            SetWindowPos(h, NULL, l, t, r - l, b - t, SWP_NOZORDER | SWP_NOACTIVATE);
            cur_l = l; cur_t = t; cur_r = r; cur_b = b;
        }
        MSG msg;
        while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_KEYDOWN && msg.wParam == VK_ESCAPE) {
                cancel = 1;
                SetWindowPos(h, NULL, rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top, SWP_NOZORDER | SWP_NOACTIVATE);
                cur_l = rc.left; cur_t = rc.top; cur_r = rc.right; cur_b = rc.bottom;
            }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (cancel) break;
        if (!(GetAsyncKeyState(VK_LBUTTON) & 0x8000)) {
            // Drain the release so the client area never sees a stray button up.
            while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) {
                if (msg.message == WM_LBUTTONUP) continue;
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
            break;
        }
        Sleep(8u);
    }
    ReleaseCapture();
}

static LRESULT CALLBACK dm_main_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_NCHITTEST) {
        LRESULT base = CallWindowProcW(g_orig_wndproc, h, msg, wp, lp);
        if (base == HTCLIENT) {
            POINT pt;
            pt.x = (short)(lp & 0xFFFF);
            pt.y = (short)((lp >> 16) & 0xFFFF);
            return dm_edge_hit(h, pt.x, pt.y);
        }
        return base;
    } else if (msg == WM_SETCURSOR) {
        UINT hit = (UINT)(lp & 0xFFFFu);
        if (hit == HTLEFT || hit == HTRIGHT) {
            SetCursor(LoadCursorW(NULL, (LPCWSTR)IDC_SIZEWE));
            return 1;
        }
        if (hit == HTTOP || hit == HTBOTTOM) {
            SetCursor(LoadCursorW(NULL, (LPCWSTR)IDC_SIZENS));
            return 1;
        }
        if (hit == HTTOPLEFT || hit == HTBOTTOMRIGHT) {
            SetCursor(LoadCursorW(NULL, (LPCWSTR)IDC_SIZENWSE));
            return 1;
        }
        if (hit == HTTOPRIGHT || hit == HTBOTTOMLEFT) {
            SetCursor(LoadCursorW(NULL, (LPCWSTR)IDC_SIZENESW));
            return 1;
        }
        return CallWindowProcW(g_orig_wndproc, h, msg, wp, lp);
    } else if (msg == WM_NCLBUTTONDOWN) {
        if (wp == HTLEFT || wp == HTRIGHT || wp == HTTOP || wp == HTBOTTOM ||
            wp == HTTOPLEFT || wp == HTTOPRIGHT || wp == HTBOTTOMLEFT || wp == HTBOTTOMRIGHT) {
            POINT pt;
            GetCursorPos(&pt);
            dm_resize_loop(h, (int)wp, pt);
            return 0;
        }
        return CallWindowProcW(g_orig_wndproc, h, msg, wp, lp);
    }
    return CallWindowProcW(g_orig_wndproc, h, msg, wp, lp);
}

int32_t dm_win_enable_resize(void) {
    HWND h = dm_main_window();
    if (!h) return 0;
    if (g_resize_hwnd == h) return 1;
    LONG_PTR st = GetWindowLongPtrW(h, GWL_STYLE);
    if (st & WS_THICKFRAME) {
        SetWindowLongPtrW(h, GWL_STYLE, st & ~(LONG_PTR)WS_THICKFRAME);
        SetWindowPos(h, NULL, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    }
    g_orig_wndproc = (WNDPROC)SetWindowLongPtrW(h, GWLP_WNDPROC, (LONG_PTR)dm_main_proc);
    g_resize_hwnd = h;
    return 1;
}

// Window origin and client size in logical points, thousandths in out[0..4]:
// x + 2^31, y + 2^31, width, height.
int32_t dm_win_logical_rect(uint64_t *out) {
    if (!out) return 0;
    HWND h = dm_main_window();
    if (!h) return 0;
    RECT wr, cr;
    if (!GetWindowRect(h, &wr) || !GetClientRect(h, &cr)) return 0;
    UINT dpi = dm_dpi_of(h);
    double k = 96000.0 / (double)dpi;
    uint64_t x = (uint64_t)((double)wr.left * k + 0.5) + 0x80000000uLL;
    uint64_t y = (uint64_t)((double)wr.top * k + 0.5) + 0x80000000uLL;
    uint64_t w = (uint64_t)((double)(cr.right - cr.left) * k + 0.5);
    uint64_t hh = (uint64_t)((double)(cr.bottom - cr.top) * k + 0.5);
    out[0] = x;
    out[1] = y;
    out[2] = w;
    out[3] = hh;
    return 4;
}
