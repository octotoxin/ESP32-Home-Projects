# Issues Faced

## RF Reverse Engineering
- Unknown proprietary 433.92 MHz OOK/ASK protocol.
- Initial uncertainty about frame boundaries and synchronization timing.
- Required comparison of multiple remotes and commands to determine the 65-bit structure.
- Determined 400/800 µs pulse-width encoding.
- Separated the frame into a 32-bit remote identifier, 32-bit command field, and trailing bit.

## Protocol Validation
- Initial assumption that the trailing bit was universally equal to Field B parity.
- Fans 4 and 5 consistently produced parity mismatches despite valid RF timing.
- Determined that different remotes use different trailing-bit conventions.
- Changed validation to use exact known trailing-bit values per command.

## RF Transmission
- Initial transmitter did not reproduce the fan commands correctly.
- Investigation showed that the final unmatched waveform interval was not being reproduced.
- Updated transmission to reproduce the complete captured waveform.
- Successfully validated all 20 commands across 5 physical fans.

## C++ Compilation
- `KnownRemote does not name a type` compilation error.
- Caused by missing forward declaration.
- Resolved by adding `struct KnownRemote;`.

## VS Code
- IntelliSense reported missing `Arduino.h`, `SPI.h`, and CC1101 headers.
- Arduino IDE could still compile successfully.
- Determined this was an IntelliSense configuration issue rather than a source-code failure.

## Matter Integration
- Matter was not available as a separate Library Manager installation.
- Used the Matter support included with Arduino-ESP32.
- Initial Matter commissioning attempt expired.
- Subsequent commissioning succeeded.
- Transient Wi-Fi connection errors occurred during commissioning.
- Final Matter state confirmed:
  - Wi-Fi connected
  - Matter device connected
  - Device commissioned
  - Google Home commands received successfully