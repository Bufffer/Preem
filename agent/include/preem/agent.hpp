// preem/agent.hpp — reader + dispatcher orkestrasyonu.
//
// Reader thread FltMgr port'undan event çeker, dispatcher thread sink'lere
// dağıtır. Backpressure: queue kapasitesi dolduğunda en eski event'i drop
// eder (kernel hot path'i sink yavaşlığından izole et).

#pragma once

#include "preem/event.hpp"
#include "preem/sink.hpp"

#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <memory>
#include <mutex>
#include <queue>
#include <stop_token>
#include <string>
#include <thread>
#include <vector>

namespace preem {

class agent {
public:
    struct config {
        std::wstring port_name      = L"\\PreemPort";
        std::size_t  buffer_bytes   = 4096;
        std::size_t  queue_capacity = 4096;
    };

    explicit agent(config cfg);
    ~agent();

    agent(const agent&)            = delete;
    agent& operator=(const agent&) = delete;
    agent(agent&&)                 = delete;
    agent& operator=(agent&&)      = delete;

    void add_sink(std::unique_ptr<event_sink> sink);

    // Bloklayıcı. `stop()` ya da port disconnect olana kadar döner.
    void run();
    void stop() noexcept;

private:
    void reader_loop(std::stop_token stop);
    void dispatcher_loop();
    void enqueue(event evt);
    void dispatch(const event& evt) noexcept;

    config cfg_;
    std::vector<std::unique_ptr<event_sink>> sinks_;

    std::mutex              queue_mutex_;
    std::condition_variable queue_cv_;
    std::queue<event>       queue_;

    std::jthread reader_;
    std::jthread dispatcher_;
    std::atomic<bool> stopping_{false};
};

}  // namespace preem
