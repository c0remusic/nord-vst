#pragma once
// A sampling profiler for the tools (wait_bench, cpu_bench): the stacks of the process's threads once a
// millisecond while `phase` names what is timed, then the functions by the number of samples they were
// under. Threads born during a phase are not seen. Windows only; link dbghelp and winmm.

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdio>
#include <map>
#include <set>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <windows.h>
#include <dbghelp.h>
#include <timeapi.h>

inline std::atomic<const char*> phase{nullptr};   // what is timed now; nullptr between two measures

class Profiler {
public:
    void start() {
        thread_ = std::jthread([this](std::stop_token stop) { run(stop); });
    }
    void report() {
        thread_.request_stop();
        thread_.join();
        SymSetOptions(SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS);
        SymInitialize(GetCurrentProcess(), nullptr, TRUE);
        for (const auto& [name, threads] : stacks_)
            for (const auto& [thread, samples] : threads) {
                std::map<std::string, int> under;
                for (const auto& stack : samples) {
                    std::set<std::string> seen;   // a recursion counts once
                    for (const auto at : stack) seen.insert(symbol(at));
                    for (const auto& s : seen) ++under[s];
                }
                std::vector<std::pair<int, std::string>> order;
                for (const auto& [s, n] : under) order.emplace_back(n, s);
                std::sort(order.rbegin(), order.rend());
                std::printf("\n%s, thread %lu: %zu samples while it ran\n", name.c_str(), thread, samples.size());
                for (std::size_t i = 0; i < std::min<std::size_t>(order.size(), 70); ++i)
                    std::printf("  %5d  %s\n", order[i].first, order[i].second.substr(0, 150).c_str());
            }
    }

private:
    static std::string symbol(DWORD64 at) {
        alignas(SYMBOL_INFO) char buffer[sizeof(SYMBOL_INFO) + 512] = {};
        auto* info = reinterpret_cast<SYMBOL_INFO*>(buffer);
        info->SizeOfStruct = sizeof(SYMBOL_INFO);
        info->MaxNameLen = 511;
        DWORD64 off = 0;
        return SymFromAddr(GetCurrentProcess(), at, &off, info) ? std::string(info->Name) : std::string("?");
    }

    void run(std::stop_token stop) {
        // Windows documents no quick way to a process's own threads; this one has been there since Vista
        using NextThread = LONG(NTAPI*)(HANDLE, HANDLE, ACCESS_MASK, ULONG, ULONG, PHANDLE);
        const auto nextThread = reinterpret_cast<NextThread>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtGetNextThread"));
        if (nextThread == nullptr) return;
        const DWORD self = GetCurrentThreadId();
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
        timeBeginPeriod(1);
        // A thread stopped while it loads a library holds a lock the walk needs: after 20 ms it is let go,
        // and its walk thrown away.
        std::jthread rescue([this](std::stop_token done) {
            SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
            for (int same = 0, last = 0; !done.stop_requested(); Sleep(5)) {
                const int walk = walking_;
                same = walk != 0 && walk == last ? same + 1 : 0;
                last = walk;
                if (same == 4) late_ = walk, ResumeThread(stopped_);
            }
        });
        const DWORD rescuer = GetThreadId(rescue.native_handle());
        // A thread that has not run since the last round is left alone: to stop it costs its turn on a
        // busy machine. Being stopped takes it some cycles too, fewer than these.
        constexpr ULONG64 kStopped = 200000;
        std::map<DWORD, ULONG64> ran;
        std::vector<HANDLE> threads;   // those there when the phase began: to stop one being made or ending can hang
        const char* sampled = nullptr;
        while (!stop.stop_requested()) {
            Sleep(1);
            const char* name = phase;
            if (name != sampled) {
                for (const HANDLE h : threads) CloseHandle(h);
                threads.clear();
                sampled = name;
                HANDLE next = nullptr;
                while (name != nullptr && nextThread(GetCurrentProcess(), threads.empty() ? nullptr : threads.back(),
                                                     THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, 0, 0, &next) >= 0)
                    threads.push_back(next), QueryThreadCycleTime(next, &ran[GetThreadId(next)]);
            }
            for (const HANDLE h : threads) {
                const DWORD id = GetThreadId(h);
                ULONG64 cycles = 0;
                QueryThreadCycleTime(h, &cycles);
                if (id == self || id == rescuer || cycles - std::exchange(ran[id], cycles) < kStopped) continue;
                stopped_ = h;
                if (SuspendThread(h) == DWORD(-1)) continue;
                walking_ = ++walks_;
                const int depth = walk(h);   // nothing that allocates while it is stopped
                walking_ = 0;
                ResumeThread(h);
                if (depth > 0) stacks_[name][id].emplace_back(frames_.begin(), frames_.begin() + depth);
            }
        }
        timeEndPeriod(1);
    }

    int walk(HANDLE thread) {
        CONTEXT c{};
        c.ContextFlags = CONTEXT_FULL;
        if (!GetThreadContext(thread, &c)) return 0;
        int n = 0;
        while (n < int(frames_.size()) && c.Rip != 0) {
            frames_[std::size_t(n++)] = c.Rip;
            DWORD64 base = 0;
            const auto* f = RtlLookupFunctionEntry(c.Rip, &base, nullptr);
            if (late_ == walks_) return 0;
            if (f == nullptr) {   // a leaf
                SIZE_T got = 0;
                DWORD64 back = 0;
                if (n > 1 || !ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<void*>(c.Rsp), &back, 8, &got)) break;
                c.Rip = back, c.Rsp += 8;
                continue;
            }
            void* handler = nullptr;
            DWORD64 frame = 0;
            RtlVirtualUnwind(UNW_FLAG_NHANDLER, base, c.Rip, const_cast<PRUNTIME_FUNCTION>(f), &c, &handler, &frame, nullptr);
        }
        return n;
    }

    std::array<DWORD64, 96> frames_{};
    std::atomic<HANDLE> stopped_{nullptr};
    std::atomic<int> walking_{0}, late_{0};   // the walk under way, 0 for none; the last one let go
    int walks_ = 0;
    std::map<std::string, std::map<DWORD, std::vector<std::vector<DWORD64>>>> stacks_;
    std::jthread thread_;
};
