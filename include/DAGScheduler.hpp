#pragma once

#include "ThreadPool.hpp"
#include <atomic>
#include <vector>
#include <memory>
#include <functional>

class DAGTask : public std::enable_shared_from_this<DAGTask> {
private:
    std::function<void()> payload;
    std::vector<std::shared_ptr<DAGTask>> dependents;
    std::atomic<int> in_degree{0};
    ThreadPool& pool;

public:
    DAGTask(ThreadPool& p, std::function<void()> func) 
        : payload(std::move(func)), pool(p) {}

    void add_dependency(std::shared_ptr<DAGTask> dependent) {
        dependents.push_back(dependent);
        dependent->in_degree.fetch_add(1, std::memory_order_relaxed);
    }

    void execute() {
        payload(); // Run the work
        for (auto& child : dependents) {
            // Subtract 1 from the child's blocked count
            if (child->in_degree.fetch_sub(1, std::memory_order_acq_rel) == 1) {
                auto child_copy = child; 
                pool.submit(TaskPriority::Normal, [child_copy]() { child_copy->execute(); });
            }
        }
    }

    void start_if_ready() {
        if (in_degree.load(std::memory_order_acquire) == 0) {
            auto self = shared_from_this();
            pool.submit(TaskPriority::Normal, [self]() { self->execute(); });
        }
    }
};

class DAGScheduler {
    ThreadPool& pool;
    std::vector<std::shared_ptr<DAGTask>> all_tasks;

public:
    explicit DAGScheduler(ThreadPool& p) : pool(p) {}

    std::shared_ptr<DAGTask> create_task(std::function<void()> func) {
        auto task = std::make_shared<DAGTask>(pool, std::move(func));
        all_tasks.push_back(task);
        return task;
    }

    void execute_graph() {
        for (auto& task : all_tasks) task->start_if_ready();
    }
};