# STM32 TAS5805M I2S Audio Player

This project is a robust embedded audio playback system built around an STM32 microcontroller. It reads WAV audio files from an SD card using SPI and FatFs, then streams the audio data through I2S to a **TAS5805M Class-D digital amplifier**.

The project is intended as a practical reference for developers working with STM32-based audio systems and Texas Instruments digital audio amplifiers. It provides a complete example of TAS5805M control, I2S audio streaming, DMA-based buffering, WAV file playback, and basic audio signal generation.

## Features

### Direct TAS5805M Control via I2C

The TAS5805M is configured directly from the STM32 through I2C. The project provides functions for:

* TAS5805M initialization and DSP configuration
* Hardware reset and power-down control
* Digital volume control from 0 to 100
* Mono and stereo output configuration
* Amplifier status and fault monitoring

### Continuous DMA-Based Audio Streaming

Audio data is transferred to the TAS5805M through I2S using DMA. A ping-pong buffering mechanism is implemented using the DMA half-transfer and transfer-complete callbacks.

When one half of the buffer has been transmitted, the corresponding callback signals the main application to refill that portion while the DMA continues transmitting the other half.

This approach significantly reduces processor overhead and helps maintain continuous, glitch-free audio playback.

### On-the-Fly Audio Format Conversion

The player is designed to read **8-bit unsigned PCM mono audio** from the WAV file and convert it to the 16-bit signed stereo format required by the I2S interface.

The conversion process is:

1. Convert the unsigned 8-bit sample to a signed value by subtracting 128.
2. Shift the result left by 8 bits to expand it to 16-bit resolution.
3. Copy the resulting sample to both the left and right channels.

The conversion is performed during playback, without requiring an additional conversion buffer.

### Diagnostic Functions

The project includes diagnostic functions for debugging the TAS5805M and audio interface. Register values, amplifier status, and fault conditions can be reported through the selected debug interface, such as UART or ITM.

These functions are useful during hardware bring-up and troubleshooting.

### Built-In Sine Wave Generator

A simple internal sine-wave generator is included for testing the I2S interface and TAS5805M without an SD card.

The default test signal is a **440 Hz sine wave**, corresponding to the musical note A4.

This allows the complete I2C, I2S, DMA, and amplifier signal path to be verified independently of the SD-card subsystem.

## Audio Format Requirements

To minimize SD-card SPI bandwidth and RAM usage, the player expects WAV files with the following format:

| Parameter   | Required Format |
| ----------- | --------------- |
| Sample Rate | 48,000 Hz       |
| Bit Depth   | 8-bit           |
| Encoding    | Unsigned PCM    |
| Channels    | Mono            |

The WAV file should therefore contain **48 kHz, 8-bit unsigned PCM, mono audio**.

For example, the audio file can be converted using **Audacity** or another audio-processing application. The resulting file should be named:

```text
music.wav
```

and placed in the **root directory of the SD card**.

The current implementation assumes a standard 44-byte WAV header and skips the first 44 bytes before audio data is processed.

After reaching the end of the file, playback automatically returns to the beginning, allowing the file to play continuously in a loop.

> **Important:** The current implementation assumes a standard WAV header. WAV files containing extended or non-standard chunks may require a proper RIFF/WAV parser rather than simply skipping 44 bytes.

## Software Architecture

The audio pipeline is based on an event-driven DMA architecture.

### 1. Initial Buffer Filling

When playback starts, the WAV file is opened and the initial audio data is loaded into `i2s_buffer`.

Once the buffer has been filled, I2S DMA transmission is started.

### 2. DMA Half-Transfer Event

When the DMA controller finishes transmitting the first half of the buffer, the `HAL_I2S_TxHalfCpltCallback()` callback is executed.

The application sets:

```c
buffer_half_empty = 1;
```

This indicates that the first half of the buffer is now available to be refilled.

### 3. DMA Transfer-Complete Event

After the second half of the buffer has been transmitted, `HAL_I2S_TxCpltCallback()` is executed.

The application sets:

```c
buffer_half_empty = 2;
```

This indicates that the second half of the buffer can now be refilled.

### 4. Buffer Refilling

The main application continuously executes `Update_Audio()`.

When `buffer_half_empty` indicates that one half of the buffer is available, the next portion of the WAV file is read from the SD card and written into that section of the I2S buffer.

As a result, DMA transmission and SD-card data loading operate concurrently:

```text
SD Card
   │
   │ SPI / FatFs
   ▼
WAV File
   │
   ▼
8-bit Mono PCM
   │
   │ Format Conversion
   ▼
16-bit Stereo Samples
   │
   ▼
I2S DMA Buffer
   │
   ├── Half 1 ──► I2S ──► TAS5805M
   │
   └── Half 2 ──► I2S ──► TAS5805M
```

This architecture allows the processor to refill one section of the buffer while the DMA peripheral continuously transmits the other section.

## 8-bit Mono to 16-bit Stereo Conversion

The input WAV samples are unsigned 8-bit values ranging from 0 to 255.

The conversion to signed 16-bit audio can be expressed as:

[
x_{signed} = x_{unsigned} - 128
]

The resulting value is then scaled to 16-bit resolution:

[
x_{16bit} = (x_{unsigned} - 128) \ll 8
]

Because the source file contains only one channel, the converted sample is duplicated:

[
L = x_{16bit}
]

[
R = x_{16bit}
]

Therefore, a single mono input sample becomes one left-channel sample and one right-channel sample.

A representative implementation is:

```c
static int16_t Convert_8bit_To_16bit(uint8_t sample)
{
    return ((int16_t)sample - 128) << 8;
}
```

The resulting sample can then be written to both stereo channels.

## Testing Without an SD Card

The SD-card subsystem can be bypassed completely by using the built-in sine-wave generator.

During initialization, disable the file-system and WAV playback functions and start the sine-wave generator instead:

```c
/* SD card initialization */
// f_mount(&fs, "", 1);

TAS5805M_Init(&hi2c1, true, 85, true);
TAS5805M_HardwareReset(PDN_TAS_GPIO_Port, PDN_TAS_Pin);
HAL_Delay(20);

/* WAV playback */
// Start_WAV("music.wav");

/* Sine-wave test */
Start_Sine();
```

Then, inside the main loop:

```c
while (1)
{
    /* WAV playback */
    // Update_Audio();

    /* Sine-wave playback */
    Update_Sine();
}
```

This mode is particularly useful during initial hardware testing because it eliminates the SD card, FatFs, and WAV parsing from the test path.

If the 440 Hz tone is reproduced correctly, the I2C configuration, I2S interface, DMA operation, and TAS5805M audio path can be considered operational.

## Project Structure

A typical implementation can be organized as follows:

```text
STM32_TAS5805M_Player/
│
├── Core/
│   ├── Inc/
│   │   ├── main.h
│   │   └── tas5805m.h
│   │
│   └── Src/
│       ├── main.c
│       └── tas5805m.c
│
├── FATFS/
│   └── ...
│
├── Drivers/
│   └── ...
│
└── README.md
```

The exact structure may vary depending on the STM32CubeIDE/CubeMX project configuration.

## Summary

This project provides a complete STM32-based audio playback framework for the **TAS5805M** digital amplifier. It combines I2C-based amplifier configuration, I2S audio transmission, DMA-driven ping-pong buffering, SD-card WAV playback, real-time format conversion, and an internal sine-wave test source.

The architecture is designed to provide a simple and reusable foundation for embedded audio applications while keeping RAM usage and processor overhead relatively low.
