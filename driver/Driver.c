// Driver.c — DriverEntry, mini-filter kaydı, Unload.
//
// Init ve teardown sıralaması kritik:
//   ▪ Init: pool'lar / port her şeyden önce ayağa kalkar; çünkü callback
//     register edildiği an callback fire'lanmaya hazır olmalı.
//   ▪ Unload: tüm callback'leri önce kaldır (ObUnregister / PsRemove*
//     in-flight callback'lerin bitmesini bekler), sonra port'u kapat,
//     en son pool'ları sil ve filter'ı unregister et.

#include "Preem.h"

PFLT_FILTER   g_Filter      = NULL;
PFLT_PORT     g_ServerPort  = NULL;
PFLT_PORT     g_ClientPort  = NULL;
volatile LONG g_AgentPid    = 0;
EX_PUSH_LOCK  g_PortLock;

// IRP_MJ_CREATE post-callback'i ile dosya açma/oluşturma telemetrisi yayınla.
// Pre-callback yok: yalnızca tamamlanmış açılışlar ilgi çekici; pre tarafı
// hem yüksek hacim hem path-resolution kenar durumları doğuruyor.
static const FLT_OPERATION_REGISTRATION g_Callbacks[] = {
    { IRP_MJ_CREATE, 0, NULL, PreemPostCreate },
    { IRP_MJ_OPERATION_END }
};

static const FLT_REGISTRATION g_FilterRegistration = {
    sizeof(FLT_REGISTRATION),
    FLT_REGISTRATION_VERSION,
    0,                          // Flags
    NULL,                       // ContextRegistration
    g_Callbacks,                // OperationRegistration
    PreemUnload,                // FilterUnloadCallback
    NULL,                       // InstanceSetupCallback
    NULL,                       // InstanceQueryTeardownCallback
    NULL,                       // InstanceTeardownStartCallback
    NULL,                       // InstanceTeardownCompleteCallback
    NULL, NULL, NULL, NULL
};

NTSTATUS
DriverEntry(
    _In_ PDRIVER_OBJECT  DriverObject,
    _In_ PUNICODE_STRING RegistryPath
)
{
    UNREFERENCED_PARAMETER(RegistryPath);

    NTSTATUS status;
    BOOLEAN  pushLockInitialized       = FALSE;
    BOOLEAN  filterRegistered          = FALSE;
    BOOLEAN  communicationInitialized  = FALSE;
    BOOLEAN  eventPoolsInitialized     = FALSE;
    BOOLEAN  processCallbackRegistered = FALSE;
    BOOLEAN  imageCallbackRegistered   = FALSE;
    BOOLEAN  obCallbacksRegistered     = FALSE;

    FltInitializePushLock(&g_PortLock);
    pushLockInitialized = TRUE;

    status = FltRegisterFilter(DriverObject, &g_FilterRegistration, &g_Filter);
    if (!NT_SUCCESS(status)) {
        DbgPrint("[Preem] FltRegisterFilter failed: 0x%08X\n", status);
        goto Failure;
    }
    filterRegistered = TRUE;

    status = PreemInitializeCommunication();
    if (!NT_SUCCESS(status)) {
        DbgPrint("[Preem] PreemInitializeCommunication failed: 0x%08X\n", status);
        goto Failure;
    }
    communicationInitialized = TRUE;

    // Event pool'ları callback registration'dan ÖNCE init et — ilk callback
    // ateşlendiği an pool hazır olmalı.
    status = PreemInitializeEventPools();
    if (!NT_SUCCESS(status)) {
        DbgPrint("[Preem] PreemInitializeEventPools failed: 0x%08X\n", status);
        goto Failure;
    }
    eventPoolsInitialized = TRUE;

    status = PsSetCreateProcessNotifyRoutineEx(PreemProcessNotifyEx, FALSE);
    if (!NT_SUCCESS(status)) {
        DbgPrint("[Preem] PsSetCreateProcessNotifyRoutineEx failed: 0x%08X\n", status);
        goto Failure;
    }
    processCallbackRegistered = TRUE;

    status = PsSetLoadImageNotifyRoutineEx(
        PreemImageLoadNotify,
        PS_IMAGE_NOTIFY_CONFLICTING_ARCHITECTURE);
    if (!NT_SUCCESS(status)) {
        DbgPrint("[Preem] PsSetLoadImageNotifyRoutineEx failed: 0x%08X\n", status);
        goto Failure;
    }
    imageCallbackRegistered = TRUE;

    status = PreemRegisterObCallbacks();
    if (!NT_SUCCESS(status)) {
        DbgPrint("[Preem] PreemRegisterObCallbacks failed: 0x%08X\n", status);
        goto Failure;
    }
    obCallbacksRegistered = TRUE;

    status = FltStartFiltering(g_Filter);
    if (!NT_SUCCESS(status)) {
        DbgPrint("[Preem] FltStartFiltering failed: 0x%08X\n", status);
        goto Failure;
    }

    DbgPrint("[Preem] Driver loaded. Port=%ws\n", PREEM_PORT_NAME);
    return STATUS_SUCCESS;

Failure:
    // Sıralama: callback'leri önce kaldır (in-flight'ı drain et), sonra
    // pool'ları sil, sonra port ve filter.
    if (obCallbacksRegistered) 
        PreemUnregisterObCallbacks();
    
    if (imageCallbackRegistered) 
        PsRemoveLoadImageNotifyRoutine(PreemImageLoadNotify);
    
    if (processCallbackRegistered) 
        PsSetCreateProcessNotifyRoutineEx(PreemProcessNotifyEx, TRUE);
    
    if (eventPoolsInitialized) 
        PreemTeardownEventPools();
    
    if (communicationInitialized) 
        PreemTeardownCommunication();
    
    if (filterRegistered) {
        FltUnregisterFilter(g_Filter);
        g_Filter = NULL;
    }
    if (pushLockInitialized) 
        FltDeletePushLock(&g_PortLock);
    
    return status;
}

NTSTATUS
PreemUnload(
    _In_ FLT_FILTER_UNLOAD_FLAGS Flags
)
{
    UNREFERENCED_PARAMETER(Flags);

    // Sıralama kritik:
    //   1) Sensor callback'lerini kaldır — kernel in-flight çağrıları drain eder.
    //   2) Port'u kapat — yeni FltSendMessage çağrıları PORT_DISCONNECTED döner.
    //   3) Event pool'larını sil — artık event allocate eden yok.
    //   4) Filter'ı unregister et.
    //   5) Push lock'u sil.
    PreemUnregisterObCallbacks();
    PsRemoveLoadImageNotifyRoutine(PreemImageLoadNotify);
    PsSetCreateProcessNotifyRoutineEx(PreemProcessNotifyEx, TRUE);

    PreemTeardownCommunication();
    PreemTeardownEventPools();

    if (g_Filter) {
        FltUnregisterFilter(g_Filter);
        g_Filter = NULL;
    }

    FltDeletePushLock(&g_PortLock);
    DbgPrint("[Preem] Driver unloaded.\n");
    return STATUS_SUCCESS;
}
