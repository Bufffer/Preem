#include "preem/error.hpp"

#include <Windows.h>

#include <format>
#include <string>

namespace preem {

namespace {

class hresult_category_impl final : public std::error_category {
public:
    [[nodiscard]] const char* name() const noexcept override {
        return "preem.hresult";
    }

    [[nodiscard]] std::string message(int code) const override {
        wchar_t* wide = nullptr;
        const auto chars = ::FormatMessageW(
            FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM |
                FORMAT_MESSAGE_IGNORE_INSERTS,
            nullptr,
            static_cast<DWORD>(code),
            MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT),
            reinterpret_cast<LPWSTR>(&wide),
            0,
            nullptr);

        if (chars == 0 || wide == nullptr) {
            return std::format("HRESULT 0x{:08X}", static_cast<unsigned>(code));
        }

        std::string narrow;
        const int needed = ::WideCharToMultiByte(
            CP_UTF8, 0, wide, static_cast<int>(chars),
            nullptr, 0, nullptr, nullptr);
        if (needed > 0) {
            narrow.resize(static_cast<std::size_t>(needed));
            ::WideCharToMultiByte(
                CP_UTF8, 0, wide, static_cast<int>(chars),
                narrow.data(), needed, nullptr, nullptr);
        }
        ::LocalFree(wide);

        // FormatMessage trailing CRLF + nokta ekler — log satırını kirletir.
        while (!narrow.empty() &&
               (narrow.back() == '\r' || narrow.back() == '\n' ||
                narrow.back() == ' ' || narrow.back() == '.')) {
            narrow.pop_back();
        }
        return narrow;
    }
};

}  // namespace

const std::error_category& hresult_category() noexcept {
    static const hresult_category_impl instance{};
    return instance;
}

void throw_hresult(long hr, std::string_view context, std::source_location loc) {
    throw std::system_error{
        make_hresult(hr),
        std::format("{} [{}:{}]", context, loc.file_name(), loc.line())};
}

void throw_last_error(std::string_view context, std::source_location loc) {
    const auto err = static_cast<int>(::GetLastError());
    throw std::system_error{
        err, std::system_category(),
        std::format("{} [{}:{}]", context, loc.file_name(), loc.line())};
}

}  // namespace preem
