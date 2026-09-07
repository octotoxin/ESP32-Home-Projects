Yes. In fact, **that is the approach I recommend**, and it is much more likely to get us to a hex code that works reliably every time.

We should **not rewrite the capture program all at once**. Your existing `capture_multiple_replay.ino` has already demonstrated something very important: it can reliably capture and replay the actual fan waveform. So we should treat that portion as **proven and frozen**.

Then we build the decoder incrementally on top of it.

### Stage 1 — Freeze the working capture

We keep the existing:

```text
CC1101
→ GDO0
→ GPIO interrupt
→ duration + state capture
```

exactly as it works now.

No decoding yet.

The program should continue being able to replay the captured signal successfully.

That gives us a known-good baseline.

### Stage 2 — Display the captured waveform

After one button press, instead of trying to decode it, we print something like:

```text
Index   State   Duration
0       HIGH    420
1       LOW     810
2       HIGH    420
3       LOW     810
4       HIGH    1750
5       LOW     400
6       HIGH    800
...
```

This is the most important step.

We can actually **see the structure of your fan's transmission** rather than guessing at it.

### Stage 3 — Identify the complete transmission structure

From several captures of the **same button**, we compare them.

For example, we might discover:

```text
Frame:
[Preamble] [Sync] [32-bit payload] [Tail]
```

or perhaps:

```text
[Preamble] [Sync] [32-bit payload] [Checksum]
```

or:

```text
[AGC] [Preamble] [Data] [Repeat]
```

We shouldn't assume the structure until the captured data proves it.

### Stage 4 — Find what is invariant

This is where repeated captures become extremely useful.

Suppose you press "increase speed" 10 times.

We look for portions that remain constant:

```text
Capture 1 → EC900EFF
Capture 2 → EC900EFF
Capture 3 → EC900EFF
...
```

while timing may vary slightly:

```text
395 / 805
402 / 812
398 / 798
```

That would tell us which parts represent actual information and which parts are timing variation.

### Stage 5 — Determine bit encoding

Only after we know the waveform structure do we determine whether:

```text
short mark + long space = 0
long mark + short space = 1
```

or the reverse.

We can determine this empirically from the known command values.

This is much safer than assuming:

```cpp
markDuration > spaceDuration
```

from the beginning.

### Stage 6 — Determine exactly where the 32 bits begin

This directly solves your original preamble problem.

Instead of:

```cpp
first pulse >= 1600 µs = sync
```

we'll identify the actual boundary from the waveform.

The decoder can then say:

```text
ignore pulses 0–N
start payload at N+1
decode exactly 32 bits
```

### Stage 7 — Decode the known commands

We already have four known values:

```text
EC98067F
EC811FEE
EC900EFF
EC9016FE
```

We'll use those as **validation references**, not as a shortcut.

For each button, the decoder should repeatedly produce the same 32-bit value.

For example:

```text
Light:
EC98067F
EC98067F
EC98067F
EC98067F
```

If one capture produces:

```text
EC98067E
```

we know there is still a timing/alignment problem.

### Stage 8 — Add robustness

Once the basic decoder works, we can add controlled tolerance for:

* timing variation
* noise
* slightly different pulse lengths
* repeated frames
* missing/extra trailing pulses

But we do this **after** we understand the waveform.

### Stage 9 — Test against many button presses

The final test should be something like:

```text
Button             Attempts    Correct
------------------------------------------------
Light                 20          20
Power                 20          20
Speed +               20          20
Speed -               20          20
```

Only when the same button consistently produces the same code should we call the decoder reliable.

---

## The important part

I would structure the development so that **every stage still preserves the ability to replay the raw capture**.

That means:

```text
Working capture/replay
        ↓
+ waveform inspection
        ↓
+ boundary detection
        ↓
+ bit extraction
        ↓
+ 32-bit validation
        ↓
+ command identification
```

We never need to throw away the proven part of the program.

And I would **not modify the existing capture logic in Stage 1**. That's our control experiment. Any later failure can then be attributed to the decoding layer rather than the RF capture layer.

The next step should be **Stage 2: modify the working capture/replay program only enough to print the complete duration + HIGH/LOW sequence after a capture, while keeping replay completely intact**. That gives us the actual waveform data we need to determine exactly how your fan signal is structured.
