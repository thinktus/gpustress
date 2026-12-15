/* NVML sensors for the GUI.
 *
 * The console tool already reads temperature/power through NVML, but a GUI needs
 * more: VRAM in use, memory temperature, fan, PCIe link, ECC counters. All of it
 * comes from the same nvml.dll, loaded at runtime - no import library, so the exe
 * keeps working on a machine where NVML is missing (the panel then shows "-").
 *
 * One rule learned the hard way: every getter can return NOT_SUPPORTED on the
 * cheaper cards (fan on a laptop, memory temp on consumer silicon, ECC on
 * anything that is not a datacenter part). Failure is never an error here, it is
 * simply "this sensor does not exist".
 */
#ifndef GUI_NVML_H
#define GUI_NVML_H

#include <windows.h>
#include <cstdio>
#include <vector>

typedef void *nvmlDevice_t;

enum { NVML_TEMP_GPU = 0, NVML_TEMP_MEMORY = 1 };

struct NvmlUtil { unsigned int gpu, memory; };
struct NvmlMem  { unsigned long long total, free_, used, reserved; };

struct NvmlApi {
    bool      ready = false;
    HMODULE   lib   = nullptr;

    int (*Init)(void)                  = nullptr;
    int (*Shutdown)(void)              = nullptr;
    int (*Count)(unsigned *)           = nullptr;
    int (*Handle)(unsigned, nvmlDevice_t *) = nullptr;
    int (*Name)(nvmlDevice_t, char *, unsigned) = nullptr;
    int (*Temp)(nvmlDevice_t, int, unsigned *)  = nullptr;
    int (*Power)(nvmlDevice_t, unsigned *)      = nullptr;
    int (*Limit)(nvmlDevice_t, unsigned *)      = nullptr;
    int (*DefaultLimit)(nvmlDevice_t, unsigned *)= nullptr;
    int (*Mem)(nvmlDevice_t, NvmlMem *)         = nullptr;
    int (*Util)(nvmlDevice_t, NvmlUtil *)       = nullptr;
    int (*Clock)(nvmlDevice_t, int, unsigned *) = nullptr;
    int (*Fan)(nvmlDevice_t, unsigned *)        = nullptr;
    int (*PcieGen)(nvmlDevice_t, unsigned *)    = nullptr;
    int (*PcieWidth)(nvmlDevice_t, unsigned *)  = nullptr;
    int (*PcieGenMax)(nvmlDevice_t, unsigned *) = nullptr;
    int (*PcieWidthMax)(nvmlDevice_t, unsigned *) = nullptr;
    int (*EccTotal)(nvmlDevice_t, int, int, unsigned long long *) = nullptr;
    int (*Throttle)(nvmlDevice_t, unsigned long long *) = nullptr;
};

/* ClocksThrottleReasons bits that matter for a burn-in. The panel shows two
 * counters, so collapse the nine documented bits into "too hot" and "power". */
enum {
    THR_SW_POWER_CAP   = 0x00000004ULL,
    THR_HW_SLOWDOWN    = 0x00000008ULL,
    THR_SW_THERMAL     = 0x00000020ULL,
    THR_HW_THERMAL     = 0x00000040ULL,
    THR_HW_POWER_BRAKE = 0x00000080ULL,
    THR_THERMAL_MASK   = 0x00000060ULL,
    THR_POWER_MASK     = 0x00000084ULL
};

inline NvmlApi &nvml()
{
    static NvmlApi a;
    return a;
}

template <class T>
inline bool nv_bind(HMODULE lib, T &fn, const char *name)
{
    fn = (T)GetProcAddress(lib, name);
    return fn != nullptr;
}

