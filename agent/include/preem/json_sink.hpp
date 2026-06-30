// preem/json_sink.hpp — NDJSON dosya sink'i (boyut tabanlı rotation).
//
// Her event tek satır JSON; UTF-8. Boyut sınırı aşıldığında geçerli dosya
// `.1`, `.2` ... numaralarıyla rotate edilir; en eski silinir.

#pragma once

#include "preem/sink.hpp"

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <mutex>

namespace preem {

class json_sink final : public event_sink {
public:
    struct config {
        std::filesystem::path path;
        std::uint64_t max_bytes_per_file = 64ULL * 1024ULL * 1024ULL;  // 64 MiB
        std::uint8_t  max_history_files  = 5;
    };

    explicit json_sink(config cfg);
    ~json_sink() override = default;

    void on_event(const event& evt) override;

private:
    void open_stream();
    void rotate_locked();

    config        cfg_;
    std::mutex    write_mutex_;
    std::ofstream stream_;
    std::uint64_t current_bytes_ = 0;
};

}  // namespace preem
