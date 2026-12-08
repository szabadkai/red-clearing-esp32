# Red's Clearing (ESP32-S3)

A 60 Hz circular action-survival arcade game starring Little Red Riding Hood for the **LILYGO T-Encoder-Pro** (ESP32-S3R8, 1.2" 390×390 round AMOLED).

Rotate the physical dial to orbit Grandmother's sanctuary clearing, swing Red's basket to knock back wolves, crows, wisps, boars, mushrooms, witches, and the Alpha Wolf Boss, reflect incoming orbs, and unleash **Lantern Nova** when charged.

## Hardware
- **Board**: LILYGO T-Encoder-Pro (ESP32-S3R8, 16 MB Flash, 8 MB OPI PSRAM)
- **Display**: 1.2" 390×390 round QSPI AMOLED (auto-detects **CO5300** + CST816D or **SH8601** + CHSC5816)
- **Pipeline**: `195×195` double-buffered internal-SRAM pixel-art canvas, 2× nearest-neighbor ping-pong DMA upscaled on Core 0 at 80 MHz QSPI (**locked 60.0 FPS**)
- **Audio**: Onboard piezo buzzer (GPIO 17)

## Controls
- **Rotate Knob**: Orbit Little Red Riding Hood 360° around Grandmother's clearing
- **Press Knob / Tap Screen**: Basket slash (deflects enemy orbs & hits nearby foes)
- **Hold Knob**: Trigger **Lantern Nova** shockwave when meter is full

## Build & Flash (`arduino-cli`)
Clone into a folder matching the `.ino` sketch name:
```bash
git clone https://github.com/szabadkai/red-clearing-esp32.git red_clearing_esp32
```

Compile and upload (requires `esp32:esp32` Arduino core):
```bash
FQBN="esp32:esp32:esp32s3:USBMode=hwcdc,CDCOnBoot=cdc,CPUFreq=240,FlashMode=qio,FlashSize=16M,PartitionScheme=app3M_fat9M_16MB,PSRAM=opi,UploadSpeed=921600"
arduino-cli compile --fqbn "$FQBN" red_clearing_esp32
arduino-cli upload -p /dev/cu.usbmodem* --fqbn "$FQBN" red_clearing_esp32
```
