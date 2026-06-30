// Util.c — sürücü içi yardımcılar.
//
// İçerik:
//   ▪ Event pool yönetimi (LOOKASIDE_LIST_EX tabanlı, type-safe enum index).
//   ▪ Event header doldurma (PreemFillEventHeader).
//   ▪ UNICODE_STRING -> sabit-boyut wide buffer kopyalama (PreemCopyUnicode).
//
// Tasarım kararları:
//   ▪ Pool'lar PagedPool — tüm callback'ler PASSIVE_LEVEL'da çalışıyor.
//   ▪ Allocator zero-init yapar: kernel info-leak class'ını kapatır
//     (lookaside ham bellek döndürür; ExAllocatePool2 default zero-init
//     ile bire bir parity sağlıyoruz).
//   ▪ Boyutlar derleme zamanında sabit — koşulda lookaside'ın block size
//     ile yeniden initialize edilmesine gerek yok.

#include "Preem.h"

typedef struct _PREEM_EVENT_POOL {
    SIZE_T              Size;
    LOOKASIDE_LIST_EX   List;
    BOOLEAN             Initialized;
} PREEM_EVENT_POOL;

static PREEM_EVENT_POOL g_EventPools[PreemEventPoolKindCount];

// Derleme zamanında pool boyutlarını sabitle. Index = enum kimliği.
static const SIZE_T g_EventPoolSizes[PreemEventPoolKindCount] = {
    [PreemEventPoolProcessCreate] = sizeof(PREEM_PROCESS_CREATE_EVENT),
    [PreemEventPoolImageLoad]     = sizeof(PREEM_IMAGE_LOAD_EVENT),
    [PreemEventPoolFileCreate]    = sizeof(PREEM_FILE_CREATE_EVENT),
};

_Use_decl_annotations_
NTSTATUS
PreemInitializeEventPools(VOID)
{
    NTSTATUS status;

    PAGED_CODE();

    RtlZeroMemory(g_EventPools, sizeof(g_EventPools));

    for (ULONG i = 0; i < PreemEventPoolKindCount; ++i) {
        g_EventPools[i].Size = g_EventPoolSizes[i];

        status = ExInitializeLookasideListEx(
            &g_EventPools[i].List,
            NULL,                       // Allocate cb (default kullan)
            NULL,                       // Free cb     (default kullan)
            PagedPool,
            0,                          // Flags
            g_EventPoolSizes[i],
            PREEM_POOL_TAG,
            0);                         // Depth (reserved)

        if (!NT_SUCCESS(status)) {
            // Partial init — sahip olduklarımızı temizle ve dönüş yap.
            PreemTeardownEventPools();
            return status;
        }

        g_EventPools[i].Initialized = TRUE;
    }

    return STATUS_SUCCESS;
}

_Use_decl_annotations_
VOID
PreemTeardownEventPools(VOID)
{
    PAGED_CODE();

    for (ULONG i = 0; i < PreemEventPoolKindCount; ++i) {
        if (g_EventPools[i].Initialized) {
            ExDeleteLookasideListEx(&g_EventPools[i].List);
            g_EventPools[i].Initialized = FALSE;
        }
    }
}

_Use_decl_annotations_
PVOID
PreemAllocateEvent(
    PREEM_EVENT_POOL_KIND Kind
)
{
    PVOID p;

    NT_ASSERT((ULONG)Kind < PreemEventPoolKindCount);
    NT_ASSERT(g_EventPools[Kind].Initialized);

    p = ExAllocateFromLookasideListEx(&g_EventPools[Kind].List);
    // Lookaside ham bellek döndürür — kernel info-leak'i engellemek için
    // sıfırla. Ayrıca ExAllocatePool2 ile davranış paritesi sağlar.
    if (p != NULL)
        RtlZeroMemory(p, g_EventPools[Kind].Size);
    return p;
}

_Use_decl_annotations_
VOID
PreemFreeEvent(
    PREEM_EVENT_POOL_KIND Kind,
    PVOID Event
)
{
    NT_ASSERT((ULONG)Kind < PreemEventPoolKindCount);
    NT_ASSERT(g_EventPools[Kind].Initialized);
    NT_ASSERT(Event != NULL);

    ExFreeToLookasideListEx(&g_EventPools[Kind].List, Event);
}

// ---------------------------------------------------------------------------
// Event header & string helpers
// ---------------------------------------------------------------------------

_Use_decl_annotations_
VOID
PreemFillEventHeader(
    PREEM_EVENT_HEADER *Header,
    UINT32 Type,
    UINT32 TotalSize,
    ULONG  ProcessId,
    ULONG  ParentProcessId
)
{
    LARGE_INTEGER ts;

    NT_ASSERT(Header != NULL);

    KeQuerySystemTimePrecise(&ts);

    Header->Version              = PREEM_PROTOCOL_VERSION;
    Header->Type                 = Type;
    Header->Size                 = TotalSize;
    Header->ProcessId            = ProcessId;
    Header->ParentProcessId      = ParentProcessId;
    Header->ThreadId             = HandleToUlong(PsGetCurrentThreadId());
    Header->TimestampSysTime100ns = (UINT64)ts.QuadPart;
}

_Use_decl_annotations_
ULONG
PreemCopyUnicode(
    PCUNICODE_STRING Source,
    PWCHAR Destination,
    ULONG MaxChars
)
{
    ULONG chars;

    NT_ASSERT(Destination != NULL);
    NT_ASSERT(MaxChars > 0);

    Destination[0] = L'\0';

    if (Source == NULL || Source->Buffer == NULL || Source->Length == 0)
        return 0;

    // UNICODE_STRING.Length BYTE; WCHAR sayısına çevir.
    chars = (ULONG)(Source->Length / sizeof(WCHAR));

    // Son indeks NUL için ayrıldığından, MaxChars - 1'e kırp.
    if (chars > MaxChars - 1)
        chars = MaxChars - 1;

    if (chars != 0)
        RtlCopyMemory(Destination, Source->Buffer, chars * sizeof(WCHAR));
    Destination[chars] = L'\0';
    return chars;
}
