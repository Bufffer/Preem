// preem/error.hpp — HRESULT / Win32 hata bridging.
//
// Tipli istisna yolu: iç katmanlar `std::system_error` fırlatır,
// `code()` ile dışarıya HRESULT / Win32 değeri taşır. Sessiz fail yok.

#pragma once

#include <source_location>
#include <string_view>
#include <system_error>

namespace preem {

// FltLib / COM HRESULT'ları Win32 ile aynı namespace değil; ayrı kategori
// kullanırsak `message()` doğru çevirir ve `error_code` karışmaz.
[[nodiscard]] const std::error_category& hresult_category() noexcept;

[[nodiscard]] inline std::error_code make_hresult(long hr) noexcept {
    return {static_cast<int>(hr), hresult_category()};
}

[[noreturn]] void throw_hresult(
    long hr,
    std::string_view context,
    std::source_location loc = std::source_location::current());

[[noreturn]] void throw_last_error(
    std::string_view context,
    std::source_location loc = std::source_location::current());

}  // namespace preem
