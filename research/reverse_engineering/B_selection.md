# Investigation B: commando selection, abilities and inventory

Exe SHA-256 `349fab97…0dd7`. Static analysis, 2026-12-16. Conventions: see [README.md](README.md).

## Summary
| Question | Answer | Confidence |
|---|---|---|
| How is the selected commando represented? | The interface controller (*analyst: InterfaceCtl*, object at `ClassEngineJuego+0x1428`, no RTTI) holds the **current sub-interface** at `+0x380`. For an ally this is a `ClassSubInterfaceAliado` whose `+0xdb8` is the **`ClassBichoAliado`** unit | Strongly supported |
| How are selection changes processed? | Keys 0–9 → global hot-key table → `FUN_00601530(n)` → `MessageBus::Send(…, MSG_SELECCIONAALIADO 0x51, n, 0)`. Clicking an ally in the world → `0x5eb880` → `FUN_005e70a0` | Confirmed (path); Strongly supported (receiver) |
| Can the selected character be identified reliably? | Yes: from `InterfaceCtl+0x380` → sub-interface **token string at `+8`** (e.g. `COMANDO`) and unit pointer `+0xdb8` | Strongly supported |
| How is the character type represented? | By the **token** from mission data: `COMANDO` = Green Beret, `FRANCOT` = Sniper, `LANCHERO` = Marine, `ARTIFIC` = Sapper, `CONDUC` = Driver, `ESPIA` = Spy (`PILOTO` in one mission) | Confirmed (data), Strongly supported (mapping to the manual's commandos) |
| How are abilities determined? | Per-unit list of **action objects** declared in mission data (`.ACCIONES [ [ AuAcuchillar [ .CARISMA 200 ] ] … ]`), instantiated by `FUN_005c0b50` from the action registry | Confirmed |
| How is inventory represented? | Per-sub-interface array of **knapsack slots** (0x94 bytes each, pointer `+0xd80`, count `+0xd84`), filled from mission `.ITEMS [ [ .TOKEN IT_CUCHILLO ] … ]` plus static item defaults | Confirmed (layout); Strongly supported (count field) |

## B.1 Selection input path (Confirmed)
- Hot-key table rows `0x7724b0…0x772588`: key `'0'..'9'`, descr "Seleccion Comandos", handler `0x601530`, arg = digit.
- `0x601530` (disassembly):
  ```
  push 0; push arg; push 0x51; push engine->id; push this->id
  mov ecx,[0x7b72d8]; call 0x616480   ; MessageBus::Send(from, to, MSG_SELECCIONAALIADO, n, 0)
  ```
- `ClassEngineJuego` (handler `0x594d10`) lists `MSG_SELECCIONAALIADO` among its handled messages.
  - *Strongly supported:* it switches `InterfaceCtl+0x380` to the n-th sub-interface.
  - Not traced to the exact assignment yet (Unknown: function that writes `+0x380` on 0x51). `FUN_005ea180` initialises `+0x380 = +0x378`, so `+0x378` is *Hypothesis*: the "no selection / multiple" sub-interface.
- World click on an ally: `0x5eb880` checks the picked element. `FUN_005e7580(name)` looks the element's token up among the sub-interfaces (array `InterfaceCtl+0x370`, count `+0x36c`, name compared at `subinterface+8`). If one is found and the current sub-interface does not want the click (`vtbl[+0x54]` returns 0), it calls `FUN_005e70a0(sub, 0)`. *Strongly supported:* this selects that commando.

## B.2 Objects involved
| Object | Class (RTTI) | Key fields (analyst-identified offsets) |
|---|---|---|
| Interface controller | none (non-polymorphic) | `+0x320` `ClassVentanaMenuUsar*` (knapsack/use menu); `+0x334/+0x338` crouch/stand buttons; `+0x370/+0x36c` sub-interfaces array/count; `+0x378` default sub-interface (Hyp.); **`+0x380` current sub-interface**; `+0x1dc` pending "click mode" object (`ClassPulsacionPendiente*`); `+0x2e8/+0x2ec` cursor ids (D) |
| Per-commando panel | `ClassSubInterfaceAliado` (vftable 0x6f8ae4; ctor `0x5dc760`; size 0xF98) | `+8` token string; `+0xd80/+0xd84` slot array/count; `+0xdb4` *analyst: panelState*; `+0xdb8` unit; `+0xdbc` armed slot; `+0xdc0` selected slot; `+0xf80` → `unit+0x328` (user-control block) |
| Unit (commando) | `ClassBichoAliado` (ctor `0x5603d0`) | `+0x304` capability mask (used with element flags `+0x23c`, see D); `+0x30c` bit 0 used by the ground-move check; **`+0x328..+0x334`** cursor set; `+0x338` flags; **`+0x33c` active user action**; `+0x34c..+0x35c` action list (vector) |

## B.3 Abilities = action objects (Confirmed)
Mission data (`WARGAME.DIR`, plain text sections) declares each ally's actions, e.g. the Green Beret (`.CLASS BICHOALIADO .TOKEN COMANDO`):
```
.ACCIONES [ [ AcUsaHab [ .CARISMA 300 ] ] [ AcDetenido … ] [ AuUsar … ] [ AuCoger … ] [ AuBeHome … ]
            [ AuUsarVehiculo … ] [ auEscalar [ .CARISMA 200 .ESCALAMUROS SI ] ] [ AuGoTo … ]
            [ AuDisparar [ .CARISMA 200 .ARMAS PISTOLA ] ] [ AcMuerte … ] [ AuAcuchillar … ]
            [ AuCogeBarril … ] [ AuManejaSegnuelo [ … .OBJETOS [ [ .TOKEN SEGNUELOUNO .ACTIVABLE SI ] ] ] ] [ AuGarfio … ] ]
```
- `FUN_005c0b50(unit, data, name)` finds `name` in the **action registry** (`0x7af978`, 0x24-byte entries, 134 entries; zero-initialised and filled by static initialisers at `0x6cf7b0…0x6d25xx`). It then calls the factory with the entry's **type id**.
- Type ids are compile-time constants in those initialisers:

| Id | Action |
|---|---|
| 0x22 | AuQuieto |
| **0x23** | **AuGoto** |
| 0x24 | AuBucear |
| **0x25** | **AuAcuchillar (knife)** |
| 0x26 | AuJeringar |
| **0x28** | **AuDisparar (shoot)** |
| 0x29 | AuEscalar |
| 0x2c | AuUsar |
| 0x2d | AuCoger |
| 0x2e | AuUsarVehiculo |
| 0x2f | AuBeHome |
| 0x30 | AuCogeBarril |
| 0x31 | AuManejaBomba |
| 0x32 | AuManejaBalsa |
| 0x33 | AuManejaSegnuelo |
| **0x34** | **AuManejacepo (bear trap)** |
| 0x35 | AuCamuflarse |
| 0x36 | AuAlicate |
| 0x37 | AuGarfio |
| 0x38 | AuInsignia |
| 0x39 | AuBotiquin |
| 0x3a | AuLanzallamas |
| 0x3b | AuAgacharse |
| 0x3c | AuDisfraz |

- The full list is in `analysis/dumps/action_registry.txt` (git-ignored).
- `ClassBichoAliado::FindAction(typeId)` = `FUN_0055ff90`: a linear search of the unit's action vector by `action+0xc == typeId`.

## B.4 Inventory = knapsack slots (Confirmed)
- Mission data: `SUBINTERFACEALIADO [ .TOKEN COMANDO .CARETO CARA0001.RLE .ITEMS [ [ .TOKEN IT_PISTOLA ] [ .TOKEN IT_CUCHILLO ] [ .TOKEN IT_MANO ] [ .TOKEN IT_SEGNUELO ] … ] ]`.
- Slot fields parsed by `FUN_005dcf70`. Keywords are the developers'; offsets are within the 0x94-byte slot:

| Offset | Keyword | Offset | Keyword |
|---|---|---|---|
| +0x20 | `TOKEN` → item type id via `FUN_005ec7a0` | +0x48 | **`ACCION`** → action type id via `FUN_005c0db0` |
| +0x24 | `IDTOOLTIP` | +0x4c | `CMAPA` |
| +0x2c | `DISPONIBLE` | +0x50 | `PARAM` (string) |
| +0x30 | `VISIBLE` | +0x70 | `IDGRUPO` |
| +0x34 | `ACTIVA` | +0x74 | `BEMPIEZAACTIVA` |
| +0x38 | `MOCHILA` | +0x78/+0x7c/+0x80/+0x84 | `LCURSOR`/`LCURSORNR`/`LCURSORALT`/`LCURSORALTNR` |
| +0x40 | `ILUMINAITEM` | +0x88 | `BRECIBEBOTON2` |
| +0x44 | `MIRASIDISPONIBLE` | +0x8c | `BACEPTACLICKSALIADOS` |

- Mission files normally give only `TOKEN` (+ `DISPONIBLE NO`). *Unknown:* where the per-item defaults for `ACCION`/`LCURSOR*` come from (another data block, not yet located). Validation: search the other `WARGAME.DIR` sections for `LCURSOR`/`ACCION AU` keywords, or read the slot array at runtime.
- **Static item table** `0x771868` (0x28-byte rows):
  - Fields include hot key (byte), short name, token, item type id, icon/mouse/palette file names.
  - Selected rows:

    | Token | Hot key | Type |
    |---|---|---|
    | IT_PISTOLA | `G` | 0x01 |
    | **IT_CUCHILLO** | **`X`** | **0x07** |
    | IT_CEPO | `J` | 0x05 |
    | IT_SEGNUELO | `Q` | 0x25 |
    | IT_ACTSENUELOON/OFF | `I` | |
    | IT_AGACHARSE | — | 0x46 |
    | IT_LEVANTARSE | — | 0x47 |

  - Full dump: `tools/scripts/itemtable.py`.
  - Every manual hot key except C/S (crouch/stand) appears here.

## Unknowns / validation
- The exact writer of `InterfaceCtl+0x380` on MSG_SELECCIONAALIADO. Validation: hardware watchpoint on `+0x380` while pressing 1/2.
- The global addresses of `ClassEngineJuego` and the interface controller (needed for a mod to find them). The candidate is `DAT_007812b8`: code uses `*(DAT_007812b8+0x1428)` as the controller. Validation: read at runtime.
- The slot count field: `+0xd84` is used as the loop bound in `FUN_005def30`. Strongly supported.
