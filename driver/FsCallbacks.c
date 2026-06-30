// FsCallbacks.c — IRP_MJ_CREATE post-operation telemetrisi.
//
// Tasarım kararları:
//   ▪ Yalnızca POST: pre-create'de FileObject->FileName tam çözümlü değil
//     ve yüksek hacim → SAL/hot-path maliyeti. Post'ta NORMALIZED ismi
//     güvenle alıyoruz; başarısız create'leri (STATUS_OBJECT_NAME_NOT_FOUND
//     vb.) Status alanında raporluyoruz, drop etmiyoruz: keşif/discovery
//     davranışı tespit için değerli.
//
//   ▪ Kernel/system handle'larını atla (Iopb->Flags & SL_OPEN_PAGING_FILE,
//     paging I/O vb. değil — FLTFL_CALLBACK_DATA_GENERATED_IO ile spawn
//     edilen IO + IRP_PAGING_IO işlemleri telemetri için gürültü).
//
//   ▪ FltGetFileNameInformation _OPENED + NORMALIZED: post-create'de
//     FltMgr filtre stack'inin sağladığı en stabil isim formu.
//
// IRQL = PASSIVE_LEVEL (FltMgr top-level IRP path).

#include "Preem.h"

// Synthesized / reissued IO — bir filtre tarafından yeniden enjekte edilmiş
// IRP'ler genellikle aynı user-mode caller'ı temsil etmez; telemetri dışı tut.
// SYSTEM_BUFFER meşru I/O'da da set olabildiği için listede yok.
#define PREEM_FS_IGNORED_FLAGS                                                \
    (FLTFL_CALLBACK_DATA_GENERATED_IO |                                       \
     FLTFL_CALLBACK_DATA_REISSUED_IO)

static VOID
PreemEmitFileCreate(
    _In_ PFLT_CALLBACK_DATA   Data,
    _In_ PCFLT_RELATED_OBJECTS FltObjects,
    _In_opt_ PCUNICODE_STRING  Path
)
{
    PPREEM_FILE_CREATE_EVENT evt;
    PFLT_IO_PARAMETER_BLOCK  iopb = Data->Iopb;
    ULONG                    pid;

    evt = (PPREEM_FILE_CREATE_EVENT)PreemAllocateEvent(
        PreemEventPoolFileCreate);
    if (evt == NULL)
        return;     // Pool tükenmiş — sessiz drop.

    pid = HandleToUlong(PsGetThreadProcessId(Data->Thread));

    PreemFillEventHeader(
        &evt->Header,
        (UINT32)PreemEventFileCreate,
        sizeof(*evt),
        pid,
        0);

    // Create parametreleri Iopb->Parameters.Create içinden okunur.
    evt->DesiredAccess     =
        iopb->Parameters.Create.SecurityContext != NULL
            ? (UINT32)iopb->Parameters.Create.SecurityContext->DesiredAccess
            : 0u;
    evt->CreateOptions     = (UINT32)iopb->Parameters.Create.Options & 0x00FFFFFFu;
    evt->CreateDisposition = ((UINT32)iopb->Parameters.Create.Options >> 24) & 0xFFu;
    evt->FileAttributes    = (UINT32)iopb->Parameters.Create.FileAttributes;
    evt->ShareAccess       = (UINT32)iopb->Parameters.Create.ShareAccess;
    evt->InformationCode   = (UINT32)Data->IoStatus.Information;
    evt->Status            = (UINT32)Data->IoStatus.Status;

    evt->FilePathLength = PreemCopyUnicode(
        Path, evt->FilePath, PREEM_MAX_PATH);

    (VOID)PreemSendEvent(evt, sizeof(*evt));
    PreemFreeEvent(PreemEventPoolFileCreate, evt);

    UNREFERENCED_PARAMETER(FltObjects);
}

FLT_POSTOP_CALLBACK_STATUS
PreemPostCreate(
    _Inout_ PFLT_CALLBACK_DATA      Data,
    _In_    PCFLT_RELATED_OBJECTS   FltObjects,
    _In_opt_ PVOID                  CompletionContext,
    _In_    FLT_POST_OPERATION_FLAGS Flags
)
{
    PFLT_FILE_NAME_INFORMATION nameInfo = NULL;
    NTSTATUS                   status;

    UNREFERENCED_PARAMETER(CompletionContext);

    // Draining sırasında alt seviyeli post-op çağrılarını atla; isim
    // sorgulayamayız ve event üretmek anlamsız.
    if (FlagOn(Flags, FLTFL_POST_OPERATION_DRAINING))
        return FLT_POSTOP_FINISHED_PROCESSING;

    // System tarafından üretilen ya da paging I/O — telemetri dışı.
    if (FlagOn(Data->Flags, PREEM_FS_IGNORED_FLAGS))
        return FLT_POSTOP_FINISHED_PROCESSING;

    if (FlagOn(Data->Iopb->IrpFlags, IRP_PAGING_IO))
        return FLT_POSTOP_FINISHED_PROCESSING;

    // Yalnızca normal user-mode kaynaklı IRP'ler için emit et. Kernel-mode
    // tarafı (ZwCreateFile + KernelMode requestor) hızla noise üretir.
    if (Data->RequestorMode == KernelMode)
        return FLT_POSTOP_FINISHED_PROCESSING;

    // İsim post-create'de güvenli; OPENED formu en hızlısı,
    // NORMALIZED extra round-trip ister. Önce OPENED denenir.
    status = FltGetFileNameInformation(
        Data,
        FLT_FILE_NAME_OPENED | FLT_FILE_NAME_QUERY_DEFAULT,
        &nameInfo);

    if (!NT_SUCCESS(status)) {
        // Adsız create (örn. \Device\NamedPipe doğrudan açma). Yine de
        // metadata değerli; path boş geç.
        PreemEmitFileCreate(Data, FltObjects, NULL);
        return FLT_POSTOP_FINISHED_PROCESSING;
    }

    // Parse zorunlu değil ama Name field'ı set olduğundan emin olmak için
    // güvenli adım — başarısız olursa raw Name'i kullanırız.
    (VOID)FltParseFileNameInformation(nameInfo);

    PreemEmitFileCreate(Data, FltObjects, &nameInfo->Name);

    FltReleaseFileNameInformation(nameInfo);
    return FLT_POSTOP_FINISHED_PROCESSING;
}
