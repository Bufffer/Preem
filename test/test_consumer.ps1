# test_consumer.ps1 — Preem kernel sensor end-to-end POC tüketici.
#
# Önkoşul:
#   1) Preem.sys EWDK ile derlenip imzalı (DEV: bcdedit /set testsigning on)
#   2) sc create Preem type= filesys binPath= "%WinDir%\System32\drivers\Preem.sys"
#   3) fltmc load Preem      (veya: net start Preem)
#   4) Bu script'i Administrator olarak başlat.

#Requires -RunAsAdministrator

$ErrorActionPreference = 'Stop'

$signature = @'
[DllImport("FltLib.dll", CharSet=CharSet.Unicode, SetLastError=true)]
public static extern int FilterConnectCommunicationPort(
    string portName,
    uint   options,
    System.IntPtr context,
    ushort sizeOfContext,
    System.IntPtr securityAttributes,
    out System.IntPtr portHandle);

[DllImport("FltLib.dll", SetLastError=true)]
public static extern int FilterGetMessage(
    System.IntPtr portHandle,
    System.IntPtr messageBuffer,
    uint   messageBufferSize,
    System.IntPtr overlapped);

[DllImport("kernel32.dll", SetLastError=true)]
public static extern bool CloseHandle(System.IntPtr handle);
'@

Add-Type -MemberDefinition $signature -Name FltLib -Namespace Preem

# ---------- Layout (shared/Protocol.h ile aynı, 4-byte packed) -----------
# FILTER_MESSAGE_HEADER (16 bytes): ULONG ReplyLength + 4 pad + ULONGLONG MessageId
# Sonra PREEM_EVENT_HEADER (32 bytes), sonra event payload.
$FILTER_HEADER_SIZE = 16
$EVT_HDR_SIZE       = 32
$MAX_PATH_WCHARS    = 520
$MAX_CMD_WCHARS     = 1024

# Toplam max event boyutu = 32 + 12 + 1040 + 2048 = 3132 bytes
# Plus filter header = 3148. Buffer'ı 4 KB yapalım.
$BUF_SIZE = 4096

$portName = '\PreemPort'
$port     = [IntPtr]::Zero

$hr = [Preem.FltLib]::FilterConnectCommunicationPort(
    $portName, 0, [IntPtr]::Zero, 0, [IntPtr]::Zero, [ref]$port)
if ($hr -ne 0) {
    Write-Error ("FilterConnectCommunicationPort failed: 0x{0:X8}" -f $hr)
    exit 1
}

Write-Host ("[Preem] {0} bağlandı. Çıkmak için Ctrl+C." -f $portName) -ForegroundColor Cyan

$buffer = [System.Runtime.InteropServices.Marshal]::AllocHGlobal($BUF_SIZE)

function Read-WString {
    param([IntPtr]$ptr, [int]$wcharCount)
    if ($wcharCount -le 0) { return '' }
    return [System.Runtime.InteropServices.Marshal]::PtrToStringUni($ptr, $wcharCount)
}

