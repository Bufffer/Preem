// Preem.h — driver-internal definitions.
// Sadece kernel-mode kaynak dosyaları tarafından dahil edilmelidir.

#pragma once

// _KERNEL_MODE driver toolset / vcxproj tarafından tanımlanır; burada
// tekrar tanımlamak reserved-macro uyarısı doğurur (warning C4117).

#include <ntifs.h>
#include <fltKernel.h>
#include <ntstrsafe.h>

// ntifs.h bazı kernel SKU'larında PsGetProcessSessionId prototype'ı için
// koşullu guard kullanıyor; modüllerimizin görmesi için extern declare.
NTKERNELAPI
ULONG
PsGetProcessSessionId(
    _In_ PEPROCESS Process
);

#include "../shared/Protocol.h"

// ---------------------------------------------------------------------------
// Globals — Driver.c içinde tanımlı, diğer çeviri birimlerinde extern.
// ---------------------------------------------------------------------------
extern PFLT_FILTER  g_Filter;
extern PFLT_PORT    g_ServerPort;
extern PFLT_PORT    g_ClientPort;
extern volatile LONG g_AgentPid;
extern EX_PUSH_LOCK g_PortLock;
extern PVOID        g_ObRegHandle;

// ---------------------------------------------------------------------------
// Driver.c
// ---------------------------------------------------------------------------
DRIVER_INITIALIZE DriverEntry;

NTSTATUS
PreemUnload(
    _In_ FLT_FILTER_UNLOAD_FLAGS Flags
);

// ---------------------------------------------------------------------------
// Communication.c
// ---------------------------------------------------------------------------
NTSTATUS PreemInitializeCommunication(VOID);
VOID     PreemTeardownCommunication(VOID);

NTSTATUS
PreemSendEvent(
    _In_reads_bytes_(Size) PVOID Event,
    _In_ ULONG Size
);

NTSTATUS
PreemConnectNotify(
    _In_ PFLT_PORT ClientPort,
    _In_opt_ PVOID ServerCookie,
    _In_reads_bytes_opt_(SizeOfContext) PVOID ConnectionContext,
    _In_ ULONG SizeOfContext,
    _Outptr_result_maybenull_ PVOID *ConnectionCookie
);

VOID
PreemDisconnectNotify(
    _In_opt_ PVOID ConnectionCookie
);

NTSTATUS
PreemMessageNotify(
    _In_opt_ PVOID PortCookie,
    _In_reads_bytes_opt_(InputBufferLength) PVOID InputBuffer,
    _In_ ULONG InputBufferLength,
    _Out_writes_bytes_to_opt_(OutputBufferLength, *ReturnOutputBufferLength) PVOID OutputBuffer,
    _In_ ULONG OutputBufferLength,
    _Out_ PULONG ReturnOutputBufferLength
);

// ---------------------------------------------------------------------------
// ProcessNotify.c
// ---------------------------------------------------------------------------
VOID
PreemProcessNotifyEx(
    _Inout_ PEPROCESS Process,
    _In_ HANDLE ProcessId,
    _Inout_opt_ PPS_CREATE_NOTIFY_INFO CreateInfo
);

// ---------------------------------------------------------------------------
// ImageNotify.c
// ---------------------------------------------------------------------------
VOID
PreemImageLoadNotify(
    _In_opt_ PUNICODE_STRING FullImageName,
    _In_ HANDLE ProcessId,
    _In_ PIMAGE_INFO ImageInfo
);

// ---------------------------------------------------------------------------
// ObCallbacks.c
// ---------------------------------------------------------------------------
NTSTATUS PreemRegisterObCallbacks(VOID);
VOID     PreemUnregisterObCallbacks(VOID);

OB_PREOP_CALLBACK_STATUS
PreemPreObProcess(
    _In_ PVOID RegistrationContext,
    _Inout_ POB_PRE_OPERATION_INFORMATION OperationInformation
);

OB_PREOP_CALLBACK_STATUS
PreemPreObThread(
    _In_ PVOID RegistrationContext,
    _Inout_ POB_PRE_OPERATION_INFORMATION OperationInformation
);

// ---------------------------------------------------------------------------
// FsCallbacks.c — IRP_MJ_CREATE post-callback.
// ---------------------------------------------------------------------------
FLT_POSTOP_CALLBACK_STATUS
PreemPostCreate(
    _Inout_ PFLT_CALLBACK_DATA Data,
    _In_    PCFLT_RELATED_OBJECTS FltObjects,
    _In_opt_ PVOID CompletionContext,
    _In_    FLT_POST_OPERATION_FLAGS Flags
);

// ---------------------------------------------------------------------------
// Util.c — kernel-internal helpers (event pools, event building, string copy).
// ---------------------------------------------------------------------------

// Hot-path event allocator kimlikleri. LOOKASIDE_LIST_EX tabanlı ön ısıtılmış
// pool'lardan ayırma yapar; ExAllocatePool2 yolundaki global pool lock'unu
// ve fragmentasyonu by-pass eder. Her allocate zero-initialize edilir
// (kernel info-leak'i engellemek için).
typedef enum _PREEM_EVENT_POOL_KIND {
    PreemEventPoolProcessCreate = 0,
    PreemEventPoolImageLoad     = 1,
    PreemEventPoolFileCreate    = 2,
    PreemEventPoolKindCount
} PREEM_EVENT_POOL_KIND;

_IRQL_requires_max_(PASSIVE_LEVEL)
NTSTATUS PreemInitializeEventPools(VOID);

_IRQL_requires_max_(PASSIVE_LEVEL)
VOID PreemTeardownEventPools(VOID);

_IRQL_requires_max_(DISPATCH_LEVEL)
_Ret_maybenull_
PVOID
PreemAllocateEvent(
    _In_ PREEM_EVENT_POOL_KIND Kind
);

_IRQL_requires_max_(DISPATCH_LEVEL)
VOID
PreemFreeEvent(
    _In_ PREEM_EVENT_POOL_KIND Kind,
    _In_ PVOID Event
);

// Kullanıcı-modu ajana stream edilecek event header'ını ortak şekilde doldurur.
// Çağırıcı yalnızca payload-spesifik alanları set eder. PASSIVE_LEVEL.
_IRQL_requires_max_(APC_LEVEL)
VOID
PreemFillEventHeader(
    _Out_ PREEM_EVENT_HEADER *Header,
    _In_  UINT32 Type,
    _In_  UINT32 TotalSize,
    _In_  ULONG  ProcessId,
    _In_  ULONG  ParentProcessId
);

// UNICODE_STRING'i sabit-boyutlu, NUL-terminated wide buffer'a güvenli kopyalar.
// Geri dönüş: kopyalanan WCHAR sayısı (NUL hariç). Source NULL/boş ise 0 döner.
// Destination her zaman MaxChars >= 1 koşulunda NUL ile başlatılır.
_IRQL_requires_max_(APC_LEVEL)
ULONG
PreemCopyUnicode(
    _In_opt_ PCUNICODE_STRING Source,
    _Out_writes_z_(MaxChars) PWCHAR Destination,
    _In_ ULONG MaxChars
);
