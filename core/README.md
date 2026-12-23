# core

Shared C++23 library used by all other projects in this repo. Provides TCP networking, reusable design patterns, crypto, and general-purpose utilities.

## What's inside

### TCP networking (`core/network/`)

Asio-based stack for building networked applications:

| Class | Role |
|---|---|
| `TcpServer` | Listens for incoming connections; calls a factory lambda to create sockets |
| `TcpClient` | Connects to a server once and reports failures via an error callback; reconnecting is up to the caller |
| `TcpConnection` | A single bidirectional connection with an error callback |
| `TcpCommunicator` | Higher-level send/receive wrapper over a connection |
| `Packer` / `Unpacker` | Serializes and deserializes messages over TCP via an `ISource` interface |

How the classes fit together:

```mermaid
classDiagram
    direction LR
    class Server {
        listen()
        onConnection()
        onCreateConnection()
    }
    class Client {
        connect()
        onConnect()
    }
    class Connection {
        read()
        write()
        setTimeout()
    }
    class Communicator {
        sendAsync()
        onMsg()
    }
    class ISource {
        <<interface>>
    }
    Server ..> Connection : creates on accept
    Client ..> Connection : creates on connect
    Communicator --> Connection : sends and receives via
    Communicator ..> Packer : frames outgoing
    Communicator *-- Unpacker : reassembles incoming
    Packer --> ISource : reads from
    ISource <|.. StringSource
```

`Connection` moves raw bytes, `Communicator` turns them into whole messages. Each
message travels as a length prefix followed by the payload:

```mermaid
flowchart LR
    subgraph sender [Sender]
        A["sendAsync(msg)"] --> B["Packer<br/>length + payload"] --> C["Connection::write"]
    end
    subgraph receiver [Receiver]
        D["Connection::read"] --> E{"Unpacker"}
        E -- incomplete --> D
        E -- complete --> F["onMsg(msg)"]
        E -- "length over 64 MiB" --> G["close connection"]
    end
    C -- TCP --> D
```

### Design patterns (`core/patterns/`)

| Class | Description |
|---|---|
| `Observable<T>` | Multi-argument event notifier; observers register and are called on `notify()` |
| `ScopedObserve<T>` | RAII wrapper that unregisters the observer on destruction |
| `Callback<T>` | List of typed handlers, all called when the callback is invoked |
| `Singleton<T>` | Classic singleton with controlled lifetime |

### Utilities (`core/utils/`)

| Header | Provides |
|---|---|
| `Crypto.h` | SHA-256 hashing via OpenSSL |
| `Log.h` | spdlog-based logger setup (`configureLogger`) |
| `File.h` | File read helpers (`readLines`, `path2s`) |
| `Str.h` | String conversions, `humanizeDuration`, `humanizeBytes`, UTF-8 lowercase |
| `Sys.h` | Active username, interactive-session detection, memory usage |
| `Dirs.h` | Platform-correct config / cache / data / log directories |
| `StopWatch.h` | High-resolution elapsed time |
| `ScopedLog.h` | RAII scope logger that logs entry/exit at a given level |
| `SingleInstanceChecker.h` | Prevents running more than one copy of a process |
| `Throw.h` | Checked-throw helpers |

## Building

`core` is not built standalone — it is always built as part of the monorepo:

```bash
cmake --preset vcpkg-debug
cmake --build --preset vcpkg-debug
```

## Tests

```bash
ctest --test-dir build/debug -R "core"
# or directly:
./build/debug/core/test/core-test
```

Test source is under [test/](test/) and covers the network stack, design patterns, and utilities.

## Namespaces

- `tcp::` — networking classes
- `dp::` — design pattern classes
- `core::utl::` — logging utilities
- `core::str::` — string utilities
- `core::sys::` — system utilities
- `core::dirs::` — directory helpers
- `core::file::` — file helpers
