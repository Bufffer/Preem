// Communication.c — FltMgr inverted-call kanalı (kernel -> user).
//
// Tasarım notu:
//   Inverted call seçimi IOCTL/synchronous polling'e tercih edildi: agent
//   FilterGetMessage ile bekler, kernel FltSendMessage ile push eder. Bu
//   model 50K+ ev/s seviyelerinde lock contention'ı minimize eder.

#include "Preem.h"

NTSTATUS
PreemConnectNotify(
    _In_ PFLT_PORT ClientPort,
    _In_opt_ PVOID ServerCookie,
    _In_reads_bytes_opt_(SizeOfContext) PVOID ConnectionContext,
    _In_ ULONG SizeOfContext,
    _Outptr_result_maybenull_ PVOID *ConnectionCookie
)
{
    UNREFERENCED_PARAMETER(ServerCookie);
    UNREFERENCED_PARAMETER(ConnectionContext);
    UNREFERENCED_PARAMETER(SizeOfContext);

    PAGED_CODE();

    FltAcquirePushLockExclusive(&g_PortLock);
    g_ClientPort = ClientPort;
    InterlockedExchange(&g_AgentPid, (LONG)HandleToUlong(PsGetCurrentProcessId()));
    FltReleasePushLock(&g_PortLock);

    if (ConnectionCookie != NULL) {
        *ConnectionCookie = NULL;
    }

    DbgPrint("[Preem] Agent connected (pid=%lu).\n", (ULONG)g_AgentPid);
    return STATUS_SUCCESS;
}

VOID
PreemDisconnectNotify(
    _In_opt_ PVOID ConnectionCookie
)
{
    UNREFERENCED_PARAMETER(ConnectionCookie);
    PAGED_CODE();

    FltAcquirePushLockExclusive(&g_PortLock);
    if (g_ClientPort != NULL) {
        FltCloseClientPort(g_Filter, &g_ClientPort);
        g_ClientPort = NULL;
    }
    InterlockedExchange(&g_AgentPid, 0);
    FltReleasePushLock(&g_PortLock);

    DbgPrint("[Preem] Agent disconnected.\n");
}

NTSTATUS
PreemMessageNotify(
    _In_opt_ PVOID PortCookie,
    _In_reads_bytes_opt_(InputBufferLength) PVOID InputBuffer,
    _In_ ULONG InputBufferLength,
    _Out_writes_bytes_to_opt_(OutputBufferLength, *ReturnOutputBufferLength) PVOID OutputBuffer,
    _In_ ULONG OutputBufferLength,
    _Out_ PULONG ReturnOutputBufferLength
)
{
    // Reserved: agent -> driver kontrol mesajları (config push, filtre kuralları).
    UNREFERENCED_PARAMETER(PortCookie);
    UNREFERENCED_PARAMETER(InputBuffer);
    UNREFERENCED_PARAMETER(InputBufferLength);
    UNREFERENCED_PARAMETER(OutputBuffer);
    UNREFERENCED_PARAMETER(OutputBufferLength);

    *ReturnOutputBufferLength = 0;
    return STATUS_SUCCESS;
}

NTSTATUS
PreemInitializeCommunication(VOID)
{
    OBJECT_ATTRIBUTES    oa;
    UNICODE_STRING       portName;
    PSECURITY_DESCRIPTOR sd     = NULL;
    NTSTATUS             status;

    PAGED_CODE();

    RtlInitUnicodeString(&portName, PREEM_PORT_NAME);

    status = FltBuildDefaultSecurityDescriptor(&sd, FLT_PORT_ALL_ACCESS);
    if (!NT_SUCCESS(status)) {
        return status;
    }

    InitializeObjectAttributes(
        &oa,
        &portName,
        OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE,
        NULL,
        sd
    );

    status = FltCreateCommunicationPort(
        g_Filter,
        &g_ServerPort,
        &oa,
        NULL,                       // ServerPortCookie
        PreemConnectNotify,
        PreemDisconnectNotify,
        PreemMessageNotify,
        1                            // MaxConnections
    );

    FltFreeSecurityDescriptor(sd);
    return status;
}

VOID
PreemTeardownCommunication(VOID)
{
    PAGED_CODE();

    FltAcquirePushLockExclusive(&g_PortLock);

    if (g_ClientPort != NULL) {
        FltCloseClientPort(g_Filter, &g_ClientPort);
        g_ClientPort = NULL;
    }
    if (g_ServerPort != NULL) {
        FltCloseCommunicationPort(g_ServerPort);
        g_ServerPort = NULL;
    }
    InterlockedExchange(&g_AgentPid, 0);

    FltReleasePushLock(&g_PortLock);
}

NTSTATUS
PreemSendEvent(
    _In_reads_bytes_(Size) PVOID Event,
    _In_ ULONG Size
)
{
    LARGE_INTEGER timeout;
    NTSTATUS      status;

    // 50ms relative timeout. Slow consumer durumunda event'i drop ediyoruz —
    // process create yolunda kernel'in beklemesini istemiyoruz.
    timeout.QuadPart = -(50LL * 10LL * 1000LL);   // 50ms in 100ns units

    FltAcquirePushLockShared(&g_PortLock);

    if (g_ClientPort == NULL) {
        FltReleasePushLock(&g_PortLock);
        return STATUS_PORT_DISCONNECTED;
    }

    status = FltSendMessage(
        g_Filter,
        &g_ClientPort,
        Event,
        Size,
        NULL,           // ReplyBuffer (one-way)
        NULL,           // ReplyLength
        &timeout
    );

    FltReleasePushLock(&g_PortLock);
    return status;
}