try {
    while ($true) {
        $hr = [Preem.FltLib]::FilterGetMessage($port, $buffer, $BUF_SIZE, [IntPtr]::Zero)
        if ($hr -ne 0) {
            Write-Warning ("FilterGetMessage hr=0x{0:X8}" -f $hr)
            Start-Sleep -Milliseconds 200
            continue
        }

        $payload = [IntPtr]::Add($buffer, $FILTER_HEADER_SIZE)

        # PREEM_EVENT_HEADER
        $version = [System.Runtime.InteropServices.Marshal]::ReadInt32($payload,  0)
        $type    = [System.Runtime.InteropServices.Marshal]::ReadInt32($payload,  4)
        $size    = [System.Runtime.InteropServices.Marshal]::ReadInt32($payload,  8)
        $procId  = [System.Runtime.InteropServices.Marshal]::ReadInt32($payload, 12)
        $ppid    = [System.Runtime.InteropServices.Marshal]::ReadInt32($payload, 16)
        $tid     = [System.Runtime.InteropServices.Marshal]::ReadInt32($payload, 20)
        $tsLow   = [System.Runtime.InteropServices.Marshal]::ReadInt32($payload, 24)
        $tsHigh  = [System.Runtime.InteropServices.Marshal]::ReadInt32($payload, 28)
        $ts100ns = ([int64]$tsHigh -shl 32) -bor ([int64][uint32]$tsLow)

        # FILETIME (UTC) -> DateTime
        $ts = [DateTime]::FromFileTimeUtc($ts100ns).ToLocalTime()

        switch ($type) {
            1 {
                # PREEM_PROCESS_CREATE_EVENT
                $sessionId = [System.Runtime.InteropServices.Marshal]::ReadInt32($payload, $EVT_HDR_SIZE + 0)
                $imgChars  = [System.Runtime.InteropServices.Marshal]::ReadInt32($payload, $EVT_HDR_SIZE + 4)
                $cmdChars  = [System.Runtime.InteropServices.Marshal]::ReadInt32($payload, $EVT_HDR_SIZE + 8)

                $imgPtr   = [IntPtr]::Add($payload, $EVT_HDR_SIZE + 12)
                $cmdPtr   = [IntPtr]::Add($imgPtr, $MAX_PATH_WCHARS * 2)

                $imgPath  = Read-WString $imgPtr $imgChars
                $cmdLine  = Read-WString $cmdPtr $cmdChars

                Write-Host ("[+] {0:HH:mm:ss.fff} CREATE  pid={1,-6} ppid={2,-6} sid={3} {4}" `
                    -f $ts, $procId, $ppid, $sessionId, $imgPath) -ForegroundColor Green
                if ($cmdLine) {
                    Write-Host ("    cmdline: {0}" -f $cmdLine) -ForegroundColor DarkGray
                }
            }
            2 {
                Write-Host ("[-] {0:HH:mm:ss.fff} EXIT    pid={1}" -f $ts, $procId) -ForegroundColor Yellow
            }
            3 {
                # PREEM_IMAGE_LOAD_EVENT — layout (offset, type):
                #   32 ImageBase u64, 40 ImageSize u64, 48 SignatureLevel u32,
                #   52 SignatureType u32, 56 SystemModeImage u32, 60 Reflective u32,
                #   64 ImagePathLength u32, 68 _Pad u32, 72 ImagePath wchar[520]
                $imgBaseLo = [System.Runtime.InteropServices.Marshal]::ReadInt32($payload, $EVT_HDR_SIZE + 0)
                $imgBaseHi = [System.Runtime.InteropServices.Marshal]::ReadInt32($payload, $EVT_HDR_SIZE + 4)
                $imgBase   = ([int64]$imgBaseHi -shl 32) -bor ([int64][uint32]$imgBaseLo)
                $sigLevel  = [System.Runtime.InteropServices.Marshal]::ReadInt32($payload, $EVT_HDR_SIZE + 16)
                $sysImage  = [System.Runtime.InteropServices.Marshal]::ReadInt32($payload, $EVT_HDR_SIZE + 24)
                $reflect   = [System.Runtime.InteropServices.Marshal]::ReadInt32($payload, $EVT_HDR_SIZE + 28)
                $imgChars  = [System.Runtime.InteropServices.Marshal]::ReadInt32($payload, $EVT_HDR_SIZE + 32)
                $imgPtr    = [IntPtr]::Add($payload, $EVT_HDR_SIZE + 40)
                $imgPath   = Read-WString $imgPtr $imgChars

                $tag    = if ($sysImage) { 'SYS' } else { 'USR' }
                $color  = if ($reflect)  { 'Magenta' } else { 'DarkCyan' }
                $rflag  = if ($reflect)  { ' [REFLECTIVE]' } else { '' }
                Write-Host ("[~] {0:HH:mm:ss.fff} IMAGE   pid={1,-6} {2} sigLvl={3} base=0x{4:X}{5} {6}" `
                    -f $ts, $procId, $tag, $sigLevel, $imgBase, $rflag, $imgPath) -ForegroundColor $color
            }
            6 {
                # PREEM_OBJECT_ACCESS_EVENT — layout:
                #   32 TargetPid, 36 TargetTid, 40 OriginalAccess, 44 GrantedAccess,
                #   48 ObjectKind (1=proc/2=thread), 52 Operation (1=create/2=dup),
                #   56 Stripped, 60 _Pad
                $tgtPid     = [System.Runtime.InteropServices.Marshal]::ReadInt32($payload, $EVT_HDR_SIZE + 0)
                $tgtTid     = [System.Runtime.InteropServices.Marshal]::ReadInt32($payload, $EVT_HDR_SIZE + 4)
                $origAccess = [System.Runtime.InteropServices.Marshal]::ReadInt32($payload, $EVT_HDR_SIZE + 8)
                $grntAccess = [System.Runtime.InteropServices.Marshal]::ReadInt32($payload, $EVT_HDR_SIZE + 12)
                $objKind    = [System.Runtime.InteropServices.Marshal]::ReadInt32($payload, $EVT_HDR_SIZE + 16)
                $op         = [System.Runtime.InteropServices.Marshal]::ReadInt32($payload, $EVT_HDR_SIZE + 20)
                $stripped   = [System.Runtime.InteropServices.Marshal]::ReadInt32($payload, $EVT_HDR_SIZE + 24)

                $kindStr = if ($objKind -eq 1) { 'PROC' } else { 'THRD' }
                $opStr   = if ($op      -eq 1) { 'OPEN' } else { 'DUP ' }
                $extra   = if ($stripped) { ' [STRIPPED]' } else { '' }
                $color   = if ($stripped) { 'Red' } else { 'DarkYellow' }

                $msg = if ($objKind -eq 1) {
                    "[!] {0:HH:mm:ss.fff} OBJ {1} {2} src={3,-6} -> tgt={4,-6} access=0x{5:X8}->0x{6:X8}{7}" `
                        -f $ts, $opStr, $kindStr, $procId, $tgtPid, $origAccess, $grntAccess, $extra
                } else {
                    "[!] {0:HH:mm:ss.fff} OBJ {1} {2} src={3,-6} -> tgt={4,-6}/tid={5,-6} access=0x{6:X8}->0x{7:X8}{8}" `
                        -f $ts, $opStr, $kindStr, $procId, $tgtPid, $tgtTid, $origAccess, $grntAccess, $extra
                }
                Write-Host $msg -ForegroundColor $color
            }
            default {
                Write-Host ("[?] Unknown type={0} pid={1} size={2} ver={3}" -f $type, $procId, $size, $version)
            }
        }
    }
}
finally {
    [System.Runtime.InteropServices.Marshal]::FreeHGlobal($buffer)
    if ($port -ne [IntPtr]::Zero) {
        [void][Preem.FltLib]::CloseHandle($port)
    }
    Write-Host '[Preem] Disconnected.' -ForegroundColor Cyan
}
