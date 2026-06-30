#include "preem/filter_port.hpp"

#include "preem/error.hpp"

#include <Windows.h>
#include <fltUser.h>

#include <stdexcept>
#include <string>

#pragma comment(lib, "FltLib.lib")

namespace preem {

filter_port::filter_port(std::wstring_view port_name) {
    const std::wstring name{port_name};

    HANDLE raw = nullptr;
    const HRESULT hr = ::FilterConnectCommunicationPort(
        name.c_str(),
        0,
        nullptr,
        0,
        nullptr,
        &raw);
    if (FAILED(hr)) {
        throw_hresult(hr, "FilterConnectCommunicationPort");
    }
    handle_.reset(raw);
}

std::span<const std::byte>
filter_port::next_message(std::span<std::byte> buffer) {
    if (buffer.size() < sizeof(FILTER_MESSAGE_HEADER)) {
        throw std::invalid_argument{
            "filter_port::next_message: buffer < FILTER_MESSAGE_HEADER"};
    }

    // std::byte aliasing açısından exempt; reinterpret_cast burada legal.
    const HRESULT hr = ::FilterGetMessage(
        handle_.get(),
        reinterpret_cast<PFILTER_MESSAGE_HEADER>(buffer.data()),
        static_cast<DWORD>(buffer.size()),
        nullptr);

    // Disconnect / abort sinyali — normal sonlanma sayılır.
    if (hr == HRESULT_FROM_WIN32(ERROR_OPERATION_ABORTED) ||
        hr == HRESULT_FROM_WIN32(ERROR_INVALID_HANDLE)) {
        return {};
    }
    if (FAILED(hr)) {
        throw_hresult(hr, "FilterGetMessage");
    }

    return buffer.subspan(sizeof(FILTER_MESSAGE_HEADER));
}

}  // namespace preem
