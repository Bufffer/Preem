// ObCallbacks.c — ObRegisterCallbacks ile process & thread handle filtreleme.
//
// İki amaca hizmet ediyor:
//   1) Telemetri:   Tehlikeli access mask'lerle handle açma/duplike etme
//                   girişimleri user-mode'a stream edilir (örn. Mimikatz tarzı
//                   PROCESS_VM_READ + LSASS dump tespiti).
//   2) Anti-tamper: Agent process'i (g_AgentPid) hedef olduğunda, tehlikeli
//                   access bit'leri (TERMINATE, VM_WRITE vb.) maskelenip kaldırılır.
//
// IRQL = PASSIVE_LEVEL. Pre-callback access mask'i değiştirebilir.
//
// Process ve thread pre-callback'leri yapısal olarak özdeştir. Tek "common worker"
// içinde topladık; her object türüne özel bilgi (dangerous mask, ObjectKind,
// target identifikasyonu) callback'in kendisinde resolve ediliyor.

#include "Preem.h"

// WDK 26100 kernel header'ları (wdm.h) PROCESS_/THREAD_ access mask'lerinin
// yalnızca bir kısmını kernel mode'da expose ediyor (PROCESS_DUP_HANDLE var,
// PROCESS_VM_READ vb. yok). ObRegisterCallbacks pre-callback'inde aynı bit
// değerlerine ihtiyacımız var; eksik olanları lokal olarak guard altında
// tanımlıyoruz — wdm.h'nin verdiklerini yeniden tanımlamak C4005 doğurur.
#ifndef PROCESS_TERMINATE
#define PROCESS_TERMINATE          0x0001
#endif
#ifndef PROCESS_CREATE_THREAD
#define PROCESS_CREATE_THREAD      0x0002
#endif
#ifndef PROCESS_VM_OPERATION
#define PROCESS_VM_OPERATION       0x0008
#endif
#ifndef PROCESS_VM_READ
#define PROCESS_VM_READ            0x0010
#endif
#ifndef PROCESS_VM_WRITE
#define PROCESS_VM_WRITE           0x0020
#endif
#ifndef PROCESS_DUP_HANDLE
#define PROCESS_DUP_HANDLE         0x0040
#endif
#ifndef PROCESS_SET_INFORMATION
#define PROCESS_SET_INFORMATION    0x0200
#endif
#ifndef PROCESS_SUSPEND_RESUME
#define PROCESS_SUSPEND_RESUME     0x0800
#endif
#ifndef THREAD_SET_THREAD_TOKEN
#define THREAD_SET_THREAD_TOKEN    0x0080
#endif
#ifndef THREAD_DIRECT_IMPERSONATION
#define THREAD_DIRECT_IMPERSONATION 0x0200
#endif

PVOID g_ObRegHandle = NULL;

// Mimikatz / cred-dump tarzı saldırılarda istenen process access bit'leri.
#define PREEM_DANGEROUS_PROC_ACCESS                                        \
    (PROCESS_VM_READ | PROCESS_VM_WRITE | PROCESS_VM_OPERATION |           \
     PROCESS_CREATE_THREAD | PROCESS_TERMINATE | PROCESS_SUSPEND_RESUME |  \
     PROCESS_DUP_HANDLE | PROCESS_SET_INFORMATION)

// Code injection / process-hollowing tarzı saldırılarda istenen thread access.
#define PREEM_DANGEROUS_THREAD_ACCESS                                      \
    (THREAD_TERMINATE | THREAD_SUSPEND_RESUME | THREAD_SET_CONTEXT |       \
     THREAD_SET_INFORMATION | THREAD_SET_THREAD_TOKEN |                    \
     THREAD_DIRECT_IMPERSONATION)

static OB_OPERATION_REGISTRATION g_ObOperations[2];

static OB_CALLBACK_REGISTRATION g_ObReg = {
    OB_FLT_REGISTRATION_VERSION,
    2,                                          // OperationRegistrationCount
    RTL_CONSTANT_STRING(L"385201"),             // Altitude (DEV)
    NULL,                                       // RegistrationContext
    g_ObOperations
};

NTSTATUS
PreemRegisterObCallbacks(VOID)
{
    PAGED_CODE();

    RtlZeroMemory(g_ObOperations, sizeof(g_ObOperations));

    g_ObOperations[0].ObjectType    = PsProcessType;
    g_ObOperations[0].Operations    = OB_OPERATION_HANDLE_CREATE | OB_OPERATION_HANDLE_DUPLICATE;
    g_ObOperations[0].PreOperation  = PreemPreObProcess;
    g_ObOperations[0].PostOperation = NULL;

    g_ObOperations[1].ObjectType    = PsThreadType;
    g_ObOperations[1].Operations    = OB_OPERATION_HANDLE_CREATE | OB_OPERATION_HANDLE_DUPLICATE;
    g_ObOperations[1].PreOperation  = PreemPreObThread;
    g_ObOperations[1].PostOperation = NULL;

    return ObRegisterCallbacks(&g_ObReg, &g_ObRegHandle);
}

VOID
PreemUnregisterObCallbacks(VOID)
{
    PAGED_CODE();

    if (g_ObRegHandle != NULL) {
        ObUnRegisterCallbacks(g_ObRegHandle);
        g_ObRegHandle = NULL;
    }
}

