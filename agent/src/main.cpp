#include "preem/agent.hpp"
#include "preem/console_sink.hpp"
#include "preem/json_sink.hpp"

#include <Windows.h>

#include <atomic>
#include <exception>
#include <filesystem>
#include <iostream>
#include <memory>
#include <string>
#include <string_view>
#include <utility>

namespace {

// Console handler farklı thread'de tetiklenir; atomic erişim zorunlu.
std::atomic<preem::agent*> g_active_agent{nullptr};

BOOL WINAPI console_ctrl_handler(DWORD type) noexcept {
    switch (type) {
        case CTRL_C_EVENT:
        case CTRL_BREAK_EVENT:
        case CTRL_CLOSE_EVENT:
        case CTRL_LOGOFF_EVENT:
        case CTRL_SHUTDOWN_EVENT:
            if (auto* a = g_active_agent.load(std::memory_order_acquire)) {
                a->stop();
            }
            return TRUE;
        default:
            return FALSE;
    }
}

struct cli_options {
    std::filesystem::path json_path{};
    bool console_enabled = true;
    bool help            = false;
};

[[nodiscard]] cli_options
parse_cli(int argc, wchar_t* argv[]) {
    cli_options opt{};
    for (int i = 1; i < argc; ++i) {
        const std::wstring_view arg{argv[i]};
        if ((arg == L"--json" || arg == L"-j") && i + 1 < argc) {
            opt.json_path = argv[++i];
        } else if (arg == L"--no-console") {
            opt.console_enabled = false;
        } else if (arg == L"--help" || arg == L"-h") {
            opt.help = true;
        }
    }
    return opt;
}

void print_help() {
    std::cout <<
        "PreemAgent — Preem EDR kullanıcı-modu tüketicisi.\n"
        "\n"
        "Kullanım:\n"
        "  PreemAgent [--json <path>] [--no-console]\n"
        "\n"
        "Seçenekler:\n"
        "  -j, --json <path>   NDJSON dosya sink'i (auto-rotation @ 64 MiB).\n"
        "      --no-console    Konsol sink'ini devre dışı bırak.\n"
        "  -h, --help          Bu yardımı yazar.\n";
}

}  // namespace

int wmain(int argc, wchar_t* argv[]) {
    ::SetConsoleOutputCP(CP_UTF8);

    const auto opt = parse_cli(argc, argv);
    if (opt.help) {
        print_help();
        return 0;
    }

    try {
        preem::agent agent{preem::agent::config{}};

        if (opt.console_enabled) {
            agent.add_sink(std::make_unique<preem::console_sink>());
        }
        if (!opt.json_path.empty()) {
            agent.add_sink(std::make_unique<preem::json_sink>(
                preem::json_sink::config{ .path = opt.json_path }));
        }

        g_active_agent.store(&agent, std::memory_order_release);
        ::SetConsoleCtrlHandler(console_ctrl_handler, TRUE);

        std::cout << "[Preem] Agent başladı (\\PreemPort). Ctrl+C ile çık.\n"
                  << std::flush;
        agent.run();

        ::SetConsoleCtrlHandler(console_ctrl_handler, FALSE);
        g_active_agent.store(nullptr, std::memory_order_release);

        std::cout << "[Preem] Agent kapandı.\n" << std::flush;
        return 0;
    } catch (const std::exception& ex) {
        std::cerr << "[Preem] fatal: " << ex.what() << '\n';
        return 1;
    } catch (...) {
        std::cerr << "[Preem] fatal: bilinmeyen istisna\n";
        return 1;
    }
}
