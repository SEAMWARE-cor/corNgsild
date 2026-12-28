# corNgsild — NGSI-LD Validation & Format Conversion

The NGSI-LD engine of the coraine context broker: payload validation, the
normalized/concise/simplified format conversions, the query/scope/geo expression
languages, the subscription & registration caches, entity merge/replace logic, and
the distributed-operation (context-source) machinery. It sits on top of
[`corRest`](https://github.com/SEAMWARE-cor/corRest) (transport) and [`corJsonld`](https://github.com/SEAMWARE-cor/corJsonld) (context handling)
and targets **ETSI GS CIM 009 (NGSI-LD)**.

- **Version:** post-0.2.0
- **Language:** C
- **License:** [Apache License 2.0](LICENSE) — Copyright 2026 Seamware

> corNgsild is a large library. This README is an orientation map — the feature
> areas and their main entry points — not an exhaustive function list. Each area's
> header (`Ld*.h` / `ld*.h`) carries the detailed contract.

## Architecture

The umbrella header exposes a per-request state struct, `CorNgsild` (see
`CorNgsild.h`), reached as `corNgsild`: it lives in corRest's request state
(`corRest.userData`), so it follows the request to whatever thread runs it; a
thread with no request bound gets a per-thread fallback. It holds the parsed URL
parameters and their derived forms
(`id`/`idV`, `type`/`typeExpr`, `q`/`qExpr`, `scopeQ`/`scopeExpr`, `pick`/`pickTree`,
`datasetId`, …). Service routines populate and read this state; the rest of the
library is the set of operations performed against it.

```c
#include "corNgsild/corNgsild.h"
```

## Feature areas

### Validation (`LdCheck.h`, `ldCheck*.h`)

Structural and semantic validation of incoming payloads:
`ldCheckEntity`, `ldCheckAttribute`, `ldCheckSubscription`, `ldCheckRegistration`,
`ldCheckGeo` (GeoJSON / geo-properties), `ldCheckDateTime` (ISO 8601),
`ldCheckUri`. Attribute-type detection lives in `ldAttrTypeDetect` /
`LdAttrType.h`. Problems are reported via `LdProblem.h` / `ldError.h` as
NGSI-LD ProblemDetails.

### Format conversion

NGSI-LD's three representations and the projections over them:
- **normalized / concise / simplified** — `ldRender`, `ldToConcise`, `ldToSimplified`,
  `LdFormat.h`, `ldEntityToApi` / `ldApiEntityToDbModel` (API ↔ DB model).
- **GeoJSON** output — `ldToGeoJson`.
- **LanguageProperty reduction** — `ldLangReduce`.
- **temporal / aggregated values** — `ldToTemporalValues`, `ldToAggregatedValues`.
- **pick / omit projection** (§ 7.3.2) — `ldPickOmit`, `LdProj.h`.

### Expression languages

Parsers + matchers/renderers for the NGSI-LD filter languages:
- **q** query language — `LdQ.h`, `ldQParse`, `ldQRender`, `ldQAttrs`.
- **scopeQ** — `LdScopeExpr.h`, `ldScopeMatch`.
- **type selection** (OR-of-AND) — `LdTypeExpr.h`.
- **geo-relations** — `LdGeoRel.h`.

### In-memory caches

- **Subscriptions** — `LdSubCache.h` (matching engine, status, counters).
- **Registrations** — `LdRegCache.h`.
- **Periodic notifications** — `LdPernotCache.h` / `ldPernotLoop`.
- **Snapshots** — `LdSnapshotCache.h`.
- **EntityMap** — `LdEntityMap.h` (frozen pagination over distributed queries).

### Entity operations

Merge, fragment and attribute-set logic shared by the write endpoints:
`ldEntityMerge` (RFC 7396-style merge with the NGSI-LD null marker),
`ldEntityAttrsSet`, `ldEntityFragment`, `ldEntityMatch`.

### Distributed operations & forwarding

Context-source registration dispatch and result assembly:
`ldDistOp`, `ldForwarding` / `LdForwarding.h`, `ldDistMerge`, `ldDistSub`,
`ldDiscovery` / `ldDiscoveryForward`, plus `LdOp.h` (the atomic-operation bitmap)
and context-source aliasing / loop detection (`ldCsourceAlias`).

### Notifications

`ldSubscriptionNotify`, `ldNotifyTransport` (non-HTTP schemes, through an application hook), `ldNotifyDefer` (post-response delivery),
`ldNotifyV2` (notifications in NGSIv2's formats - `notification.format` `x-ngsiv2-*` - and NGSIv2's custom
notifications - the endpoint member `x-ngsiv2-httpCustom` - rendered and checked through hooks the NGSIv2 API plugin
installs), subscription counters and stats flushing (`ldSubStatsFlush`, `ldStatsFlushLoop`).

### Lifecycle

`ldInit` initializes the library; trace levels are in `ldTraceLevels.h`.

## Building

```bash
make            # build libcorNgsild.a (+ .so)
make debug      # debug build
make ci         # clean + install
make di         # debug + install
```

Optional parts, each `1` (the default) or `0` - left out of the build:

- `COR_WITH_EVENT_STREAM` - notifications on an event stream (`ldNotifyStream.h`)
- `COR_WITH_NGSIV2_FORMATS` - what an NGSIv2 subscription has, on an NGSI-LD Subscription: notifications in NGSIv2's
  formats and NGSIv2's custom notifications (`ldNotifyV2.h`), a regular expression on the entity type
  (`entities[].x-ngsiv2-typePattern`, `ldEntityMatchTypePattern`); `0`: all three are refused

`libcorNgsild.a` links statically into its consumers. Sibling repos must be present
(the build references `../<lib>/lib<lib>.a`).

## Dependencies

Sibling Cor-Lib repos:

- [`corRest`](https://github.com/SEAMWARE-cor/corRest) — REST server + HTTP client (transport)
- [`corJsonld`](https://github.com/SEAMWARE-cor/corJsonld) — JSON-LD context expansion / compaction (it brings
  [`corHash`](https://github.com/SEAMWARE-cor/corHash), which corNgsild does not call itself)

Sibling repos:

- [`corAlloc`](https://github.com/SEAMWARE-cor/corAlloc) — arena allocator (`CorAlloc`)
- [`corTree`](https://github.com/SEAMWARE-cor/corTree) — the tree (`CorNode`)
- [`corJson`](https://github.com/SEAMWARE-cor/corJson) — JSON parsing and rendering
- [`corBase`](https://github.com/SEAMWARE-cor/corBase) — core utilities and the library log (`COR_LIB_*`)
- [`corLog`](https://github.com/SEAMWARE-cor/corLog) — logging and trace levels

Plus `pthread`.

## Unit tests

```sh
make test                  # build and run them: obj/<build>/corNgsildTest
make test T=<text>         # only those with the text in their name (<file>.<test>)
make test-san              # under the address and undefined-behaviour sanitizers
make test-valgrind         # under valgrind: an error or a leak fails the test it is in
make coverage              # the lines of each source file, and how many of them the tests ran
make arm64-test            # built for aarch64, run under QEMU
```

The tests are in `test/`, on corBase's runner (corBase's README, "Unit tests"); `test/mocks.h` has the functions a test can
replace. They link the sibling libraries (`../corJsonld`, `../corHash`, `../corRest`, `../corHttp`, `../corJson`, `../corTree`, `../corAlloc`, `../corLog`, `../corBase`), built. CI runs all of this for every pull request, on x86-64 and ARM, and the
tests on macOS.
