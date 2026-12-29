# Joyeer standard modules reference

Standard modules staged beside the compiler (`<toolchain>/lib/index.toml`)
resolve automatically on `import <Module>` in both standalone `joyeer` calls
and `fern` manifests (`dependencies = ["Foundation", "System", ...]`).

Imports are file-local and precede all declarations:

```joyeer
import Foundation
import System
import Http
import Audio
import Benchmark
import Compression
```

For the `UI` and `UI.PlatformHAL` modules, see the [UI guide](ui-guide.md).

---

## `Foundation`

Pure-Joyeer text utilities, checksums/digests, Base64, UTF-16LE, JSON, and
Server-Sent Events (SSE) line framing.

### Text

```joyeer
substring(text: String, start: Int, end: Int): String
decimalString(value: Int): String
isValidUtf8(text: String): Bool
```

### Checksums and digests

```joyeer
crc32(bytes: [UInt8]): UInt32
crc32Update(checksum: UInt32, bytes: [UInt8]): UInt32

sha256(bytes: borrowing [UInt8]): String?   // 64-char lowercase hex
sha256Start(): Sha256State
sha256Update(state: inout Sha256State, bytes: borrowing [UInt8]): Bool
sha256UpdateRange(
    state: inout Sha256State,
    bytes: borrowing [UInt8],
    start: Int,
    count: Int
): Bool
sha256Digest(state: borrowing Sha256State): String
```

Invalid ranges or updates beyond 2^64 bits return `false` without mutating
`state`; `sha256Digest` borrows `state` and does not consume it.

### Base64 (RFC 4648)

```joyeer
encodeBase64(bytes: [UInt8]): String
decodeBase64(text: String): Result<[UInt8], String>
```

### UTF-16LE

```joyeer
utf8ToUtf16Le(text: String): [UInt8]
utf8ToUtf16LeZ(text: String): [UInt8]   // includes trailing NUL 16-bit code unit
utf16LeToUtf8(bytes: [UInt8], unitCount: Int): String
```

### JSON

```joyeer
public struct JsonField {
    public let key: String
    public let value: JsonValue
}

public enum JsonValue {
    Null,
    BoolVal(Bool),
    IntVal(Int),
    StringVal(String),
    ArrayVal([JsonValue]),
    ObjectVal([JsonField]),
}
// Both JsonField and JsonValue conform to Equatable.

parseJson(input: String): Result<JsonValue, String>
stringifyJson(value: JsonValue): String
jsonEscapeString(text: String): String  // returns a JSON string WITH surrounding "..." quotes
jsonObjectGet(value: JsonValue, key: String): Optional<JsonValue>
jsonAsBool(value: JsonValue): Optional<Bool>
jsonAsInt(value: JsonValue): Optional<Int>
jsonAsString(value: JsonValue): Optional<String>
jsonAsArray(value: JsonValue): Optional<[JsonValue]>
```

> **Note:** `jsonEscapeString(text:)` already includes the enclosing double
> quotes (`"..."`). Do not wrap its return value in extra quotes.

### Server-Sent Events (SSE)

```joyeer
public enum SseEvent {
    Ignore,
    Data(String),
    Done,
}
// Conforms to Equatable.

parseSseLine(line: String): SseEvent
```

Strips a trailing `\r`, ignores empty lines and `:` comments, returns `.Done`
for `data: [DONE]`, and returns `.Data(payload)` for `data:` lines.

---

## `System`

Host platform detection, paths, filesystem, sequential I/O, stdio, clocks,
processes, IPv4 TCP/UDP networking, and anchored directory transactions.
All `System` paths and process arguments must be nonempty valid UTF-8 without
NUL bytes; relative paths resolve against the process working directory.

### Platform and lexical paths

```joyeer
isWindows(): Bool
isPathSeparator(byte: UInt8, windows: Bool): Bool
pathDirectory(path: String, windows: Bool): String
trimDirectoryPath(path: String, windows: Bool): String
normalizedAbsolutePath(path: String): Result<String, FileSystemError>
joinPath(base: String, path: String): Result<String, FileSystemError>
byteString(bytes: borrowing [UInt8]): String
```

### Filesystem

