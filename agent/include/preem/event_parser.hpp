// preem/event_parser.hpp — raw payload -> typed event.
//
// Parse hatasında `nullopt`; istisna fırlatmaz (hot path'te policy:
// drop + counter ileride). Reader thread parse hatası saymayı seçer.

#pragma once

#include "preem/event.hpp"

#include <cstddef>
#include <optional>
#include <span>

namespace preem {

[[nodiscard]] std::optional<event>
parse_event(std::span<const std::byte> payload) noexcept;

}  // namespace preem
