// preem/handle.hpp — Win32 HANDLE için unique_ptr-vari RAII sarmalayıcı.
//
// Deleter tipi `invalid_value` static üyesi + `operator()(HANDLE)` sözleşmesini
// taşır. Farklı invalid-değerli kaynaklar (NULL vs INVALID_HANDLE_VALUE) için
// ayrı deleter tipleri tanımlayabilirsin; ortak şablon aynı kalır.

#pragma once

#include <Windows.h>

#include <utility>

namespace preem {

struct close_handle {
    static constexpr HANDLE invalid_value = nullptr;
    void operator()(HANDLE h) const noexcept {
        if (h != nullptr && h != INVALID_HANDLE_VALUE) {
            ::CloseHandle(h);
        }
    }
};

template <typename Deleter>
class unique_handle {
public:
    unique_handle() noexcept = default;
    explicit unique_handle(HANDLE h) noexcept : value_{h} {}

    unique_handle(const unique_handle&)            = delete;
    unique_handle& operator=(const unique_handle&) = delete;

    unique_handle(unique_handle&& other) noexcept
        : value_{std::exchange(other.value_, Deleter::invalid_value)} {}

    unique_handle& operator=(unique_handle&& other) noexcept {
        if (this != &other) {
            reset(std::exchange(other.value_, Deleter::invalid_value));
        }
        return *this;
    }

    ~unique_handle() noexcept { reset(); }

    [[nodiscard]] HANDLE get() const noexcept { return value_; }

    [[nodiscard]] explicit operator bool() const noexcept {
        return value_ != Deleter::invalid_value && value_ != INVALID_HANDLE_VALUE;
    }

    HANDLE release() noexcept {
        return std::exchange(value_, Deleter::invalid_value);
    }

    void reset(HANDLE next = Deleter::invalid_value) noexcept {
        const HANDLE old = std::exchange(value_, next);
        if (old != Deleter::invalid_value) {
            Deleter{}(old);
        }
    }

private:
    HANDLE value_ = Deleter::invalid_value;
};

using scoped_handle = unique_handle<close_handle>;

}  // namespace preem
