#include "preem/json_sink.hpp"

#include <Windows.h>

#include <chrono>
#include <format>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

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

void
append_json_escaped(std::string& out, std::string_view s) {
    out.reserve(out.size() + s.size() + 2);
    out.push_back('"');
    for (const char c : s) {
        switch (c) {
            case '"':  out.append(R"(\")");  break;
            case '\\': out.append(R"(\\)");  break;
            case '\b': out.append(R"(\b)");  break;
            case '\f': out.append(R"(\f)");  break;
            case '\n': out.append(R"(\n)");  break;
            case '\r': out.append(R"(\r)");  break;
            case '\t': out.append(R"(\t)");  break;
            default:
                if (static_cast<unsigned char>(c) < 0x20) {
                    out += std::format(R"(\u{:04x})", static_cast<unsigned>(c));
                } else {
                    out.push_back(c);
                }
        }
    }
    out.push_back('"');
}

void
append_json_escaped(std::string& out, std::wstring_view wide) {
    append_json_escaped(out, to_utf8(wide));
}

[[nodiscard]] std::string
format_iso8601(event_time tp) {
    try {
        return std::format("{:%Y-%m-%dT%H:%M:%S}Z",
            std::chrono::floor<std::chrono::milliseconds>(tp));
    } catch (...) {
        return "1970-01-01T00:00:00.000Z";
    }
}

void
append_header(std::string& out, const event_common& c, std::string_view type_tag) {
    out += R"({"type":)";
    append_json_escaped(out, type_tag);
    out += std::format(
        R"(,"ts":"{}","pid":{},"ppid":{},"tid":{})",
        format_iso8601(c.timestamp),
        c.process_id, c.parent_process_id, c.thread_id);
}

struct json_visitor {
    std::string out;

    void operator()(const process_create_event& e) {
        append_header(out, e.common, "process_create");
        out += std::format(R"(,"session":{},"image":)", e.session_id);
        append_json_escaped(out, e.image_path);
        out += R"(,"cmdline":)";
        append_json_escaped(out, e.command_line);
        out += "}\n";
    }

    void operator()(const process_terminate_event& e) {
        append_header(out, e.common, "process_terminate");
        out += std::format(R"(,"exit_status":{}}})", e.exit_status);
        out += '\n';
    }

    void operator()(const image_load_event& e) {
        append_header(out, e.common, "image_load");
        out += std::format(
            R"(,"base":{},"size":{},"sig_level":{},"sig_type":{},"system":{},"reflective":{},"image":)",
            e.image_base, e.image_size, e.signature_level, e.signature_type,
            e.system_mode ? "true" : "false",
            e.reflective  ? "true" : "false");
        append_json_escaped(out, e.image_path);
        out += "}\n";
    }

    void operator()(const file_create_event& e) {
        append_header(out, e.common, "file_create");
        using namespace std::string_view_literals;
        const auto disp = [&] {
            switch (e.information_code) {
                case file_disposition::created:        return "created"sv;
                case file_disposition::opened:         return "opened"sv;
                case file_disposition::overwritten:    return "overwritten"sv;
                case file_disposition::superseded:     return "superseded"sv;
                case file_disposition::exists:         return "exists"sv;
                case file_disposition::does_not_exist: return "does_not_exist"sv;
            }
            return "unknown"sv;
        }();
        out += std::format(
            R"(,"desired_access":{},"options":{},"disposition":{},"attributes":{},"share":{},"outcome":"{}","status":{},"path":)",
            e.desired_access, e.create_options, e.create_disposition,
            e.file_attributes, e.share_access, disp, e.status);
        append_json_escaped(out, e.file_path);
        out += "}\n";
    }

    void operator()(const object_access_event& e) {
        append_header(out, e.common, "object_access");
        using namespace std::string_view_literals;
        const auto kind = (e.kind == object_kind::process) ? "process"sv : "thread"sv;
        const auto op   = (e.operation == object_operation::create) ? "open"sv : "duplicate"sv;
        out += std::format(
            R"(,"kind":"{}","op":"{}","target_pid":{},"target_tid":{},"orig_access":{},"granted_access":{},"stripped":{}}})",
            kind, op, e.target_pid, e.target_tid,
            e.original_access, e.granted_access,
            e.stripped ? "true" : "false");
        out += '\n';
    }
};

}  // namespace

json_sink::json_sink(config cfg) : cfg_{std::move(cfg)} {
    if (auto parent = cfg_.path.parent_path(); !parent.empty()) {
        std::error_code ec;
        std::filesystem::create_directories(parent, ec);
    }
    open_stream();
}

void json_sink::open_stream() {
    stream_.open(cfg_.path,
                 std::ios::out | std::ios::app | std::ios::binary);
    if (!stream_.is_open()) {
        throw std::runtime_error{
            std::format("json_sink: dosya açılamadı: {}", cfg_.path.string())};
    }
    std::error_code ec;
    const auto sz = std::filesystem::file_size(cfg_.path, ec);
    current_bytes_ = ec ? 0 : sz;
}

void json_sink::rotate_locked() {
    namespace fs = std::filesystem;

    stream_.close();

    const auto& base = cfg_.path;
    const auto  stem = base.stem().string();
    const auto  ext  = base.extension().string();
    const auto  dir  = base.parent_path();

    auto numbered = [&](std::uint8_t n) {
        return dir / fs::path{std::format("{}.{}{}", stem, n, ext)};
    };

    std::error_code ec;
    if (cfg_.max_history_files > 0) {
        fs::remove(numbered(cfg_.max_history_files), ec);
        for (std::uint8_t i = cfg_.max_history_files; i > 1; --i) {
            fs::rename(numbered(static_cast<std::uint8_t>(i - 1)),
                       numbered(i), ec);
        }
        fs::rename(base, numbered(1), ec);
    } else {
        fs::remove(base, ec);
    }

    current_bytes_ = 0;
    open_stream();
}

void json_sink::on_event(const event& evt) {
    json_visitor visitor{};
    std::visit(visitor, evt);

    const std::lock_guard lock{write_mutex_};
    if (current_bytes_ + visitor.out.size() > cfg_.max_bytes_per_file) {
        rotate_locked();
    }
    stream_.write(visitor.out.data(),
                  static_cast<std::streamsize>(visitor.out.size()));
    stream_.flush();
    current_bytes_ += visitor.out.size();
}

}  // namespace preem
