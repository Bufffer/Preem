// preem/event.hpp — kernel wire format'ının C++ tarafındaki tipli karşılığı.
//
// Variant kullanımı switch'leri std::visit ile değiştirip yeni event tipi
// eklendiğinde compile-time exhaustiveness sağlar.

#pragma once

#include <chrono>
#include <cstdint>
#include <string>
#include <variant>

namespace preem {

using event_clock = std::chrono::system_clock;
using event_time  = event_clock::time_point;

enum class event_type : std::uint32_t {
    process_create    = 1,
    process_terminate = 2,
    image_load        = 3,
    file_create       = 4,
    object_access     = 6,
};

enum class file_disposition : std::uint32_t {
    superseded     = 0,
    opened         = 1,
    created        = 2,
    overwritten    = 3,
    exists         = 4,
    does_not_exist = 5,
};

enum class object_kind : std::uint32_t {
    process = 1,
    thread  = 2,
};

enum class object_operation : std::uint32_t {
    create    = 1,
    duplicate = 2,
};

struct event_common {
    std::uint32_t version           = 0;
    event_time    timestamp         {};
    std::uint32_t process_id        = 0;
    std::uint32_t parent_process_id = 0;
    std::uint32_t thread_id         = 0;
};

struct process_create_event {
    event_common  common{};
    std::uint32_t session_id = 0;
    std::wstring  image_path;
    std::wstring  command_line;
};

struct process_terminate_event {
    event_common  common{};
    std::uint32_t exit_status = 0;
};

struct image_load_event {
    event_common  common{};
    std::uint64_t image_base      = 0;
    std::uint64_t image_size      = 0;
    std::uint32_t signature_level = 0;
    std::uint32_t signature_type  = 0;
    bool          system_mode     = false;
    bool          reflective      = false;
    std::wstring  image_path;
};

struct file_create_event {
    event_common     common{};
    std::uint32_t    desired_access     = 0;
    std::uint32_t    create_options     = 0;
    std::uint32_t    create_disposition = 0;
    std::uint32_t    file_attributes    = 0;
    std::uint32_t    share_access       = 0;
    file_disposition information_code   = file_disposition::opened;
    std::uint32_t    status             = 0;
    std::wstring     file_path;
};

struct object_access_event {
    event_common     common{};
    std::uint32_t    target_pid      = 0;
    std::uint32_t    target_tid      = 0;
    std::uint32_t    original_access = 0;
    std::uint32_t    granted_access  = 0;
    object_kind      kind            = object_kind::process;
    object_operation operation       = object_operation::create;
    bool             stripped        = false;
};

using event = std::variant<
    process_create_event,
    process_terminate_event,
    image_load_event,
    file_create_event,
    object_access_event>;

}  // namespace preem
