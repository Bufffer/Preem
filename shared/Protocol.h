// Protocol.h — Preem kernel <-> user-mode wire format.
// Bu başlık hem kernel sürücüsü hem de kullanıcı modu ajanı tarafından dahil edilir.
// Saf C uyumlu kalmalıdır (no STL, no namespaces).

#pragma once

#ifdef _KERNEL_MODE
    // Kernel: ntifs.h zaten UINT32/UINT64 tanımlar.
#else
    #include <stdint.h>
    typedef uint32_t UINT32;
    typedef uint64_t UINT64;
    typedef wchar_t  WCHAR;
#endif

#define PREEM_PORT_NAME             L"\\PreemPort"
#define PREEM_PROTOCOL_VERSION      1u

#define PREEM_MAX_PATH              520u    // wchar count
#define PREEM_MAX_CMDLINE           1024u   // wchar count
#define PREEM_POOL_TAG              'eerP'  // displays as "Pree" (little-endian)

typedef enum _PREEM_EVENT_TYPE {
    PreemEventProcessCreate    = 1,
    PreemEventProcessTerminate = 2,
    PreemEventImageLoad        = 3,
    PreemEventFileCreate       = 4,
    PreemEventNetworkConnect   = 5,   // future
    PreemEventObjectAccess     = 6,
} PREEM_EVENT_TYPE;

// Object kind discriminator for PREEM_OBJECT_ACCESS_EVENT.ObjectKind
#define PREEM_OBJECT_KIND_PROCESS   1u
#define PREEM_OBJECT_KIND_THREAD    2u

// Operation discriminator for PREEM_OBJECT_ACCESS_EVENT.Operation
#define PREEM_OBJECT_OP_CREATE      1u
#define PREEM_OBJECT_OP_DUPLICATE   2u

// Disposition outcomes for PREEM_FILE_CREATE_EVENT.InformationCode.
// IO_STATUS_BLOCK.Information değerleriyle bire bir uyumlu.
#define PREEM_FILE_INFO_SUPERSEDED      0u
#define PREEM_FILE_INFO_OPENED          1u
#define PREEM_FILE_INFO_CREATED         2u
#define PREEM_FILE_INFO_OVERWRITTEN     3u
#define PREEM_FILE_INFO_EXISTS          4u
#define PREEM_FILE_INFO_DOES_NOT_EXIST  5u

#pragma pack(push, 4)

typedef struct _PREEM_EVENT_HEADER {
    UINT32 Version;            // = PREEM_PROTOCOL_VERSION
    UINT32 Type;               // PREEM_EVENT_TYPE
    UINT32 Size;               // total bytes including header
    UINT32 ProcessId;
    UINT32 ParentProcessId;
    UINT32 ThreadId;
    UINT64 TimestampSysTime100ns;  // KeQuerySystemTimePrecise
} PREEM_EVENT_HEADER, *PPREEM_EVENT_HEADER;

typedef struct _PREEM_PROCESS_CREATE_EVENT {
    PREEM_EVENT_HEADER Header;
    UINT32 SessionId;
    UINT32 ImagePathLength;        // wchar count, NOT including terminator
    UINT32 CommandLineLength;      // wchar count, NOT including terminator
    WCHAR  ImagePath[PREEM_MAX_PATH];
    WCHAR  CommandLine[PREEM_MAX_CMDLINE];
} PREEM_PROCESS_CREATE_EVENT, *PPREEM_PROCESS_CREATE_EVENT;

typedef struct _PREEM_PROCESS_TERMINATE_EVENT {
    PREEM_EVENT_HEADER Header;
    UINT32 ExitStatus;
    UINT32 _Reserved;
} PREEM_PROCESS_TERMINATE_EVENT, *PPREEM_PROCESS_TERMINATE_EVENT;

typedef struct _PREEM_IMAGE_LOAD_EVENT {
    PREEM_EVENT_HEADER Header;
    UINT64 ImageBase;
    UINT64 ImageSize;
    UINT32 SignatureLevel;     // SE_SIGNING_LEVEL_*
    UINT32 SignatureType;      // PsProtectedSignerXxx
    UINT32 SystemModeImage;    // 1 if kernel-mode image
    UINT32 Reflective;         // 1 if FileObject was NULL (memory-mapped)
    UINT32 ImagePathLength;
    UINT32 _Pad;
    WCHAR  ImagePath[PREEM_MAX_PATH];
} PREEM_IMAGE_LOAD_EVENT, *PPREEM_IMAGE_LOAD_EVENT;

typedef struct _PREEM_FILE_CREATE_EVENT {
    PREEM_EVENT_HEADER Header;     // ProcessId/ThreadId of the requesting process
    UINT32 DesiredAccess;          // IRP_MJ_CREATE SecurityContext->DesiredAccess
    UINT32 CreateOptions;          // FILE_DIRECTORY_FILE, FILE_DELETE_ON_CLOSE, ...
    UINT32 CreateDisposition;      // FILE_OPEN, FILE_CREATE, FILE_OVERWRITE_IF, ...
    UINT32 FileAttributes;
    UINT32 ShareAccess;
    UINT32 InformationCode;        // PREEM_FILE_INFO_*  (post-create yalnız)
    UINT32 Status;                 // NTSTATUS, post-create
    UINT32 FilePathLength;         // wchar count, NOT including terminator
    UINT32 _Pad;
    WCHAR  FilePath[PREEM_MAX_PATH];
} PREEM_FILE_CREATE_EVENT, *PPREEM_FILE_CREATE_EVENT;

typedef struct _PREEM_OBJECT_ACCESS_EVENT {
    PREEM_EVENT_HEADER Header;     // ProcessId/ThreadId of the source (caller)
    UINT32 TargetPid;
    UINT32 TargetTid;              // 0 if process handle
    UINT32 OriginalAccess;         // before stripping
    UINT32 GrantedAccess;          // after stripping
    UINT32 ObjectKind;             // PREEM_OBJECT_KIND_*
    UINT32 Operation;              // PREEM_OBJECT_OP_*
    UINT32 Stripped;               // 1 if dangerous bits were removed
    UINT32 _Pad;
} PREEM_OBJECT_ACCESS_EVENT, *PPREEM_OBJECT_ACCESS_EVENT;

#pragma pack(pop)
