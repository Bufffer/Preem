// preem/filter_port.hpp — FltMgr inverted-call client wrapper.
//
// `next_message` FILTER_MESSAGE_HEADER + payload'ı tek tampona okur ve
// header'ı atlamış span döner. Bağlantı kapanırsa boş span döner
// (üst katman normal sonlanma sayar); gerçek hata `std::system_error`.

#pragma once

#include "preem/handle.hpp"

#include <cstddef>
#include <span>
#include <string_view>

namespace preem {

class filter_port {
public:
    explicit filter_port(std::wstring_view port_name);

    filter_port(const filter_port&)            = delete;
    filter_port& operator=(const filter_port&) = delete;
    filter_port(filter_port&&) noexcept        = default;
    filter_port& operator=(filter_port&&) noexcept = default;
    ~filter_port()                             = default;

    [[nodiscard]] std::span<const std::byte>
    next_message(std::span<std::byte> buffer);

private:
    scoped_handle handle_;
};

}  // namespace preem
