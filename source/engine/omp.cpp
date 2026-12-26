#include "psearch/engine/omp.hpp"
#include <omp.h>
#include <cstdio>
#include <fstream>
#if defined(__linux__)
#include <sched.h>
#include <sys/resource.h>
#elif defined(__APPLE__)
#include <sys/sysctl.h>
#elif defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace psearch::engine {
namespace {
#if defined(__linux__)
int topology(int cpu, const char* which) {
    char path[128];
    std::snprintf(path, sizeof(path), "/sys/devices/system/cpu/cpu%d/topology/%s", cpu, which);
    std::ifstream file(path);
    int id = -1;
    return file >> id ? id : -1;
}
#endif

int physical_cores(std::pmr::memory_resource* memory) {
#if defined(__linux__)
    // Tách socket và core; không coi hai CPU logic SMT là hai nhân vật lý.
    cpu_set_t cpus;
    CPU_ZERO(&cpus);
    bool affinity = sched_getaffinity(0, sizeof(cpus), &cpus) == 0;
#if defined(_OPENMP) && _OPENMP >= 201511
    // Với OMP_PROC_BIND, runtime có thể đã ghim luồng đầu vào một place trước main.
    if (omp_get_proc_bind() != omp_proc_bind_false && omp_get_num_places() > 0) {
        Vec<int> ids(memory);
        affinity = true;
        CPU_ZERO(&cpus);
        for (int p = 0; p < omp_get_num_places(); ++p) {
            const int n = omp_get_place_num_procs(p);
            if (n < 1) continue;
            ids.resize(static_cast<std::size_t>(n));
            omp_get_place_proc_ids(p, ids.data());
            for (int id : ids)
                if (id >= 0 && id < CPU_SETSIZE) CPU_SET(id, &cpus);
        }
    }
#endif
    if (!affinity) return 1;
    Vec<std::pair<int, int>> cores(memory);
    for (int cpu = 0; cpu < CPU_SETSIZE; ++cpu) {
        if (!CPU_ISSET(cpu, &cpus)) continue;
        const int socket = topology(cpu, "physical_package_id");
        const int core = topology(cpu, "core_id");
        if (socket < 0 || core < 0) return 1;
        const auto key = std::make_pair(socket, core);
        if (std::find(cores.begin(), cores.end(), key) == cores.end()) cores.push_back(key);
    }
    if (!cores.empty()) return static_cast<int>(cores.size());
#elif defined(__APPLE__)
    (void)memory;
    int cores = 0;
    std::size_t length = sizeof(cores);
    if (sysctlbyname("hw.physicalcpu", &cores, &length, nullptr, 0) == 0 && cores > 0) return cores;
#elif defined(_WIN32)
    DWORD bytes = 0;
    GetLogicalProcessorInformation(nullptr, &bytes);
    Vec<SYSTEM_LOGICAL_PROCESSOR_INFORMATION> info(memory);
    info.resize(bytes / sizeof(SYSTEM_LOGICAL_PROCESSOR_INFORMATION));
    DWORD_PTR allowed = 0, system = 0;
    if (bytes && GetProcessAffinityMask(GetCurrentProcess(), &allowed, &system) &&
        GetLogicalProcessorInformation(info.data(), &bytes)) {
        int cores = 0;
        for (const auto& record : info)
            if (record.Relationship == RelationProcessorCore && (allowed & record.ProcessorMask))
                ++cores;
        if (cores) return cores;
    }
#else
    (void)memory;
#endif
    // Khi nền tảng không cung cấp topology, không đoán số nhân từ hardware_concurrency().
    return 1;
}
void check_thread_resources(int requested) {
    const auto team = static_cast<u64>(std::min(requested, omp_get_thread_limit()));
#if defined(__linux__)
    struct rlimit limit{};
    std::ifstream kernel_max("/proc/sys/kernel/threads-max");
    u64 maximum = 0;
    if ((getrlimit(RLIMIT_NPROC, &limit) == 0 && team > limit.rlim_cur) ||
        (kernel_max >> maximum && team > maximum))
        throw ResourceError("--threads exceeds the system thread-creation limit");
#endif
    // Tránh chuyển giá trị cực lớn vào runtime có thể kết thúc tiến trình ngoài C++.
    if (team > std::max<u64>(1024, 16u * static_cast<u64>(omp_get_num_procs())))
        throw ResourceError("--threads: requested thread team is too large for this machine");
}
} // namespace

int configure_omp(const Config& c) {
    if (c.mode != Mode::Omp) throw InternalError("configure_omp for non-omp session");
    const int p = c.threads ? *c.threads : physical_cores(c.input_path.get_allocator().resource());
    if (p <= 0 || (c.grain_size && *c.grain_size <= 0)) throw UsageError("invalid OpenMP parameters");
    check_thread_resources(p);
    omp_sched_t kind = omp_sched_static;
    switch (c.schedule) {
    case Schedule::Static:
        break;
    case Schedule::Dynamic:
        kind = omp_sched_dynamic;
        break;
    case Schedule::Guided:
        kind = omp_sched_guided;
        break;
    }
    omp_set_dynamic(0);
    omp_set_schedule(kind, c.grain_size.value_or(0));
    return p;
}

int search_batch_omp(const ISearcher& s, const Batch& batch, BatchWork& work, int p_req) {
    const auto b = batch.views.size();
    if (!b || p_req < 1 || work.results.size() != b || work.errors.size() != b)
        throw InternalError("invalid parallel batch");
    const i64 n = loop_bound(batch.chunk_count());
    int used = 1;
#pragma omp parallel num_threads(p_req) default(none) shared(s, batch, work, used) firstprivate(n)
    {
#pragma omp single
        {
            used = omp_get_num_threads();
        }
#pragma omp for schedule(runtime)
        for (i64 i = 0; i < n; ++i) {
            const auto k = static_cast<std::size_t>(i);
            try {
                s.search(batch.views[k], work.results[k]);
            } catch (...) {
                work.errors[k] = std::current_exception();
            }
        }
    }
    return used;
}
void check_batch_errors(const BatchWork& work) {
    bool over_budget = false;
    for (const auto& error : work.errors) {
        if (!error) continue;
        try {
            std::rethrow_exception(error);
        } catch (const BudgetExceeded&) {
            over_budget = true;
        } catch (...) {
            throw; // lỗi không thể thử lại đầu tiên theo chỉ số khối thắng
        }
    }
    if (over_budget) throw BudgetExceeded{};
}
} // namespace psearch::engine
