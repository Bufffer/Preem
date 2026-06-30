// preem/sink.hpp — event tüketici interface'i (runtime polymorphism).

#pragma once

#include "preem/event.hpp"

namespace preem {

class event_sink {
public:
    event_sink()                             = default;
    event_sink(const event_sink&)            = delete;
    event_sink& operator=(const event_sink&) = delete;
    event_sink(event_sink&&)                 = delete;
    event_sink& operator=(event_sink&&)      = delete;
    virtual ~event_sink()                    = default;

    virtual void on_event(const event& evt) = 0;
};

}  // namespace preem
