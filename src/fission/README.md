# FISSION identifier compatibility

This module mirrors FISSION's current deterministic identifier rules. The shared
base hash is case-insensitive DJB2 (`hash = hash * 33 + byte`, starting at 5381).
FISSION recently centralized this base function as `fission_hash_string_ci()`.
The MUCK implementation uses the same arithmetic and ASCII case-folding.

## Identifier catalogue

| Identifier | Key construction | Allocation |
|---|---|---|
| Prototype PID | `modName:protoName` | `0x800000 + hash % (0xFFFFFF - 0x800000 + 1)`, packed with object type in bits 24-31. |
| Message block base | `modName:blockKey` | Hash selects one fixed-size block in the range associated with the message block type. |
| GVAR index | Normalize `modName:symbol` to lowercase ASCII alphanumeric, `_`, and `:` | `4096 + hash % 4096` |
| Combat-AI packet | Same symbol-key normalization as GVAR | `4096 + hash % 4096` |
| Party-member stable ID | Same symbol-key normalization as GVAR | Full 32-bit hash. |
| Elevator ID | `modName:sectionName` | `0x40000000 | (hash & 0x3FFFFFFF)` |
| Pip-Boy quest slot | `modName:decimalOffset` | `200 + hash % 800` (slots 200-999). |
| Quest namespace | Filename basename without extension | Full 32-bit hash. |
| World-map namespace | Filename basename without extension | Full 32-bit hash. |
| Mod map slot | `lookupName|decimalNamespace|decimalLocalIndex` | `200 + hash % 1800` (slots 200-1999). |
| Encounter-table slot | `lookupName|decimalNamespace|decimalLocalIndex` | `1024 + hash % 1024` (slots 1024-2047). |
| Named-encounter slot | `name|decimalNamespace|decimalLocalIndex` | `1024 + hash % 1024`. |
| Lazy named-encounter slot | `name|decimalNamespace` | `1024 + hash % 1024`. |
| Area slot | `areaName|decimalNamespace|decimalLocalIndex` | `200 + hash % 4800` (slots 200-4999). |

### Message block ranges

The `MessageBlockType` values and ranges mirror FISSION's `gModBlockRanges`:

| Type | Start | Max (inclusive) | Block size |
|---|---:|---:|---:|
| Map | 5,000 | 500,000 | 100 |
| Area | 500,001 | 1,000,000 | 30 |
| Prototype | 5,000 | 1,000,000 | 1,000 |
| Pip-Boy | 100,000 | 1,000,000 | 200 |
| Combat | 30,000 | 1,000,000 | 1,000 |
| Combat AI | 100,000 | 1,000,000 | 1,000 |
| Quests | 20,000 | 1,000,000 | 100 |
| World map | 20,000 | 1,000,000 | 500 |

For a message type, `blockCount = (max - start + 1) / blockSize`; the selected
base is `start + (hash % blockCount) * blockSize`.

## Non-DJB2 content indices

These are intentionally separate from the shared string hash:

- **Art index:** FISSION filters the supplied asset basename to ASCII letters,
  digits and underscores, lowercases letters, then folds the normalized text
  as base 36 using `uint64_t` arithmetic. It returns `4096 + value % 4096`.
  The original art routine treats `_` as a digit through its non-numeric branch
  (`'_' - 'a' + 10 == 8`); this compatibility detail is preserved.
- **Script index:** FISSION takes at most the first 13 bytes of the script name,
  lowercases ASCII letters, ignores underscores and other non-alphanumerics,
  and folds the remaining digits/letters as base 36. The result is
  `vanillaCount + value % (4096 - vanillaCount)`.

## Deliberate exclusions

- `export.cc::_hashName()` is a 1,013-bucket runtime lookup-table hash for
  external variables/procedures, not a content identifier.
- `worldmap.cc::wmHashLookupName()` uses a separate multiply-by-31 map lookup
  calculation, but in the inspected source snapshot it has no call sites.
- The other multiply-by-31 and FNV calculations in `worldmap.cc` choose visual
  fallbacks/offsets; they are not mod content IDs.

Hash-derived slots can collide. This module reproduces the identifier rules;
collision discovery/reporting remains the responsibility of the FISSION/MUCK
project registry and validation layers.

## Script registration

FISSION's script table is a shared 0-based program-index table, separate from the
high-byte script execution type stored in a runtime SID. The base
`scripts/scripts.lst` (or `scripts/<language>/scripts.lst` when present) reserves
one index per line read, including unnamed/comment-only lines. A listed program
name is the text before the first lowercase `.int` and may be at most 13 bytes.
The `local_vars=` value is read only from lines that also contain `#`.

Supplementary `scripts/scripts_<mod>.lst` files are enumerated, deduplicated by
case-insensitive filename, then processed in case-sensitive filename order. A
mod script's index is calculated by `makeScriptIndex(name, vanillaCount)`,
using the existing base-36 filename rule; the
mod filename suffix is informational and is not part of the index hash. If two
entries claim the same slot, FISSION keeps the first sorted entry and skips the
later one. Unlike art assets, script-slot collisions are not resolved by
load-order replacement and must not be assigned fallback indices.

The compiled `scripts/<name>.int` is an opaque runtime resource. MUCK's registry
records its resolved path and whether a file is mounted; it does not decode or
compile `.int` bytecode. Localized compiled programs under
`scripts/<language>/` are preferred when present, with the default path used
otherwise.