// ---------------------------------------------------------------------------
// Telemetri emit'i — process & thread ortak.
// SourcePid Header'a, source thread'i PreemFillEventHeader otomatik koyar.
// ---------------------------------------------------------------------------
static VOID
PreemEmitObjectAccess(
    _In_ ULONG       SourcePid,
    _In_ ULONG       TargetPid,
    _In_ ULONG       TargetTid,
    _In_ ACCESS_MASK Original,
    _In_ ACCESS_MASK Granted,
    _In_ ULONG       ObjectKind,
    _In_ ULONG       Operation,
    _In_ BOOLEAN     Stripped
)
{
    PREEM_OBJECT_ACCESS_EVENT evt;

    RtlZeroMemory(&evt, sizeof(evt));

    PreemFillEventHeader(
        &evt.Header,
        (UINT32)PreemEventObjectAccess,
        sizeof(evt),
        SourcePid,
        0);

    evt.TargetPid      = TargetPid;
    evt.TargetTid      = TargetTid;
    evt.OriginalAccess = (UINT32)Original;
    evt.GrantedAccess  = (UINT32)Granted;
    evt.ObjectKind     = ObjectKind;
    evt.Operation      = Operation;
    evt.Stripped       = Stripped ? 1u : 0u;

    (VOID)PreemSendEvent(&evt, sizeof(evt));
}

// ---------------------------------------------------------------------------
// CreateHandle / DuplicateHandle parametre okuyucusu.
// İki Operations dalı (CREATE/DUPLICATE) yapı olarak özdeş ama farklı union
// üyesinden okunur; çağırma yerlerini sadeleştirmek için ayrı bir helper.
// ---------------------------------------------------------------------------
static VOID
PreemReadAccessFields(
    _In_  POB_PRE_OPERATION_INFORMATION OpInfo,
    _Out_ PACCESS_MASK   Original,
    _Outptr_ PACCESS_MASK *Modify
)
{
    if (OpInfo->Operation == OB_OPERATION_HANDLE_CREATE) {
        *Original = OpInfo->Parameters->CreateHandleInformation.OriginalDesiredAccess;
        *Modify   = &OpInfo->Parameters->CreateHandleInformation.DesiredAccess;
    } else {
        *Original = OpInfo->Parameters->DuplicateHandleInformation.OriginalDesiredAccess;
        *Modify   = &OpInfo->Parameters->DuplicateHandleInformation.DesiredAccess;
    }
}

// ---------------------------------------------------------------------------
// Process ve thread pre-callback'leri için ortak işleyici.
// ---------------------------------------------------------------------------
static VOID
PreemHandleObPre(
    _In_ POB_PRE_OPERATION_INFORMATION OpInfo,
    _In_ ACCESS_MASK DangerousMask,
    _In_ ULONG       ObjectKind,
    _In_ ULONG       TargetPid,
    _In_ ULONG       TargetTid
)
{
    ULONG sourcePid = HandleToUlong(PsGetCurrentProcessId());

    // Kendi kendine açılan handle'ları (OpenProcess(GetCurrentProcessId)) atla.
    if (TargetPid == sourcePid)
        return;

    ACCESS_MASK  original;
    PACCESS_MASK modify;
    PreemReadAccessFields(OpInfo, &original, &modify);

    BOOLEAN stripped = FALSE;

    // g_AgentPid'i atomic oku — connect/disconnect path'leri bu değeri
    // InterlockedExchange ile günceller.
    LONG agentPidRaw = InterlockedCompareExchange(&g_AgentPid, 0, 0);

    // Anti-tampering: agent'a yönelik tehlikeli erişimi sıyır.
    if (agentPidRaw != 0 &&
        TargetPid == (ULONG)agentPidRaw &&
        sourcePid != (ULONG)agentPidRaw)
    {
        ACCESS_MASK before = *modify;
        *modify &= ~DangerousMask;
        if (before != *modify)
            stripped = TRUE;
    }

    // Telemetri: yalnızca tehlikeli access mask veya stripping olduysa emit et.
    if ((original & DangerousMask) == 0 && !stripped)
        return;

    ULONG op = (OpInfo->Operation == OB_OPERATION_HANDLE_CREATE)
                   ? PREEM_OBJECT_OP_CREATE
                   : PREEM_OBJECT_OP_DUPLICATE;

    PreemEmitObjectAccess(
        sourcePid,
        TargetPid,
        TargetTid,
        original,
        *modify,
        ObjectKind,
        op,
        stripped);
}

OB_PREOP_CALLBACK_STATUS
PreemPreObProcess(
    _In_ PVOID RegistrationContext,
    _Inout_ POB_PRE_OPERATION_INFORMATION OperationInformation
)
{
    UNREFERENCED_PARAMETER(RegistrationContext);

    if (OperationInformation->KernelHandle)
        return OB_PREOP_SUCCESS;

    PEPROCESS targetProc = (PEPROCESS)OperationInformation->Object;
    ULONG     targetPid  = HandleToUlong(PsGetProcessId(targetProc));

    PreemHandleObPre(
        OperationInformation,
        PREEM_DANGEROUS_PROC_ACCESS,
        PREEM_OBJECT_KIND_PROCESS,
        targetPid,
        0);

    return OB_PREOP_SUCCESS;
}

OB_PREOP_CALLBACK_STATUS
PreemPreObThread(
    _In_ PVOID RegistrationContext,
    _Inout_ POB_PRE_OPERATION_INFORMATION OperationInformation
)
{
    UNREFERENCED_PARAMETER(RegistrationContext);

    if (OperationInformation->KernelHandle)
        return OB_PREOP_SUCCESS;

    PETHREAD targetThread = (PETHREAD)OperationInformation->Object;
    ULONG    targetPid    = HandleToUlong(PsGetThreadProcessId(targetThread));
    ULONG    targetTid    = HandleToUlong(PsGetThreadId(targetThread));

    PreemHandleObPre(
        OperationInformation,
        PREEM_DANGEROUS_THREAD_ACCESS,
        PREEM_OBJECT_KIND_THREAD,
        targetPid,
        targetTid);

    return OB_PREOP_SUCCESS;
}
