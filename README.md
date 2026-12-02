# Pico 2 W Unit CAM Programmer

Development project for a Raspberry Pi Pico 2 W USB CDC-to-UART bridge intended to program the ESP32 in the M5Stack Unit CAM.

> **Development status:** initial prototype source. It is not yet validated on hardware and the generated UF2 must not be treated as a proven programmer until the electrical and esptool tests pass.

## Wiring (GPIO names)

| Pico 2 W | Unit CAM download pads |
|---|---|
| GP0 / UART0 TX | G3 / ESP32 U0RXD |
| GP1 / UART0 RX | G1 / ESP32 U0TXD |
| GP2 | EN control |
| GP3 | G0 / GPIO0 control |
| GND | GND |
| 5V / VBUS | Leave unconnected |

Power the Unit CAM from a separate regulated 5 V supply and connect grounds. Do not connect the Pico's VBUS/5 V to Unit CAM 5 V in this arrangement.

## Electrical caution

GP2 and GP3 are directly wired to EN and G0 in the current proposed setup. Firmware must only pull these lines LOW or release them to high impedance; it must never actively drive them HIGH. Confirm the exact Unit CAM board revision and download-pad pinout before powering the assembly.

Direct GPIO wiring with open-drain emulation is a prototype arrangement. It is not automatically equivalent to the usual transistor-based ESP32 auto-reset circuit. Validate the EN/G0 waveforms and USB CDC DTR/RTS behavior with the target host tool before connecting the ESP32.

## Build

GitHub Actions builds the UF2 for `pico2_w` using Raspberry Pi Pico SDK 2.2.0.

1. Open the **Actions** tab.
2. Select **Build Pico 2 W UF2**.
3. Run the workflow, or push a commit to `main`.
4. Download the `unitcam-programmer-pico2w-uf2` artifact from the successful run.

For a local build, install CMake, Ninja, ARM GNU toolchain and Pico SDK 2.2.0, then:

```sh
export PICO_SDK_PATH=/path/to/pico-sdk
cmake -S . -B build -G Ninja -DPICO_BOARD=pico2_w
cmake --build build
```

Output: `build/unitcam_programmer.uf2`.

## Prototype limitations

- USB CDC line coding / host-selected baud rate is not yet implemented.
- DTR/RTS-to-EN/G0 mapping is preliminary and not yet validated with esptool or PlatformIO.
- The direct EN/G0 wiring has not been electrically validated.
- No physical Unit CAM programming test has been performed.
