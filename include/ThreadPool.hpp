#pragma once

#include "VyukovMPMCQueue.hpp"
#include "ChaseLevDeque.hpp"
#include <thread>
#include <vector>
#include <memory>
#include <future>
#include <functional>
#include <random>

enum class TaskPriority { High = 0, Normal = 1, Low = 2, COUNT = 3 };

class ThreadPool {
private:
    using Task = std::function<void()>;
    
    struct WorkerQueues {
        ChaseLevDeque<Task> deques[static_cast<int>(TaskPriority::COUNT)];
    };

    VyukovMPMCQueue<Task> global_queue;
    std::vector<std::unique_ptr<WorkerQueues>> local_queues;
    std::vector<std::thread> workers;
    
    std::atomic<bool> active{true};
    std::atomic<bool> accepting_tasks{true};

    static thread_local unsigned worker_id;

    void worker_loop(unsigned id) {
        worker_id = id;
        std::mt19937 rng(std::random_device{}());

        while (active.load(std::memory_order_relaxed)) {
            Task task;
            bool found = false;

            // 1. Try local deques
            for (int p = 0; p < static_cast<int>(TaskPriority::COUNT); ++p) {
                if (auto opt_task = local_queues[worker_id]->deques[p].pop()) {
                    task = std::move(*opt_task); found = true; break;
                }
            }

            // 2. Try global queue
            if (!found && global_queue.try_pop(task)) found = true;

            // 3. Steal from others
            if (!found) {
                std::uniform_int_distribution<unsigned> dist(0, workers.size() - 1);
                unsigned victim = dist(rng);
                if (victim != worker_id) {
                    for (int p = 0; p < static_cast<int>(TaskPriority::COUNT); ++p) {
                        if (auto opt_task = local_queues[victim]->deques[p].steal()) {
                            task = std::move(*opt_task); found = true; break;
                        }
                    }
                }
            }

            if (found && task) task(); 
            else std::this_thread::yield(); // Rest slightly if nothing to do
        }
    }

public:
    ThreadPool(size_t threads = std::thread::hardware_concurrency(), size_t global_cap = 65536) 
        : global_queue(global_cap) 
    {
        for (size_t i = 0; i < threads; ++i) local_queues.push_back(std::make_unique<WorkerQueues>());
        for (size_t i = 0; i < threads; ++i) workers.emplace_back(&ThreadPool::worker_loop, this, i);
    }

    ~ThreadPool() {
        accepting_tasks.store(false, std::memory_order_release);
        active.store(false, std::memory_order_release);
        for (auto& t : workers) if (t.joinable()) t.join();
    }

    template<typename F, typename... Args>
    auto submit(TaskPriority priority, F&& f, Args&&... args) -> std::future<std::invoke_result_t<F, Args...>> {
        if (!accepting_tasks.load(std::memory_order_acquire)) throw std::runtime_error("Shutting down");

        using return_type = std::invoke_result_t<F, Args...>;
        auto task = std::make_shared<std::packaged_task<return_type()>>(
            std::bind(std::forward<F>(f), std::forward<Args>(args)...)
        );
        std::future<return_type> res = task->get_future();
        
        Task wrapper = [task]() { (*task)(); };
        
        if (worker_id < local_queues.size()) {
            local_queues[worker_id]->deques[static_cast<int>(priority)].push(std::move(wrapper));
        } else {
            while(!global_queue.try_push(std::move(wrapper))) std::this_thread::yield();
        }
        return res;
    }
};

thread_local unsigned ThreadPool::worker_id = -1;