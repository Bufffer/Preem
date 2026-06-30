#include "preem/event_parser.hpp"

// Kernel ile paylaşılan wire-format. `#pragma pack(push, 4)` Protocol.h
// içinde — user-mode tarafında da aynı paketleme uygulanır.
#include "Protocol.h"

#include <algorithm>
#include <chrono>
#include <cstring>

namespace preem {

namespace {

// FILETIME (100ns since 1601-01-01) <-> Unix epoch farkı.
constexpr std::uint64_t k_filetime_unix_delta_100ns = 116'444'736'000'000'000ULL;

[[nodiscard]] event_time
from_filetime_100ns(std::uint64_t ticks) noexcept {
    if (ticks <= k_filetime_unix_delta_100ns) {
        return event_clock::time_point{};
    }
    const std::uint64_t unix_100ns = ticks - k_filetime_unix_delta_100ns;
    return event_clock::time_point{
        std::chrono::duration_cast<event_clock::duration>(
            std::chrono::nanoseconds{unix_100ns * 100})};
}

// `memcpy`-tabanlı tip-pun: strict aliasing guarantee'si verir; pack 4
// layout'a sadık kalır.
template <typename T>
[[nodiscard]] bool
load_pod(std::span<const std::byte> src, T& dst) noexcept {
    if (src.size() < sizeof(T)) {
        return false;
    }
    std::memcpy(&dst, src.data(), sizeof(T));
    return true;
}

[[nodiscard]] event_common
common_from(const PREEM_EVENT_HEADER& h) noexcept {
    return {
        .version           = h.Version,
        .timestamp         = from_filetime_100ns(h.TimestampSysTime100ns),
        .process_id        = h.ProcessId,
        .parent_process_id = h.ParentProcessId,
        .thread_id         = h.ThreadId,
    };
}

[[nodiscard]] std::wstring
read_fixed_wstring(const wchar_t* buffer,
                   std::uint32_t  length,
                   std::uint32_t  capacity) {
    if (buffer == nullptr || length == 0) {
        return {};
    }
    const std::uint32_t safe = std::min(length, capacity);
    return std::wstring{buffer, buffer + safe};
}

[[nodiscard]] std::optional<event>
parse_process_create(std::span<const std::byte> payload) {
    PREEM_PROCESS_CREATE_EVENT raw{};
    if (!load_pod(payload, raw)) {
        return std::nullopt;
    }
    return process_create_event{
        .common       = common_from(raw.Header),
        .session_id   = raw.SessionId,
        .image_path   = read_fixed_wstring(raw.ImagePath,
                                           raw.ImagePathLength,
                                           PREEM_MAX_PATH - 1),
        .command_line = read_fixed_wstring(raw.CommandLine,
                                           raw.CommandLineLength,
                                           PREEM_MAX_CMDLINE - 1),
    };
}

[[nodiscard]] std::optional<event>
parse_process_terminate(std::span<const std::byte> payload) {
    PREEM_PROCESS_TERMINATE_EVENT raw{};
    if (!load_pod(payload, raw)) {
        return std::nullopt;
    }
    return process_terminate_event{
        .common      = common_from(raw.Header),
        .exit_status = raw.ExitStatus,
    };
}

[[nodiscard]] std::optional<event>
parse_image_load(std::span<const std::byte> payload) {
    PREEM_IMAGE_LOAD_EVENT raw{};
    if (!load_pod(payload, raw)) {
        return std::nullopt;
    }
    return image_load_event{
        .common          = common_from(raw.Header),
        .image_base      = raw.ImageBase,
        .image_size      = raw.ImageSize,
        .signature_level = raw.SignatureLevel,
        .signature_type  = raw.SignatureType,
        .system_mode     = raw.SystemModeImage != 0,
        .reflective      = raw.Reflective != 0,
        .image_path      = read_fixed_wstring(raw.ImagePath,
                                              raw.ImagePathLength,
                                              PREEM_MAX_PATH - 1),
    };
}

[[nodiscard]] std::optional<event>
parse_file_create(std::span<const std::byte> payload) {
    PREEM_FILE_CREATE_EVENT raw{};
    if (!load_pod(payload, raw)) {
        return std::nullopt;
    }
    return file_create_event{
        .common             = common_from(raw.Header),
        .desired_access     = raw.DesiredAccess,
        .create_options     = raw.CreateOptions,
        .create_disposition = raw.CreateDisposition,
        .file_attributes    = raw.FileAttributes,
        .share_access       = raw.ShareAccess,
        .information_code   = static_cast<file_disposition>(raw.InformationCode),
        .status             = raw.Status,
        .file_path          = read_fixed_wstring(raw.FilePath,
                                                 raw.FilePathLength,
                                                 PREEM_MAX_PATH - 1),
    };
}

[[nodiscard]] std::optional<event>
parse_object_access(std::span<const std::byte> payload) {
    PREEM_OBJECT_ACCESS_EVENT raw{};
    if (!load_pod(payload, raw)) {
        return std::nullopt;
    }
    return object_access_event{
        .common          = common_from(raw.Header),
        .target_pid      = raw.TargetPid,
        .target_tid      = raw.TargetTid,
        .original_access = raw.OriginalAccess,
        .granted_access  = raw.GrantedAccess,
        .kind            = static_cast<object_kind>(raw.ObjectKind),
        .operation       = static_cast<object_operation>(raw.Operation),
        .stripped        = raw.Stripped != 0,
    };
}

}  // namespace

std::optional<event>
parse_event(std::span<const std::byte> payload) noexcept {
    try {
        PREEM_EVENT_HEADER header{};
        if (!load_pod(payload, header)) {
            return std::nullopt;
        }
        if (header.Version != PREEM_PROTOCOL_VERSION) {
            return std::nullopt;
        }
        if (payload.size() < header.Size) {
            return std::nullopt;
        }

        switch (static_cast<event_type>(header.Type)) {
            case event_type::process_create:
                return parse_process_create(payload);
            case event_type::process_terminate:
                return parse_process_terminate(payload);
            case event_type::image_load:
                return parse_image_load(payload);
            case event_type::file_create:
                return parse_file_create(payload);
            case event_type::object_access:
                return parse_object_access(payload);
        }
        return std::nullopt;
    } catch (...) {
        // Allocator / wstring oom — sessizce drop; üst katman policy.
        return std::nullopt;
    }
}

}  // namespace preem