```joyeer
readFile(path: String): Result<String, IOError>   // legacy helper
readFileUtf8(path: String): Result<String, FileSystemError>
readFilePrefix(path: String, maximumBytes: Int): Result<String, FileSystemError>
readIdentifiedFilePrefix(path: String, maximumBytes: Int): Result<IdentifiedFilePrefix, FileSystemError>
directoryIdentity(path: String): Result<FileIdentity, FileSystemError>
writeFileNew(path: String, contents: String): Result<Void, FileSystemError>
replaceFile(source: String, destination: String): Result<Void, FileSystemError>
createDirectory(path: String): Result<Void, FileSystemError>
listDirectory(path: String): Result<[String], FileSystemError>
fileKind(path: String): Result<FileKind, FileSystemError>   // .File, .Directory, .Symlink, .Other
isExecutableFile(path: String): Result<Bool, FileSystemError>
removeFile(path: String): Result<Void, FileSystemError>
removeDirectory(path: String): Result<Void, FileSystemError>
// POSIX only:
readSymbolicLink(path: String): Result<String, FileSystemError>
```

### Owned sequential I/O (noncopyable, deterministic `deinit`)

```joyeer
openFileRead(path: String): Result<FileReader, FileSystemError>
readFileChunk(file: inout FileReader, maximumBytes: Int): Result<String, FileSystemError>
closeFileReader(file: consuming FileReader): Result<Void, FileSystemError>

openFileNew(path: String): Result<FileWriter, FileSystemError>
writeFileChunk(file: inout FileWriter, contents: String): Result<Void, FileSystemError>
closeFileWriter(file: consuming FileWriter): Result<Void, FileSystemError>

openDirectory(path: String): Result<DirectoryReader, FileSystemError>
nextDirectoryEntry(directory: inout DirectoryReader): Result<String?, FileSystemError>
closeDirectory(directory: consuming DirectoryReader): Result<Void, FileSystemError>
```

### Standard streams

```joyeer
writeStderr(contents: String): Result<Void, StderrError>     // writes exact bytes + flushes; .WriteFailed(Int)
readStdinLine(maximumBytes: Int): Result<String, StdinError> // .EndOfInput(Int), .LineTooLong(Int), .ReadFailed(Int)
```

`readStdinLine` strips LF/CRLF, flushes stdout before blocking, and drains an
over-long line through its terminator so the next call resynchronizes.

### Host queries and clocks

```joyeer
environmentVariable(name: String): Result<String?, HostQueryError>
currentDirectory(): Result<String, HostQueryError>
executablePath(): Result<String, HostQueryError>
monotonicMilliseconds(): Result<Int, HostQueryError>
monotonicNanoseconds(): Result<Int, HostQueryError>   // zero-allocation high-res timer
wallClockMilliseconds(): Result<Int, HostQueryError>
```

### Processes

A program that calls `spawn` cannot call or take a function value of
`runProcess` or `startProcess`. Neither searches `PATH` or invokes a shell.

```joyeer
runProcess(
    executable: String,
    arguments: [String],
    workingDirectory: String
): Result<ProcessStatus, ProcessError>

startProcess(
    executable: String,
    arguments: [String],
    workingDirectory: String
): Result<ChildProcess, ProcessError>   // noncopyable; drop blocks until exit

waitProcess(child: consuming ChildProcess): Result<ProcessStatus, ProcessError>
```

`ProcessStatus` is `.Exited(Int)` or `.Signaled(Int)`.

### Error formatting helpers

```joyeer
fileSystemMessage(error: FileSystemError): String
hostQueryMessage(error: HostQueryError): String
processMessage(error: ProcessError): String
processStatusMessage(status: ProcessStatus): String
```

### IPv4 TCP networking (provisional)

`TcpListener`, `TcpConnection`, and `TcpReadQueue` are noncopyable `deinit`
owners. Addresses are IPv4 dotted-quad literals (no DNS lookup or IPv6).
`timeoutMillis < 0` blocks without timeout; `0` polls nonblocking.

