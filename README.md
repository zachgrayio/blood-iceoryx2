# blood-iceoryx2

Shared-memory IPC bindings for [Blood](https://github.com/anomalyco/blood) `0.0.28` over the [iceoryx2](https://github.com/eclipse-iceoryx/iceoryx2) C ABI: Publish/Subscribe, Blackboard, Events, Request/Response, and Node/Service Discovery.

![blood-iceoryx2 patterns](docs/patterns.svg)

## What this adds over upstream Blood

Upstream `anomalyco/blood` `0.0.28` does **not** include an `iceoryx2` package or shared-memory zero-broker IPC middleware (only standard sockets/pipes).

`blood-iceoryx2` provides linear-resource Blood bindings over the native Rust `iceoryx2-ffi-c` static archive (no runtime Cargo dependency and no application-specific IPC schema):

- **Publish / Subscribe (`Bus`)**: paired publisher/subscriber for 16-byte-aligned dynamic byte slices (`open_bus`, `publish`, `receive`, `close_bus`); copies received payloads and immediately returns the middleware loan.
- **Blackboard (`Board`, `View`, `Producer`)**: fixed-size, 8-byte-aligned shared state (`u8` key `0`) with exclusive writer acquisition (`Error.Busy` on second writer) and lock-free multi-reader snapshots.
- **Events (`Listener`, `Notifier`, `Events`)**: byte-ID (`0..=255`) notification channels with coalesced 256-bit `Events` bitsets, nanosecond timed waits or nonblocking drains (`wait`), and a borrowable Unix poll `descriptor`.
- **Request / Response (`Server`, `Request`, `Pending`)**: linear server requests and client pending responses with bounded payload sizes.
- **Node & Service Discovery (`nodes`, `confirm_dead`, `backing`, `force_remove`)**: snapshots alive/dead/inaccessible nodes by `(Uuid, name)` with opt-in dead-node cleanup, and inspects service backing (`.Absent`, `.StaticOnly`, `.Live`).

## Native dependency

Build the exact pinned [`iceoryx2` revision](https://github.com/zachgrayio/iceoryx2/tree/0db91497576c27c48a27bf29db31e1eb4d695762) (`0db91497576c27c48a27bf29db31e1eb4d695762`, which adds the [service availability extension](https://github.com/zachgrayio/iceoryx2/pull/2)) for your 64-bit host target. The C ABI and static config layout are revision-specific — a different system `iceoryx2` version is not a drop-in substitute:

```sh
git clone https://github.com/zachgrayio/iceoryx2.git
cd iceoryx2
git checkout 0db91497576c27c48a27bf29db31e1eb4d695762
cargo build --release --locked -p iceoryx2-ffi-c --no-default-features --features std
# Copy target/release/libiceoryx2_ffi_c.a (Windows MSVC: iceoryx2_ffi_c.lib)
# into your project's lib/ directory.
```

## Benchmarks

Measured locally on Linux x86_64 (`blood build --release`, `Blood 0.0.28`, `Clang 23.1.8`, Intel Core i9-12900H, same-host shared memory):

| IPC Pattern | Operation | Measured Latency |
| --- | --- | ---: |
| **Blackboard** | `publish_board` + `read_board` (64 B) | **40 ns / op** |
| **Publish / Subscribe** | `publish` + `receive` (1 KiB) | **569 ns / msg** |
| **Request / Response** | `submit` (opens fresh client) + `accept` + `reply` + `response` (256 B) | **1.31 ms / call** |

*Note: `submit()` opens and drops a private `iceoryx2` RPC service/client handle per request; use `Bus` (pub/sub) or `Board` (blackboard) for high-frequency hot paths.*

## Quick start (Blood 0.0.28)

With [Blood 0.0.28](https://github.com/anomalyco/blood/releases/tag/v0.0.28), add the package and its three C callbacks:

```sh
blood pkg add github:zachgrayio/blood-iceoryx2@v0.1.0 --name iceoryx2 --caps Fs --allow-ffi \
  --allow-callback blood_iox_key_eq \
  --allow-callback blood_iox_visit \
  --allow-callback blood_iox_event
```

Keep `libiceoryx2_ffi_c.a` (or `iceoryx2_ffi_c.lib`) in your **application's** `lib/` directory and declare `lib_dirs: ["lib"]` in your application's `package.blood` (do not edit Blood's dependency cache):

```blood
Package {
    name: "example"
    toolchain: "0.0.28"
    test_caps: [.Fs]
    deps: [
        Dep {
            name: "iceoryx2"
            source: .Git { url: "https://github.com/zachgrayio/blood-iceoryx2.git", tag: "v0.1.0" }
            caps: [.Fs]
            allow_ffi: true
            allow_callbacks: ["blood_iox_key_eq", "blood_iox_visit", "blood_iox_event"]
        }
    ]
    ffi: Ffi { common: Link { lib_dirs: ["lib"] } }
}
```

Save as `example.blood`, then run `blood pkg lock` and `blood test --frozen`:

```blood
namespace example

test "publish and receive over shared memory" {
    provide { iceoryx2.Native, std.sys.SystemFs } {
        let root = "/tmp/blood-iox-demo"
        std.sys.Fs.make_dir_all(root)?
        defer { let _ = try std.sys.Fs.remove_tree(root) }

        let cfg = iceoryx2.Config { root, prefix: "demo_" }
        let node = iceoryx2.open_node(cfg, "producer")?
        defer iceoryx2.close_node(move node)

        let bus = iceoryx2.open_bus(node, "updates", iceoryx2.BusConfig { max_bytes: 4096 })?
        defer iceoryx2.close_bus(move bus)

        let data = std.bytes.Bytes.zeroed(8)
        data.put_u64_le(0, 42)
        iceoryx2.publish(bus, data)?

        let .Some(got) = iceoryx2.receive(bus)? else { assert false; return }
        assert std.bytes.load_u64_le(got.view_of(), 0) == 42
    }
}
```

## API overview

| Area | Symbols |
| --- | --- |
| **Node** | `Config`, `CONNECTION_BYTES`, `Node`, `open_node`, `close_node`, `Native`, `Error`. |
| **Pub/Sub** | `BusConfig`, `Bus`, `open_bus`, `publish`, `receive`, `close_bus`. |
| **Blackboard** | `Layout`, `Board`, `View`, `Producer`, `create_board`, `open_board`, `board_view`, `board_writer`, `read_board`, `publish_board`, `close_board`, `close_view`, `close_writer`. |
| **Events** | `MAX_EVENT_ROOT`, `EventConfig`, `Listener`, `Notifier`, `Events` (`.contains`, `.is_empty`), `open_events`, `open_notifier`, `notify`, `wait`, `descriptor`, `close_listener`, `close_notifier`. |
| **Req/Resp** | `Server`, `Request`, `Pending`, `server`, `accept`, `request_data`, `reply`, `drop_request`, `close_server`, `submit`, `response`, `drop_pending`. |
| **Discovery** | `State`, `NodeInfo`, `Pattern`, `Backing`, `nodes`, `confirm_dead`, `backing`, `force_remove`. |

## Scope & operational notes

- **Linear ownership**: every handle (`Node`, `Bus`, `Board`, `View`, `Producer`, `Listener`, `Notifier`, `Server`, `Request`, `Pending`) is `linear` and must be explicitly closed/dropped. Raw pointers and callbacks stay private inside the package (`visit.c` copies borrowed node metadata during enumeration).
- **Short private root**: use an existing short, private directory (`root.len() + CONNECTION_BYTES <= 255`, and `<= MAX_EVENT_ROOT` (46 bytes) when using events due to `sockaddr_un` limits) and a short unique `prefix` (`1..=15` bytes).
- **Nonblocking receives**: `receive`, `accept`, and `response` are nonblocking. Configure matching payload bounds on both ends.
- **Darwin events**: `descriptor` is Unix-only; Darwin notification behavior is not covered by the native event test (use a separate wake channel on macOS).
- **Crash recovery**: `confirm_dead` rechecks `(id, name)` and defaults to `cleanup: false`. `backing` is an observation, not a lease; callers of `force_remove` must exclude concurrent openers and prove abandonment externally.

## Development

Install `lib/libiceoryx2_ffi_c.a` first, then run:

```sh
blood pkg fetch
blood check --frozen
blood lint --frozen
blood test --frozen
```

## Origin

Independent MIT-licensed package extracted from the [downstream Blood library](https://github.com/zachgrayio/blood/tree/e0c94ebfd7fcc82690bed354ce370fa3d154cda5/pkg/iceoryx2) to run on stock Blood `0.0.28`.
