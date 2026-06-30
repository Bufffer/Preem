// preem/console_sink.hpp — std::cout'a renkli/sade satır basan sink.
//
// Mutex'i sink sahibi tutar; dispatcher tek thread olduğunda gereksiz ama
// ileride birden çok dispatcher / async log için davranış değişmez.

#pragma once

#include "preem/sink.hpp"

#include <mutex>

namespace preem {

class console_sink final : public event_sink {
public:
    void on_event(const event& evt) override;
private:
    std::mutex write_mutex_;
};

}  // namespace preem