inline bool nvml_open()
{
    NvmlApi &a = nvml();
    if (a.ready) return true;

    const char *cands[] = { "nvml.dll",
                            "C:\\Program Files\\NVIDIA Corporation\\NVSMI\\nvml.dll" };
    for (const char *c : cands) {
        a.lib = LoadLibraryA(c);
        if (a.lib) break;
    }
    if (!a.lib) return false;

    if (!nv_bind(a.lib, a.Init, "nvmlInit_v2"))
        if (!nv_bind(a.lib, a.Init, "nvmlInit")) return false;
    nv_bind(a.lib, a.Shutdown, "nvmlShutdown");
    if (!nv_bind(a.lib, a.Count, "nvmlDeviceGetCount_v2"))
        if (!nv_bind(a.lib, a.Count, "nvmlDeviceGetCount")) return false;
    if (!nv_bind(a.lib, a.Handle, "nvmlDeviceGetHandleByIndex_v2"))
        if (!nv_bind(a.lib, a.Handle, "nvmlDeviceGetHandleByIndex")) return false;

    nv_bind(a.lib, a.Name,     "nvmlDeviceGetName");
    nv_bind(a.lib, a.Temp,     "nvmlDeviceGetTemperature");
    nv_bind(a.lib, a.Power,    "nvmlDeviceGetPowerUsage");
    nv_bind(a.lib, a.Limit,    "nvmlDeviceGetEnforcedPowerLimit");
    nv_bind(a.lib, a.DefaultLimit, "nvmlDeviceGetPowerManagementLimit");
    nv_bind(a.lib, a.Mem,      "nvmlDeviceGetMemoryInfo");
    nv_bind(a.lib, a.Util,     "nvmlDeviceGetUtilizationRates");
    nv_bind(a.lib, a.Clock,    "nvmlDeviceGetClockInfo");
    if (!nv_bind(a.lib, a.Fan, "nvmlDeviceGetFanSpeed"))
        nv_bind(a.lib, a.Fan,  "nvmlDeviceGetFanSpeed_v2");
    nv_bind(a.lib, a.PcieGen,   "nvmlDeviceGetCurrPcieLinkGeneration");
    nv_bind(a.lib, a.PcieWidth, "nvmlDeviceGetCurrPcieLinkWidth");
    /* the negotiated link drops with ASPM when the card idles, so the panel shows
     * both: what the link is doing right now and what the card is capable of */
    nv_bind(a.lib, a.PcieGenMax,   "nvmlDeviceGetMaxPcieLinkGeneration");
    nv_bind(a.lib, a.PcieWidthMax, "nvmlDeviceGetMaxPcieLinkWidth");
    nv_bind(a.lib, a.EccTotal,  "nvmlDeviceGetTotalEccErrors");
    nv_bind(a.lib, a.Throttle,  "nvmlDeviceGetCurrentClocksThrottleReasons");

    if (a.Init() != 0) { a.lib = nullptr; return false; }
    a.ready = true;
    return true;
}

/* One snapshot, already merged over the cards being watched. On a multi-GPU run
 * the panel shows the hottest card and the summed power - what matters for a
 * burn-in is "is anything too hot", not the average. */
/* One card's own sensors. On a multi-GPU run the panel lists every card
 * separately; "hottest / summed" totals are only a convenience for the chart,
 * never a substitute for the per-card readings. */
struct CardMet {
    int    index = 0;
    char   name[96] = {};
    bool   valid = false;
    double temp = -1, temp_mem = -1;
    double power = 0, limit = 0, def_limit = 0;
    double util = 0;
    double vram_used = 0, vram_total = 0;
    double clock = 0, clock_mem = 0;
    double fan = -1;
    int    pcie_gen = 0, pcie_width = 0;
    int    pcie_gen_max = 0, pcie_width_max = 0;
    unsigned long long ecc_unc = 0;
    bool   has_ecc = false;
    bool   thr_thermal = false, thr_power = false;
};

struct Metrics {
    bool   valid   = false;
    int    cards   = 0;
    std::vector<CardMet> gpu;   /* one entry per watched card, in g_watch order */
    double temp    = -1, temp_mem = -1, power = 0, limit = 0, def_limit = 0;
    double util    = 0;                 /* 0..100, max over cards */
    double vram_used = 0, vram_total = 0;   /* GB, summed */
    double clock   = 0;                 /* MHz, max */
    double clock_mem = 0;               /* MHz, max */
    double fan     = -1;                /* %, max; -1 = no sensor */
    int    pcie_gen = 0, pcie_width = 0;
    int    pcie_gen_max = 0, pcie_width_max = 0;
    unsigned long long ecc_unc = 0;
    bool   has_ecc = false;
    unsigned long long thr_bits = 0;    /* OR over cards, this instant */
    bool   thr_thermal = false, thr_power = false;
};

