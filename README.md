# Preem

Preem is a proof-of-concept Windows endpoint sensor. A kernel-mode minifilter
collects security telemetry and streams it over an FltMgr communication port to
a user-mode agent that parses, formats, and forwards the events.

The project is built for learning and experimentation around EDR internals. It is
not a production security product.

## Architecture

```
                       kernel mode                     user mode
   +------------------------------------+        +----------------------+
   |  Preem.sys (minifilter)            |        |  PreemAgent.exe       |
   |                                    |        |                       |
   |  Ps process-create notify  -----+  |        |  reader thread        |
   |  Ps load-image notify      -----+--+--\PreemPort--> bounded queue   |
   |  Ob handle pre-callbacks    ----+  |  (FltSendMessage)  |           |
   |  IRP_MJ_CREATE post-callback ---+  |        |           v           |
   |                                    |        |  dispatcher thread    |
   |  lookaside event pools             |        |    -> console sink    |
   |  comms port server                 |        |    -> NDJSON sink     |
   +------------------------------------+        +----------------------+
```

The kernel and the agent share a single wire format defined in
`shared/Protocol.h`. The header stays plain C so it compiles in both
`_KERNEL_MODE` and user mode.

## Telemetry

| Event                | Source                              |
|----------------------|-------------------------------------|
| Process create       | `PsSetCreateProcessNotifyRoutineEx` |
| Process terminate    | `PsSetCreateProcessNotifyRoutineEx` |
| Image load           | `PsSetLoadImageNotifyRoutineEx`     |
| File create / open   | `IRP_MJ_CREATE` post-callback       |
| Process/thread handle access | `ObRegisterCallbacks`       |

Process-create events carry the image path, command line, and session id. Image
load events include signature level, signer type, and a reflective-load hint.
File events report desired access, disposition, and post-create status. Handle
events report source/target PIDs, the requested access mask, and whether
dangerous bits were stripped.

## Design notes

- **Inverted call model.** The driver never connects out. The agent opens the
  `\PreemPort` communication port; the driver pushes events with
  `FltSendMessage`. Only one client connects at a time.
- **Hot-path allocation.** Events are allocated from pre-warmed
  `LOOKASIDE_LIST_EX` pools to avoid the global pool lock and fragmentation on
  the callback path. Every allocation is zero-initialized to prevent kernel
  info leaks.
- **Ordered teardown.** Callbacks are removed first so the kernel can drain
  in-flight invocations, then the port is closed, then the event pools are
  destroyed, then the filter is unregistered.
- **Backpressure.** The agent uses a bounded queue between the reader and
  dispatcher threads. When sinks fall behind, the oldest event is dropped so the
  kernel hot path is never blocked by a slow consumer.

## Layout

```
driver/        Kernel-mode minifilter (C)
  Driver.c          DriverEntry, filter registration, unload
  Communication.c   FltMgr comms port, connect/disconnect/message, send
  ProcessNotify.c   Process create/terminate callback
  ImageNotify.c     Image load callback
  ObCallbacks.c     Process/thread handle pre-operation callbacks
  FsCallbacks.c     IRP_MJ_CREATE post-callback
  Util.c            Event pools, header fill, safe string copy
agent/         User-mode consumer (C++20)
  src/              agent, event parser, sinks, entry point
  include/preem/    public headers
shared/        Protocol.h — kernel/user wire format
scripts/       install.cmd / uninstall.cmd
test/          test_consumer.ps1
```

## Building

Requirements:

- Visual Studio 2026 (or Build Tools) with the C++ workload
- Windows Driver Kit (WDK) or the Enterprise WDK (EWDK) for the driver target
- Windows SDK 26100

The driver target needs the WDK; the agent builds with the SDK alone.

```cmd
build                 :: Debug x64 (default)
build Release         :: Release x64
build Debug ARM64     :: Debug ARM64
```

`build.cmd` wraps msbuild over `Preem.sln`. Run it from a Developer Command
Prompt, or from an EWDK environment launched via `LaunchBuildEnv.cmd`.

## Installing and running

The driver is unsigned, so the target machine must allow test-signed drivers.
Do this on a VM, not a host you care about.

```cmd
bcdedit /set testsigning on
shutdown /r /t 0
```

Install and load the minifilter (Administrator):

```cmd
scripts\install.cmd          :: copies Preem.sys, creates the service, fltmc load
```

The service is registered as a `filesys` minifilter at altitude `385201`. Start
the agent to consume events:

```cmd
agent\bin\x64\Debug\PreemAgent.exe                :: console output
agent\bin\x64\Debug\PreemAgent.exe --json logs\events.ndjson
```

Agent options:

| Option                | Effect                                          |
|-----------------------|-------------------------------------------------|
| `-j`, `--json <path>` | Write NDJSON to a file (rotates at 64 MiB)      |
| `--no-console`        | Disable the console sink                         |
| `-h`, `--help`        | Print usage                                      |

Stop the agent with Ctrl+C. Unload the driver:

```cmd
scripts\uninstall.cmd
```

## Status

Proof of concept. Network-connect telemetry and detection logic in the agent are
not implemented yet. The wire protocol is versioned (`PREEM_PROTOCOL_VERSION`)
but offers no backward-compatibility guarantees while the project is pre-1.0.
