<p align="center">
  <img src="docs/assets/banner.svg" alt="STM32 Embedded Systems banner" width="100%"/>
</p>

# STM32 Embedded Systems

**Bare-metal firmware product** for an STM32L5 (ARM Cortex-M) lab platform — five real-time applications sharing one cooperative scheduler, modular drivers, and interrupt-driven I/O.

[![Language](https://img.shields.io/badge/language-C%20%2F%20ARM%20Assembly-3DDC84?style=for-the-badge)](./)
[![MCU](https://img.shields.io/badge/MCU-STM32L5%20Cortex--M-0B1220?style=for-the-badge)](./)
[![Style](https://img.shields.io/badge/style-Bare--metal%20%7C%20ISR%20%7C%20FSM-162235?style=for-the-badge)](./)
[![License](https://img.shields.io/badge/license-Educational-6E7C90?style=for-the-badge)](./)

---

## Overview

This repository is a full embedded **product stack**, not a pile of peripheral demos.

A single `main()` loop runs five application FSMs on a SysTick cadence:

| App | What it does | Key peripherals |
|-----|--------------|-----------------|
| **Alarm** | Arm / disarm / trigger security alarm | GPIO, motion sensor, RGB LEDs |
| **Linear Pong** | Two-player LED pong on an I/O expander | GPIOX LEDs, buttons, LCD |
| **Calculator** | Touch UI + ARM assembly math routines | Touchpad, LCD, `maths.s` |
| **Enviro** | Temperature / humidity from BME680 | SPI sensor driver |
| **Motor** | Open/closed-loop DC motor with PI control | PWM, ADC pot, quadrature encoder |

Design goals:

- Interrupt-first I/O (callbacks on edges / timer events)
- Non-blocking FSMs (no busy-wait app logic)
- Clear layering: **Apps → Services → Drivers → Hardware**

---

## Demo

<p align="center">
  <img src="docs/assets/demo.svg" alt="Cooperative scheduler demo animation" width="100%"/>
</p>

> **Hardware capture tip:** Drop a short phone GIF of the LCD + motor spinning into `docs/assets/demo.gif` and link it here — that single asset moves recruiter perception the most.

---

## Architecture

<p align="center">
  <img src="docs/assets/stm32-architecture.png" alt="Layered STM32 architecture" width="100%"/>
</p>

<p align="center">
  <img src="docs/assets/architecture.svg" alt="Architecture boxes" width="100%"/>
</p>

```mermaid
flowchart TB
  subgraph Apps["Application Layer"]
    A[Alarm FSM]
    G[Linear Pong]
    C[Calculator]
    E[Enviro Monitor]
    M[Motor + PI]
  end

  subgraph Services["Service / Scheduler"]
    ST[SysTick 1ms]
    D[Display Multiplexer]
    T[Touchpad Scanner]
    I2C[I2C Service]
    SPI[SPI Service]
  end

  subgraph Drivers["Device Drivers"]
    GPIO[GPIO + EXTI]
    TIM[Timer / PWM]
    ADC[ADC]
    I2CD[I2C]
    SPID[SPI]
  end

  subgraph HW["Hardware"]
    MCU[STM32L5]
    BME[BME680]
    MOT[Motor + Encoder]
    LCD[2x16 LCD]
  end

  Apps --> Services --> Drivers --> HW
```

### Runtime loop (`main.c`)

```c
Init_Alarm(); Init_Game(); Init_Calc(); Init_Enviro(); Init_Motor();
StartSysTick();
while (1) {
  Task_Alarm(); Task_Game(); Task_Calc(); Task_Enviro(); Task_Motor();
  UpdateIOExpanders(); UpdateDisplay(); ScanTouchpad();
  ServiceI2CRequests(); WaitForSysTick(); ServiceSPIRequests();
}
```

---

## Folder Structure

```text
stm32-embedded-systems/
├── main.c              # Boot + cooperative scheduler
├── alarm.*             # Security alarm FSM
├── game.*              # Linear Pong
├── calc.*              # Touch calculator
├── maths.s             # ARM assembly math (inc/dec/GCD/sort/…)
├── enviro.*            # BME680 environmental monitor
├── motor.*             # PWM motor + PI closed loop
├── display.* / touchpad.*
├── gpio.* / i2c.* / spi.* / adc.* / timer.*
├── systick.* / sysclk.* / syscalls.c / sysmem.c
└── docs/assets/        # Banner, architecture, demo visuals
```

---

## Screenshots / Visuals

| Asset | Purpose |
|-------|---------|
| `docs/assets/banner.svg` | Product header |
| `docs/assets/architecture.svg` | Layer diagram |
| `docs/assets/stm32-architecture.png` | Visual system map |
| `docs/assets/demo.svg` | Animated scheduler walkthrough |

---

## How to Run / Installation

### Requirements

- STM32L5 Nucleo / course board (project targets `stm32l5xx.h`)
- STM32CubeIDE (or equivalent GCC ARM toolchain + OpenOCD/ST-Link)
- On-board peripherals: LCD (I2C), touchpad, BME680 (SPI), motor driver, encoder, potentiometer

### Build & flash

1. Clone the repo  
   `git clone https://github.com/KhaNguyen-Q/stm32-embedded-systems.git`
2. Create / open an STM32CubeIDE project pointing at these sources (or import into your course `.ioc` project).
3. Ensure CMSIS / STM32L5 HAL or register headers resolve (`stm32l5xx.h`).
4. Build **Debug**, flash via ST-Link.
5. Open a serial terminal if you want `printf` debug output (UART retarget via `syscalls.c`).

### App quick-start on hardware

| App | How to use |
|-----|------------|
| Alarm | Long-press to arm; motion triggers; short-press to clear |
| Pong | Start selects speed; P1/P2 buttons bounce the LED “ball” |
| Calc | Select op `0–9`, enter operands on touchpad, view result on LCD |
| Enviro | Auto-samples BME680; LCD shows compensated T/H |
| Motor | Touch UI selects CW/CCW + open/closed loop; pot sets setpoint |

---

## Key Technical Highlights

- **Bare-metal C** with selective **ARM assembly** for calculator kernels
- **EXTI callbacks** for buttons, motion, and encoder edges
- **PWM + PI control** with encoder-derived RPM feedback (`motor.c`)
- **SPI transaction queue** for BME680 page select / calibration / forced measurement
- **I2C display + IO expander** abstraction with buffered page model
- **Debounced** human inputs across alarm / touch / pong

---

## Lessons Learned

1. **FSMs beat blocking delays** — once five apps share one CPU, any `HAL_Delay` style wait kills responsiveness.
2. **Drivers must be serviceable** — I2C/SPI work is polled in the main loop so ISRs stay short.
3. **Calibration is half the sensor** — BME680 needed page switching + multi-register compensation before readings looked real.
4. **Closed-loop tuning is empirical** — PI gains (`Np/dp`, `Ni/di`) only made sense after encoder pulse math and PWM scaling were correct.
5. **Shared LCD needs ownership** — a page multiplexer prevents apps from fighting over the 2×16 display.

---

## Future Improvements

- [ ] Add `docs/assets/demo.gif` filmed on hardware (alarm arm → pong rally → motor spin)
- [ ] Unit-test pure math / FSM transitions on host with mocked GPIO
- [ ] Extract a tiny `board.h` pin map for easier porting
- [ ] Add Doxygen module pages + sequence diagrams per app
- [ ] Optional FreeRTOS port comparing cooperative vs preemptive scheduling

---

## Tech Stack

`C` · `ARM Assembly` · `STM32L5` · `GPIO/EXTI` · `SysTick` · `TIM/PWM` · `ADC` · `I2C` · `SPI` · `STM32CubeIDE`

---

<p align="center"><b>Built by <a href="https://github.com/KhaNguyen-Q">Kha Nguyen</a> · Computer Engineering · University of Ottawa</b></p>