inline void nvml_snapshot(const int *idx, int n, Metrics &m)
{
    NvmlApi &a = nvml();
    m = Metrics();
    if (!a.ready || n <= 0) return;

    m.cards = n;
    m.gpu.reserve(n);
    for (int k = 0; k < n; ++k) {
        CardMet c;
        c.index = idx[k];
        nvmlDevice_t d = nullptr;
        if (a.Handle((unsigned)idx[k], &d) != 0 || !d) {
            m.gpu.push_back(c);   /* still one row per card: "sensor read failed" */
            continue;
        }
        if (a.Name) {
            a.Name(d, c.name, (unsigned)sizeof(c.name));
            c.name[sizeof(c.name) - 1] = 0;
        }

        unsigned v = 0;
        if (a.Temp && a.Temp(d, NVML_TEMP_GPU, &v) == 0) {
            c.temp = v; c.valid = true;
            if ((double)v > m.temp) m.temp = v;
            m.valid = true;
        }
        if (a.Temp && a.Temp(d, NVML_TEMP_MEMORY, &v) == 0) {
            c.temp_mem = v;
            if ((double)v > m.temp_mem) m.temp_mem = v;
        }
        if (a.Power && a.Power(d, &v) == 0) {
            c.power = v / 1000.0;
            m.power += c.power;
        }
        if (a.Limit && a.Limit(d, &v) == 0 && v > 0) {
            c.limit = v / 1000.0;
            if (c.limit > m.limit) m.limit = c.limit;
        }
        if (a.DefaultLimit && a.DefaultLimit(d, &v) == 0 && v > 0) {
            c.def_limit = v / 1000.0;
            if (c.def_limit > m.def_limit) m.def_limit = c.def_limit;
        }
        NvmlMem mem{};
        if (a.Mem && a.Mem(d, &mem) == 0 && mem.total > 0) {
            c.vram_used  = (double)mem.used / 1073741824.0;
            c.vram_total = (double)mem.total / 1073741824.0;
            m.vram_used  += c.vram_used;
            m.vram_total += c.vram_total;
        }
        NvmlUtil u{};
        if (a.Util && a.Util(d, &u) == 0) {
            c.util = u.gpu;
            if ((double)u.gpu > m.util) m.util = u.gpu;
        }
        if (a.Clock && a.Clock(d, 1 /* SM */, &v) == 0) {
            c.clock = v;
            if ((double)v > m.clock) m.clock = v;
        }
        if (a.Clock && a.Clock(d, 2 /* MEMORY */, &v) == 0) {
            c.clock_mem = v;
            if ((double)v > m.clock_mem) m.clock_mem = v;
        }
        if (a.Fan && a.Fan(d, &v) == 0 && v <= 100) {
            c.fan = v;
            if ((double)v > m.fan) m.fan = v;
        }
        if (a.PcieGen && a.PcieGen(d, &v) == 0) {
            c.pcie_gen = (int)v;
            if ((int)v > m.pcie_gen) m.pcie_gen = (int)v;
        }
        if (a.PcieWidth && a.PcieWidth(d, &v) == 0) {
            c.pcie_width = (int)v;
            if ((int)v > m.pcie_width) m.pcie_width = (int)v;
        }
        if (a.PcieGenMax && a.PcieGenMax(d, &v) == 0) {
            c.pcie_gen_max = (int)v;
            if ((int)v > m.pcie_gen_max) m.pcie_gen_max = (int)v;
        }
        if (a.PcieWidthMax && a.PcieWidthMax(d, &v) == 0) {
            c.pcie_width_max = (int)v;
            if ((int)v > m.pcie_width_max) m.pcie_width_max = (int)v;
        }
        unsigned long long e = 0;
        /* uncorrected, volatile counter: the one that means "data is being lost" */
        if (a.EccTotal && a.EccTotal(d, 1 /*UNCORRECTED*/, 0 /*VOLATILE*/, &e) == 0) {
            c.ecc_unc = e;
            c.has_ecc = true;
            m.ecc_unc += e;
            m.has_ecc = true;
        }
        unsigned long long thr = 0;
        if (a.Throttle && a.Throttle(d, &thr) == 0) {
            m.thr_bits |= thr;
            c.thr_thermal = (thr & THR_THERMAL_MASK) != 0;
            c.thr_power   = (thr & THR_POWER_MASK) != 0;
        }
        m.gpu.push_back(c);
    }
    m.thr_thermal = (m.thr_bits & THR_THERMAL_MASK) != 0;
    m.thr_power   = (m.thr_bits & THR_POWER_MASK) != 0;
}

#endif /* GUI_NVML_H */