```joyeer
public enum NetworkError {
    InvalidInput(Int),
    AddressInUse(Int),
    AddressNotAvailable(Int),
    PermissionDenied(Int),
    ConnectionRefused(Int),
    ConnectionReset(Int),
    MessageTooLong(Int),
    TimedOut(Int),
    Other(Int),
}

tcpListen(address: String, port: Int, backlog: Int): Result<TcpListener, NetworkError>
tcpLocalPort(listener: TcpListener): Result<Int, NetworkError>
tcpAccept(listener: TcpListener, timeoutMillis: Int): Result<TcpConnection, NetworkError>
tcpConnect(address: String, port: Int): Result<TcpConnection, NetworkError>
tcpConnectWithin(address: String, port: Int, timeoutMillis: Int): Result<TcpConnection, NetworkError>
tcpReceive(connection: TcpConnection, maximumBytes: Int, timeoutMillis: Int): Result<String, NetworkError>
tcpSend(connection: TcpConnection, contents: String): Result<Void, NetworkError>
tcpSendWithin(connection: inout TcpConnection, contents: String, timeoutMillis: Int): Result<Void, NetworkError>
tcpPoll(connections: [TcpConnection], listeners: [TcpListener], timeoutMillis: Int): Result<TcpReadiness, NetworkError>
tcpCloseConnection(connection: consuming TcpConnection): Result<Void, NetworkError>
tcpCloseListener(listener: consuming TcpListener): Result<Void, NetworkError>

// Scalable read queue owning up to 4096 connected sockets (IOCP / epoll / kqueue):
tcpOpenReadQueue(connections: consuming [TcpConnection]): Result<TcpReadQueue, NetworkError>
tcpReadQueueWait(queue: inout TcpReadQueue, timeoutMillis: Int): Result<Int?, NetworkError>
tcpReadQueueReceive(queue: inout TcpReadQueue, maximumBytes: Int): Result<String?, NetworkError>
tcpReadQueueSendWithin(queue: inout TcpReadQueue, contents: String, timeoutMillis: Int): Result<Void, NetworkError>
tcpReadQueueCloseCurrent(queue: inout TcpReadQueue): Result<Void, NetworkError>
```

### IPv4 UDP networking (provisional)

`UdpSocket` is a noncopyable `deinit` owner; payloads are binary `[UInt8]`
(including 0-byte datagrams). Incoming datagrams larger than `maximumBytes`
return `.Err(.MessageTooLong(_))` uniformly across Windows, Linux, and macOS.

```joyeer
public struct UdpDatagram {
    public let bytes: [UInt8]
    public let address: String
    public let port: Int
}
// Conforms to Equatable.

udpBind(address: String, port: Int): Result<UdpSocket, NetworkError>
udpLocalPort(socket: UdpSocket): Result<Int, NetworkError>
udpSendTo(socket: UdpSocket, bytes: [UInt8], address: String, port: Int): Result<Void, NetworkError>
udpReceiveFrom(socket: UdpSocket, maximumBytes: Int, timeoutMillis: Int): Result<UdpDatagram, NetworkError>
udpPoll(sockets: [UdpSocket], timeoutMillis: Int): Result<[Int], NetworkError>   // up to 64 sockets
udpSetReceiveBufferSize(socket: inout UdpSocket, sizeBytes: Int): Result<Void, NetworkError>
udpSetSendBufferSize(socket: inout UdpSocket, sizeBytes: Int): Result<Void, NetworkError>
udpClose(socket: consuming UdpSocket): Result<Void, NetworkError>
```

### Anchored directory transactions

For atomic directory-relative operations and locking (used by `fern` caches):
`DirectoryAnchor`, `openDirectoryAnchor(path:)`, `openChildDirectory`,
`createChildDirectory`, `listChildEntries`, `readChildFilePrefix`,
`openChildFileRead`, `writeChildFileNew`, `moveChildFileNew`,
`replaceChildFileFrom`, `publishChildFile`, `removeChildFile`,
`removeChildDirectory`, `lockDirectoryAnchor(parent:exclusive:)`,
`syncDirectoryAnchor`, `syncChildFile`, `sealChildFile`,
`canonicalFilePath`, `canonicalDirectoryPath`.

---

## `Http` (provisional)

Pure-Joyeer HTTP/HTTPS client, incremental UTF-8 line streaming (e.g., SSE
and JSONL), and full-duplex WebSocket client (`ws://` and `wss://`).

