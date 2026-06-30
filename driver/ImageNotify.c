// ImageNotify.c — PsSetLoadImageNotifyRoutineEx callback'i.
//
// Çağrı zamanlaması: hedef process içine bir image (EXE/DLL/SYS) map edildikten
// hemen sonra, fakat AddressOfEntryPoint çalıştırılmadan önce tetiklenir.
// IRQL = PASSIVE_LEVEL.
//
// Reflective load tespiti:
//   ExtendedInfoPresent set ise IMAGE_INFO_EX'a cast edip FileObject'i kontrol
//   ediyoruz. NULL ise image disk'ten değil, bellekten map edilmiş demektir —
//   manuel mapping / Reflective DLL Injection güçlü bir gösterge.

#include "Preem.h"

static BOOLEAN
PreemIsReflectiveLoad(
    _In_ PIMAGE_INFO ImageInfo
)
{
    // ExtendedInfoPresent yoksa FileObject bilgisi yok; muhafazakar olarak
    // disk-backed varsayalım (false-negative > false-positive bu yolda).
    if (ImageInfo->ExtendedInfoPresent == 0)
        return FALSE;

    PIMAGE_INFO_EX ext = CONTAINING_RECORD(ImageInfo, IMAGE_INFO_EX, ImageInfo);
    return (BOOLEAN)(ext->FileObject == NULL);
}

VOID
PreemImageLoadNotify(
    _In_opt_ PUNICODE_STRING FullImageName,
    _In_ HANDLE ProcessId,
    _In_ PIMAGE_INFO ImageInfo
)
{
    PAGED_CODE();

    if (ImageInfo == NULL)
        return;

    PPREEM_IMAGE_LOAD_EVENT evt = (PPREEM_IMAGE_LOAD_EVENT)PreemAllocateEvent(
        PreemEventPoolImageLoad);
    if (evt == NULL)
        return;

    PreemFillEventHeader(
        &evt->Header,
        (UINT32)PreemEventImageLoad,
        sizeof(*evt),
        HandleToUlong(ProcessId),
        0);

    evt->ImageBase        = (UINT64)(ULONG_PTR)ImageInfo->ImageBase;
    evt->ImageSize        = (UINT64)ImageInfo->ImageSize;
    evt->SignatureLevel   = (UINT32)ImageInfo->ImageSignatureLevel;
    evt->SignatureType    = (UINT32)ImageInfo->ImageSignatureType;
    evt->SystemModeImage  = (UINT32)ImageInfo->SystemModeImage;
    evt->Reflective       = PreemIsReflectiveLoad(ImageInfo) ? 1u : 0u;
    evt->ImagePathLength  = PreemCopyUnicode(
        FullImageName, evt->ImagePath, PREEM_MAX_PATH);

    (VOID)PreemSendEvent(evt, sizeof(*evt));
    PreemFreeEvent(PreemEventPoolImageLoad, evt);
}
