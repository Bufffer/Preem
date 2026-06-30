#include "preem/agent.hpp"

#include "preem/event_parser.hpp"
#include "preem/filter_port.hpp"

#include <Windows.h>

#include <iostream>
#include <utility>
#include <vector>

namespace preem {

agent::agent(config cfg) : cfg_{std::move(cfg)} {}

agent::~agent() {
    stop();
}

void agent::add_sink(std::unique_ptr<event_sink> sink) {
    if (sink != nullptr) {
        sinks_.push_back(std::move(sink));
    }
}

void agent::stop() noexcept {
    stopping_.store(true, std::memory_order_release);

    // FilterGetMessage senkron blok eder; stop_token tek başına yetmez.
    // CancelSynchronousIo reader thread'in pending I/O'sunu abort eder,
    // sonraki FilterGetMessage çağrısı ERROR_OPERATION_ABORTED döner.
    if (reader_.joinable()) {
        ::CancelSynchronousIo(reader_.native_handle());
        reader_.request_stop();
    }
    if (dispatcher_.joinable()) {
        dispatcher_.request_stop();
    }
    queue_cv_.notify_all();
}

void agent::run() {
    stopping_.store(false, std::memory_order_release);

    reader_ = std::jthread{
        [this](std::stop_token tok) { reader_loop(std::move(tok)); }};
    dispatcher_ = std::jthread{
        [this](std::stop_token) { dispatcher_loop(); }};

    if (reader_.joinable()) {
        reader_.join();
    }

    // Reader bittikten sonra dispatcher kuyrukta kalanı drain etsin.
    stopping_.store(true, std::memory_order_release);
    queue_cv_.notify_all();

    if (dispatcher_.joinable()) {
        dispatcher_.join();
    }
}

void agent::reader_loop(std::stop_token stop) {
    std::vector<std::byte> buffer(cfg_.buffer_bytes);

    try {
        filter_port port{cfg_.port_name};

        while (!stop.stop_requested() &&
               !stopping_.load(std::memory_order_acquire)) {
            const auto payload = port.next_message(buffer);
            if (payload.empty()) {
                break;
            }
            if (auto parsed = parse_event(payload); parsed.has_value()) {
                enqueue(std::move(*parsed));
            }
        }
    } catch (const std::system_error& ex) {
        std::cerr << "[Preem] reader: " << ex.what()
                  << " (code=" << ex.code().value() << ")\n";
    } catch (const std::exception& ex) {
        std::cerr << "[Preem] reader: " << ex.what() << '\n';
    }
}

void agent::dispatcher_loop() {
    while (true) {
        std::unique_lock lock{queue_mutex_};
        queue_cv_.wait(lock, [&] {
            return !queue_.empty() ||
                   stopping_.load(std::memory_order_acquire);
        });

        while (!queue_.empty()) {
            event evt = std::move(queue_.front());
            queue_.pop();
            lock.unlock();
            dispatch(evt);
            lock.lock();
        }

        if (stopping_.load(std::memory_order_acquire)) {
            return;
        }
    }
}

void agent::enqueue(event evt) {
    {
        const std::lock_guard lock{queue_mutex_};
        if (queue_.size() >= cfg_.queue_capacity) {
            queue_.pop();  // backpressure: en eski event'i drop et.
        }
        queue_.push(std::move(evt));
    }
    queue_cv_.notify_one();
}

void agent::dispatch(const event& evt) noexcept {
    for (const auto& sink : sinks_) {
        try {
            sink->on_event(evt);
        } catch (const std::exception& ex) {
            std::cerr << "[Preem] sink: " << ex.what() << '\n';
        } catch (...) {
            std::cerr << "[Preem] sink: bilinmeyen istisna\n";
        }
    }
}

}  // namespace preem