- **Platform status:** Windows is implemented over WinHTTP (links `winhttp`
  automatically only when `Http` is imported). POSIX currently returns an
  unimplemented error placeholder.

### HTTP / SSE streaming

```joyeer
public struct HttpResponse {
    public let statusCode: Int
    public let body: String
}
// Conforms to Equatable.

// Noncopyable RAII handle (deinit closes request -> connect -> session).
public struct HttpLineStream {
    public let statusCode: Int
    public mutating func readNextLine(): Result<Optional<String>, String>
    public mutating func readAllRemaining(): Result<String, String>
}

public func httpRequest(
    method: String,
    useTls: Bool,
    host: String,
    port: Int,
    path: String,
    headers: String = "",
    body: [UInt8] = [],
    timeoutMs: Int = 30000,
    userAgent: String = "JoyeerHttp/1.0"
): Result<HttpResponse, String>

public func openHttpStream(
    method: String,
    useTls: Bool,
    host: String,
    port: Int,
    path: String,
    headers: String = "",
    body: [UInt8] = [],
    timeoutMs: Int = 60000,
    userAgent: String = "JoyeerHttp/1.0"
): Result<HttpLineStream, String>
```

Pass HTTP headers as `\r\n`-delimited lines, e.g.
`"Content-Type: application/json\r\nAuthorization: Bearer ..."`. For SSE
streaming, read lines in a loop with `&stream.readNextLine()` and feed each
line to `Foundation.parseSseLine(line:)`.

### WebSocket client

```joyeer
public enum WebSocketMessage {
    Text(String),
    Binary([UInt8]),
    Closed,
}
// Conforms to Equatable.

// Copyable handle for concurrent full-duplex sends while the owning WebSocket stays alive.
// Join any worker holding a WebSocketSender before closing or dropping the owning WebSocket.
public struct WebSocketSender {
    public func sendText(text: String): Result<Void, String>
    public func sendBinary(bytes: [UInt8]): Result<Void, String>
    public func shutdown(status: UInt16 = 1000, reason: String = ""): Result<Void, String>
}

// Noncopyable RAII WebSocket handle (deinit closes socket -> connect -> session).
public struct WebSocket {
    public func sender(): WebSocketSender
    public func sendText(text: String): Result<Void, String>
    public func sendBinary(bytes: [UInt8]): Result<Void, String>
    public func receive(maxBytes: Int = 1048576): Result<WebSocketMessage, String>
    public mutating func close(status: UInt16 = 1000, reason: String = ""): Result<Void, String>
    public mutating func forceClose(): Void
}

public func openWebSocket(
    useTls: Bool,
    host: String,
    port: Int,
    path: String,
    headers: String = "",
    timeoutMs: Int = 30000,
    userAgent: String = "JoyeerHttp/1.0"
): Result<WebSocket, String>
```

`reason` on `close`/`shutdown` must not exceed 123 UTF-8 bytes. Use
`&ws.forceClose()` after `receive()` has already observed `.Closed` or a
transport error to release handles immediately without waiting for a peer close
frame.

---

## `Audio` (provisional)

Full-duplex low-latency signed 16-bit LE PCM audio capture and playback.

- **Platform status:** Windows is implemented over native WASAPI using
  `AudioCategory_Communications` for OS-level echo cancellation (AEC).

```joyeer
// Noncopyable RAII microphone capture stream producing signed 16-bit LE PCM bytes.
public struct AudioInput {
    public let sampleRate: Int
    public let channels: Int
    public func readChunk(maxBytes: Int = 4800, timeoutMs: Int = 40): Result<[UInt8], String>
    public mutating func close(): Void
}

// Copyable thread-safe handle for cross-thread playback writes and flushes.
public struct AudioOutputHandle {
    public func writePcm(bytes: [UInt8]): Result<Void, String>
    public func flush(suppressMs: Int = 0): Void
    public func bufferedMillis(): Int
    public func playedMillis(): Int
}

// Noncopyable RAII speaker playback stream with non-blocking ring buffer and click-free flush.
public struct AudioOutput {
    public let sampleRate: Int
    public let channels: Int
    public func handle(): AudioOutputHandle
    public func writePcm(bytes: [UInt8]): Result<Void, String>
    public func flush(suppressMs: Int = 0): Void
    public func bufferedMillis(): Int
    public func playedMillis(): Int
    public mutating func close(): Void
}

public func openAudioInput(sampleRate: Int = 24000, channels: Int = 1): Result<AudioInput, String>
public func openAudioOutput(sampleRate: Int = 24000, channels: Int = 1): Result<AudioOutput, String>
public func sleepMillis(ms: Int): Void
public func pcm16Level(bytes: [UInt8]): Float   // peak-normalized mean amplitude in 0.0 .. 1.0
```

