#include "preem/console_sink.hpp"

#include <Windows.h>

#include <chrono>
#include <format>
#include <iostream>
#include <string>
#include <string_view>

namespace preem {

namespace {

[[nodiscard]] std::string
to_utf8(std::wstring_view wide) {
    if (wide.empty()) {
        return {};
    }
    const int needed = ::WideCharToMultiByte(
        CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()),
        nullptr, 0, nullptr, nullptr);
    if (needed <= 0) {
        return {};
    }
    std::string out(static_cast<std::size_t>(needed), '\0');
    ::WideCharToMultiByte(
        CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()),
        out.data(), needed, nullptr, nullptr);
    return out;
}

[[nodiscard]] std::string
format_time(event_time tp) {
    // current_zone() tz database yoksa runtime_error fırlatır — fallback UTC.
    try {
        const std::chrono::zoned_time local{std::chrono::current_zone(), tp};
        return std::format("{:%H:%M:%S}", local);
    } catch (...) {
        return std::format("{:%H:%M:%S}",
            std::chrono::floor<std::chrono::milliseconds>(tp));
    }
}

struct event_formatter {
    [[nodiscard]] std::string operator()(const process_create_event& e) const {
        const auto cmd = to_utf8(e.command_line);
        auto line = std::format(
            "[+] {} CREATE  pid={:<6} ppid={:<6} sid={} {}",
            format_time(e.common.timestamp),
            e.common.process_id, e.common.parent_process_id,
            e.session_id, to_utf8(e.image_path));
        if (!cmd.empty()) {
            line += std::format("\n    cmdline: {}", cmd);
        }
        return line;
    }

    [[nodiscard]] std::string operator()(const process_terminate_event& e) const {
        return std::format(
            "[-] {} EXIT    pid={:<6} status=0x{:08X}",
            format_time(e.common.timestamp),
            e.common.process_id, e.exit_status);
    }

    [[nodiscard]] std::string operator()(const image_load_event& e) const {
        using namespace std::string_view_literals;
        const auto tag  = e.system_mode ? "SYS"sv : "USR"sv;
        const auto refl = e.reflective  ? " [REFLECTIVE]"sv : ""sv;
        return std::format(
            "[~] {} IMAGE   pid={:<6} {} sigLvl={} base=0x{:X}{} {}",
            format_time(e.common.timestamp),
            e.common.process_id, tag,
            e.signature_level, e.image_base, refl,
            to_utf8(e.image_path));
    }

    [[nodiscard]] std::string operator()(const file_create_event& e) const {
        using namespace std::string_view_literals;
        auto disp = [&] {
            switch (e.information_code) {
                case file_disposition::created:        return "CRTD"sv;
                case file_disposition::opened:         return "OPEN"sv;
                case file_disposition::overwritten:    return "OVRW"sv;
                case file_disposition::superseded:     return "SPRS"sv;
                case file_disposition::exists:         return "EXST"sv;
                case file_disposition::does_not_exist: return "NFND"sv;
            }
            return "????"sv;
        }();
        const auto fail = (e.status & 0xC0000000u) != 0u ? " [FAIL]"sv : ""sv;
        return std::format(
            "[?] {} FILE    pid={:<6} {} access=0x{:08X} status=0x{:08X}{} {}",
            format_time(e.common.timestamp),
            e.common.process_id, disp,
            e.desired_access, e.status, fail,
            to_utf8(e.file_path));
    }

    [[nodiscard]] std::string operator()(const object_access_event& e) const {
        using namespace std::string_view_literals;
        const auto kind = (e.kind == object_kind::process) ? "PROC"sv : "THRD"sv;
        const auto op   = (e.operation == object_operation::create) ? "OPEN"sv : "DUP "sv;
        const auto strp = e.stripped ? " [STRIPPED]"sv : ""sv;

        if (e.kind == object_kind::process) {
            return std::format(
                "[!] {} OBJ {} {} src={:<6} -> tgt={:<6} access=0x{:08X}->0x{:08X}{}",
                format_time(e.common.timestamp), op, kind,
                e.common.process_id, e.target_pid,
                e.original_access, e.granted_access, strp);
        }
        return std::format(
            "[!] {} OBJ {} {} src={:<6} -> tgt={:<6}/tid={:<6} access=0x{:08X}->0x{:08X}{}",
            format_time(e.common.timestamp), op, kind,
            e.common.process_id, e.target_pid, e.target_tid,
            e.original_access, e.granted_access, strp);
    }
};

}  // namespace

void console_sink::on_event(const event& evt) {
    auto line = std::visit(event_formatter{}, evt);
    const std::lock_guard lock{write_mutex_};
    std::cout << line << '\n';
}

}  // namespace preem
