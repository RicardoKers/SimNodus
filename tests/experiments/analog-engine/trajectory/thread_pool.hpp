// Copyright (c) 2026 Ricardo Kerschbaumer
// SPDX-License-Identifier: MIT
//
// E-13 phase 3 (SN-314): a small fixed pool for the parallel CPU scan.
// run() hands out task indices with an atomic counter; the caller works
// too. Workers spin for a moment before sleeping, so the several parallel
// phases of one Newton iteration do not pay a wake-up each.
#pragma once

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

namespace simnodus::trajectory {

class ThreadPool {
public:
    using Body = std::function<void(std::size_t task, unsigned worker)>;

    // `threads` counts the caller; 0 means every hardware thread.
    explicit ThreadPool(unsigned threads = 0)
    {
        if (threads == 0) {
            threads = std::max(1u, std::thread::hardware_concurrency());
        }
        for (unsigned w = 1; w < threads; ++w) {
            workers_.emplace_back([this, w] { work(w); });
        }
    }

    ThreadPool(const ThreadPool&) = delete;
    ThreadPool& operator=(const ThreadPool&) = delete;

    ~ThreadPool()
    {
        {
            std::lock_guard lock(mutex_);
            quit_ = true;
            generation_.fetch_add(1);
        }
        wake_.notify_all();
        for (auto& t : workers_) {
            t.join();
        }
    }

    unsigned size() const { return static_cast<unsigned>(workers_.size()) + 1; }

    // Runs body(task, worker) for every task in [0, tasks); worker is in
    // [0, size()). Returns when all tasks are done and no worker holds the job.
    void run(std::size_t tasks, const Body& body)
    {
        if (tasks == 0) {
            return;
        }
        if (workers_.empty() || tasks == 1) {
            for (std::size_t t = 0; t < tasks; ++t) {
                body(t, 0);
            }
            return;
        }
        Job job;
        job.body = &body;
        job.tasks = tasks;
        {
            std::lock_guard lock(mutex_);
            job_ = &job;
            generation_.fetch_add(1);
        }
        wake_.notify_all();
        take(job, 0);
        while (job.done.load(std::memory_order_acquire) < tasks) {
            std::this_thread::yield();
        }
        {
            std::lock_guard lock(mutex_);
            job_ = nullptr;
        }
        while (job.users.load(std::memory_order_acquire) != 0) {
            std::this_thread::yield();
        }
    }

private:
    struct Job {
        const Body* body = nullptr;
        std::size_t tasks = 0;
        std::atomic<std::size_t> next{0};
        std::atomic<std::size_t> done{0};
        std::atomic<int> users{0};
    };

    static void take(Job& job, unsigned worker)
    {
        for (;;) {
            const std::size_t t = job.next.fetch_add(1);
            if (t >= job.tasks) {
                return;
            }
            (*job.body)(t, worker);
            job.done.fetch_add(1, std::memory_order_release);
        }
    }

    void work(unsigned worker)
    {
        std::size_t seen = 0;
        for (;;) {
            // Spin about 50 us for the next phase before sleeping.
            const auto until = std::chrono::steady_clock::now() + std::chrono::microseconds(50);
            while (generation_.load(std::memory_order_acquire) == seen && std::chrono::steady_clock::now() < until) {
                std::this_thread::yield();
            }
            Job* job = nullptr;
            {
                std::unique_lock lock(mutex_);
                wake_.wait(lock, [&] { return generation_.load() != seen; });
                seen = generation_.load();
                if (quit_) {
                    return;
                }
                job = job_;
                if (job == nullptr) {
                    continue;
                }
                job->users.fetch_add(1);
            }
            take(*job, worker);
            job->users.fetch_sub(1, std::memory_order_release);
        }
    }

    std::vector<std::thread> workers_;
    std::mutex mutex_;
    std::condition_variable wake_;
    std::atomic<std::size_t> generation_{0};
    Job* job_ = nullptr;
    bool quit_ = false;
};

} // namespace simnodus::trajectory
