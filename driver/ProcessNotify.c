// ProcessNotify.c — PsSetCreateProcessNotifyRoutineEx callback'i.
//
// Callback PASSIVE_LEVEL'da, oluşturulan process'in parent context'inde çağrılır.
// Yüksek frekanslı bir yol olduğundan event allocation lookaside list üzerinden
// yapılır (Util.c).
//
// Production TODO:
//   - Per-CPU lock-free ring buffer + system worker thread ile drain
//   - Token bilgisi (SID), image hash, signing info zenginleştirme

#include "Preem.h"

static VOID
PreemEmitTerminate(
    _In_ HANDLE ProcessId
)
{
    PREEM_PROCESS_TERMINATE_EVENT term;

    RtlZeroMemory(&term, sizeof(term));

    PreemFillEventHeader(
        &term.Header,
        (UINT32)PreemEventProcessTerminate,
        sizeof(term),
        HandleToUlong(ProcessId),
        0);

    (VOID)PreemSendEvent(&term, sizeof(term));
}

static VOID
PreemEmitCreate(
    _In_ PEPROCESS Process,
    _In_ HANDLE    ProcessId,
    _In_ PPS_CREATE_NOTIFY_INFO CreateInfo
)
{
    PPREEM_PROCESS_CREATE_EVENT evt;

    evt = (PPREEM_PROCESS_CREATE_EVENT)PreemAllocateEvent(
        PreemEventPoolProcessCreate);
    if (evt == NULL)
        return;     // Pool tükenmiş — event'i sessizce drop et.

    PreemFillEventHeader(
        &evt->Header,
        (UINT32)PreemEventProcessCreate,
        sizeof(*evt),
        HandleToUlong(ProcessId),
        HandleToUlong(CreateInfo->ParentProcessId));

    // PsGetProcessSessionId Vista+ ile garantili; PASSIVE_LEVEL OK.
    evt->SessionId = PsGetProcessSessionId(Process);

    evt->ImagePathLength = PreemCopyUnicode(
        CreateInfo->ImageFileName, evt->ImagePath, PREEM_MAX_PATH);

    evt->CommandLineLength = PreemCopyUnicode(
        CreateInfo->CommandLine, evt->CommandLine, PREEM_MAX_CMDLINE);

    (VOID)PreemSendEvent(evt, sizeof(*evt));
    PreemFreeEvent(PreemEventPoolProcessCreate, evt);
}

VOID
PreemProcessNotifyEx(
    _Inout_ PEPROCESS Process,
    _In_ HANDLE ProcessId,
    _Inout_opt_ PPS_CREATE_NOTIFY_INFO CreateInfo
)
{
    PAGED_CODE();

    if (CreateInfo == NULL) {
        PreemEmitTerminate(ProcessId);
    } else {
        PreemEmitCreate(Process, ProcessId, CreateInfo);
    }
}
