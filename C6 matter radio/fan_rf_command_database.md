# Fan RF Command Database

## FAN 1

**Field A:** `0xAA85BDD9`  
**Parity convention:** **Normal parity** — trailing bit = calculated Field B parity

| Command | Field B | Trailing Bit |
|---|---|---:|
| Light | `0xEC98067F` | `1` |
| Fan On | `0xEC811FEE` | `0` |
| Speed + | `0xEC900EFF` | `0` |
| Speed - | `0xEC9016FE` | `1` |

**Explanation:** For Fan 1, the captured trailing bit matches the calculated parity of Field B for all four commands.

---

## FAN 2

**Field A:** `0xCA1C8992`  
**Parity convention:** **Normal parity** — trailing bit = calculated Field B parity

| Command | Field B | Trailing Bit |
|---|---|---:|
| Light | `0xB418067F` | `1` |
| Fan On | `0xB4011FEE` | `0` |
| Speed + | `0xB4100EFF` | `0` |
| Speed - | `0xB41016FE` | `1` |

**Explanation:** For Fan 2, the captured trailing bit matches the calculated parity of Field B for all four commands.

---

## FAN 3

**Field A:** `0xB76E9B07`  
**Parity convention:** **Normal parity** — trailing bit = calculated Field B parity

| Command | Field B | Trailing Bit |
|---|---|---:|
| Light | `0xFE98067F` | `1` |
| Fan On | `0xFE811FEE` | `0` |
| Speed + | `0xFE900EFF` | `0` |
| Speed - | `0xFE9016FE` | `1` |

**Explanation:** For Fan 3, the captured trailing bit matches the calculated parity of Field B for all four commands.

---

## FAN 4

**Field A:** `0x9683865C`  
**Parity convention:** **Inverted parity** — trailing bit = NOT(calculated Field B parity)

| Command | Field B | Trailing Bit |
|---|---|---:|
| Light | `0xF398067F` | `1` |
| Fan On | `0xF3811FEE` | `0` |
| Speed + | `0xF3900EFF` | `0` |
| Speed - | `0xF39016FE` | `1` |

**Explanation:** For Fan 4, the captured trailing bit is the inverse of the calculated Field B parity for all four commands. This was observed consistently across all four captured commands.

---

## FAN 5

**Field A:** `0xD7883803`  
**Parity convention:** **Inverted parity** — trailing bit = NOT(calculated Field B parity)

| Command | Field B | Trailing Bit |
|---|---|---:|
| Light | `0x1498067F` | `1` |
| Fan On | `0x14811FEE` | `0` |
| Speed + | `0x14900EFF` | `0` |
| Speed - | `0x149016FE` | `1` |

**Explanation:** For Fan 5, the captured trailing bit is the inverse of the calculated Field B parity for all four commands. This was observed consistently across all four captured commands.

---

## Protocol Notes

- **Field A:** 32-bit fan/remote-specific identifier.
- **Field B:** 32-bit command data.
- **Trailing bit:** One additional bit captured after Field B.
- The frame contains **65 logical bit pairs plus the trailing bit**, represented by **131 captured pulse intervals**.
- Fans 1–3 use the observed **normal parity** convention.
- Fans 4–5 use the observed **inverted parity** convention.
- The exact purpose of the trailing bit is **not yet proven** to be parity; the parity relationship is an observed correlation from the captured signals.
- For RF transmission, the safest approach is to use the **exact observed trailing bit for each command**, rather than calculate it dynamically.