Supported `sampleRate` range is `8000..96000` and `channels` is `1` (mono) or
`2` (stereo). `flush(suppressMs:)` drops queued audio cleanly (optionally
suppressing brief tail playback for barge-in).

---

## `Benchmark`

In-process nanosecond benchmarking harness with warmup, iteration calibration,
percentile statistics, checksum validation, and JSONL/CSV stdout output.

```joyeer
benchmarkCase(name: String, run: (Int): Int, expectedChecksum: Int?): BenchmarkCase
benchmarkCaseWithHooks(
    name: String,
    setUp: (): Void,
    run: (Int): Int,
    tearDown: (): Void,
    expectedChecksum: Int?
): BenchmarkCase

runBenchmarks(cases: [BenchmarkCase], args: [String]): Int
computeStats(samples: [Int]): SampleStats
```

Example benchmark program:

```joyeer
import Benchmark

func sumBench(iterations: Int): Int {
    var checksum = 0
    for _ in 0..<iterations {
        var s = 0
        for i in 1...100 { s += i }
        checksum += s
    }
    return checksum
}

func main(args: [String]): Int {
    return runBenchmarks(
        cases: [
            benchmarkCase(name: "sum-100", run: sumBench, expectedChecksum: .Some(5050)),
        ],
        args: args)
}
```

Supported CLI flags parsed by `runBenchmarks`: `--list`, `--smoke`,
`--filter <substr>`, `--warmup <n>`, `--samples <n>`, `--min-sample-ms <ms>`,
`--iterations <n>`, `--format jsonl|csv`.

---

## `Compression` (optional module)

Classic ZIP (and JAR) creation, central-directory listing, and bounded
in-memory extraction backed by a separate miniz static archive (linked only
when `Compression` is imported). Not bare DEFLATE, zlib, or gzip.

```joyeer
public enum ZipMethod { Stored, Deflate }

public struct ZipEntry {
    public let name: String
    public let contents: [UInt8]
}

public struct ZipEntryInfo {
    public let name: String
    public let isDirectory: Bool
    public let size: Int
    public let compressedSize: Int
    public let crc32: UInt32
    public let isSupported: Bool
    // plus isRegularFile and internal offsets
}

// In-memory ZIP operations:
createZip(entries: [ZipEntry], method: ZipMethod, maximumBytes: Int): Result<[UInt8], CompressionError>
listZip(archive: [UInt8], maximumEntries: Int, maximumNameBytes: Int): Result<[String], CompressionError>
extractZipEntry(archive: [UInt8], index: Int, maximumBytes: Int): Result<[UInt8], CompressionError>
zipEntries(archive: [UInt8], maximumEntries: Int, maximumNameBytes: Int): Result<[ZipEntryInfo], CompressionError>
readZipEntry(archive: [UInt8], entry: ZipEntryInfo, maximumBytes: Int): Result<[UInt8], CompressionError>

// Disk ZIP/JAR helpers:
openZipFile(
    path: String,
    maximumFileBytes: Int,
    maximumEntries: Int,
    maximumNameBytes: Int
): Result<ZipArchive, ZipFileError>
readZipArchiveEntry(archive: ZipArchive, entry: ZipEntryInfo, maximumBytes: Int): Result<[UInt8], CompressionError>
readZipFile(
    path: String,
    maximumFileBytes: Int,
    maximumEntries: Int,
    maximumNameBytes: Int,
    maximumEntryBytes: Int,
    maximumTotalBytes: Int
): Result<[ZipFileEntry], ZipFileError>
```

For multi-entry extraction, prefer `zipEntries` + `readZipEntry` (or
`openZipFile` + `readZipArchiveEntry`) over repeated `extractZipEntry(index:)`,
which re-parses the central directory on every call.
