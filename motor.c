/*
 * motor.c
 *
 *  Created on: Dec 1, 2025
 *      Author: knguy138
 */


// Motor controller app
#include <stdbool.h>
#include <math.h>
#include <stdio.h>
#include "motor.h"
#include "display.h"
#include "touchpad.h"
#include "gpio.h"
#include "timer.h"
#include "adc.h"
#include "sysclk.h"
#include "touchpad.h"
// GPIO pins
// Refer to Lab User’s Guide
static const Pin_t AI1 = {GPIOB,10 }; // Pin P??? -> Motor driver
static const Pin_t AI2 = {GPIOB, 11}; // Pin P??? -> Motor driver
static const Pin_t STBY = {GPIOE, 15}; // Pin P??? -> Motor driver
static const Pin_t EncA = {GPIOB, 0}; // Pin P??? <- Rotary encoder A
static const Pin_t EncB = {GPIOB, 1}; // Pin P??? <- Rotary encoder B
// Analog-to-digital converter for potentiometer
// Refer to Lab User’s Guide and MCU datasheet
static const ADCInput_t Pot = {ADC1, 1, {GPIOC, 0}}; // ADC1 Chan1 <- P???
// Timer channels
// Refer to Lab User’s Guide and MCU datasheet
static const TimerIO_t Motor = {TIM1, 1, {GPIOE, 9}, 1}; // Timer? Chan? -> P??? AF?
// Timer period
#define PWM_PSC (100 - 1) // Pre-scaler
#define PWM_ARR (240 - 1) // Auto-reload
#define PWM_RCR ( 50 - 1) // Repetition count
#define MAX_SPEED 350.0
static enum { CW=0, CCW=1 } direction = CCW; // Clockwise or counter-clockwise
static enum { OL=0, CL=1, CLT=2 } loopMode = OL; // Open/closed loop (w/ tuning)
static float rpmScalingFactor;
static float desiredRPM = 0;
static float errorRpm;
static float error = 0;
static float errorRpmSum = 0;
static float errorSum = 0;
// PI controller parameters
// Note: Update defaults for Np and Ni after tuning
// Kp = Np * dp
int Np = 5;
float dp = 0.1;
// Ki = Ni * di
int Ni = 5;
float di = 0.001;
uint32_t pulsesA = 0;
uint32_t pulsesB = 0;
uint32_t timerCount = 0;
uint32_t totalPulses = 0;
uint32_t prevTimerCount = 0;
// Interrupt callback functions
static void CallbackMotor(void);
static void CallbackEncA(void);
static void CallbackEncB(void);

// Initialize app
void MotorDirection(int dir) {

    // Motor driver must be active
    GPIO_Output(STBY, HIGH);   // STBY = 1 → driver ON

    if (dir == CW) {
        // Clockwise: AIN1=1, AIN2=0
        GPIO_Output(AI1, HIGH);
        GPIO_Output(AI2, LOW);
    }
    else {
        // Counter-clockwise: AIN1=0, AIN2=1
        GPIO_Output(AI1, LOW);
        GPIO_Output(AI2, HIGH);
    }
}

// Initialize app
void Init_Motor(void) {

#if (__FPU_PRESENT == 1) && (__FPU_USED == 1)
    SCB->CPACR |= ((3UL << 10*2)|(3UL << 11*2));
#endif

    // Enable ADC for potentiometer
    ADC_Enable(Pot);

    //
    // ---- GPIO CONFIGURATION ----
    //
    GPIO_Enable(AI1);   GPIO_Mode(AI1, OUTPUT);
    GPIO_Enable(AI2);   GPIO_Mode(AI2, OUTPUT);
    GPIO_Enable(STBY);  GPIO_Mode(STBY, OUTPUT);

    GPIO_Enable(EncA);  GPIO_Mode(EncA, INPUT);
    GPIO_Enable(EncB);  GPIO_Mode(EncB, INPUT);

    // Begin in short brake state (AIN1=AIN2=1)
    GPIO_Output(AI1, HIGH);
    GPIO_Output(AI2, HIGH);

    // Keep driver disabled until PWM is running
    GPIO_Output(STBY, LOW);

    //
    // ---- ENCODER INTERRUPT CALLBACKS ----
    //
    GPIO_Callback(EncA, CallbackEncA, RISE);
    GPIO_Callback(EncB, CallbackEncB, RISE);

    //
    // ---- TIMER / PWM CONFIGURATION ----
    //
    TimerEnable(Motor);
    TimerPeriod(Motor, PWM_PSC, PWM_ARR, PWM_RCR);
    TimerMode(Motor, OUTCMP, PWM1);
    TimerCallback(Motor, CallbackMotor, UP);
    TimerStart(Motor, OUTCMP);

    // Fully enable motor driver
    GPIO_Output(STBY, HIGH);

    // Apply current direction
    MotorDirection(direction);

    //
    // ---- RPM SCALING FACTOR ----
    //
    // Pulses per rev from lab:
    //   11 pulses/motor_rev * 34 gear ratio = 374 pulses/output_rev per channel
    // We're counting rising edges on EncA + EncB → double → 748 pulses/rev
    //
    float pulsesPerRev = 748.0f;

    // Timer clock is system clock (48 MHz)
    float timerClock = (float)SYSCLK_FREQ;

    // Timer update interval:
    float period =
        ((PWM_PSC + 1) *
         (PWM_ARR + 1) *
         (PWM_RCR + 1)) / timerClock;

    // RPM scaling:
    // pulses * rpmScalingFactor = RPM
    rpmScalingFactor = 60.0f / (pulsesPerRev * period);
}


void Task_Motor(void)
{
    // Read potentiometer (0–4095) and convert to 0–1.0
    float motorDrivePercentage = (float)ADC_Read(Pot) / 4096.0f;
    if (motorDrivePercentage < 0) motorDrivePercentage = 0;
    if (motorDrivePercentage > 1) motorDrivePercentage = 1;

    desiredRPM = motorDrivePercentage * MAX_SPEED;

    // Update control loop once every timer period
    if ((int32_t)(timerCount - prevTimerCount) > 0)
    {
        float measuredRPM = (float)totalPulses * rpmScalingFactor;

        // -----------------------------
        // OPEN LOOP MODE
        // -----------------------------
        if (loopMode == OL)
        {
            uint16_t ccr = (uint16_t)(motorDrivePercentage * (PWM_ARR + 1));
            TimerOutput(Motor, ccr);

            DisplayPrint(MOTOR, 0, " OL %3d %%", (int)(motorDrivePercentage * 100));
            DisplayPrint(MOTOR, 1, "%cCW %3d RPM",
                         direction == CCW ? 'C' : ' ',
                         (int)measuredRPM);
        }

        // -----------------------------
        // CLOSED LOOP MODES (CL or CLT)
        // -----------------------------
        else
        {
            float Kp = (float)Np * dp;
            float Ki = (float)Ni * di;

            errorRpm = desiredRPM - measuredRPM;
            errorRpmSum += errorRpm;

            // Scale RPM error → timer count range
            error = errorRpm / MAX_SPEED * (PWM_ARR + 1);
            errorSum = errorRpmSum / MAX_SPEED * (PWM_ARR + 1);

            // PI controller output
            float controlF = Kp * error + Ki * errorSum;
            int32_t controlI = (int32_t)roundf(controlF);

            // Clamp to timer range
            if (controlI < 0) controlI = 0;
            if (controlI > (int32_t)(PWM_ARR + 1)) controlI = PWM_ARR + 1;

            TimerOutput(Motor, (uint16_t)controlI);

            // Tuning mode output
            if (loopMode == CLT) {
                DisplayPrint(MOTOR, 0, "CLT Kp=%d Ki=%d", Np, Ni);
                DisplayPrint(MOTOR, 1, "%3d/%3d RPM",
                             (int)measuredRPM, (int)desiredRPM);
            }
            else { // regular closed loop
                DisplayPrint(MOTOR, 0, " CL %3d RPM", (int)measuredRPM);
                DisplayPrint(MOTOR, 1, "%cCW %3d RPM",
                             (int)desiredRPM, (int)controlI);
            }
        }

        // Reset pulse counters for the next interval
        totalPulses = 0;
        prevTimerCount = timerCount;
    }

        // ------------------------------------------------------
        // TOUCHPAD INPUT HANDLING
        // ------------------------------------------------------
        switch (TouchInput(MOTOR))
        {
            // --------------------------------------------------
            // MOTOR DIRECTION CONTROL (pads 1 and 4)
            // --------------------------------------------------
            case N1:   // Clockwise
                direction = CW;
                MotorDirection(direction);
                break;

            case N4:   // Counter-clockwise
                direction = CCW;
                MotorDirection(direction);
                break;

            // --------------------------------------------------
            // MODE SELECTION (pads 7 = OL, 8 = CL, 9 = CLT)
            // --------------------------------------------------
            case N7:
                loopMode = OL;
                errorRpmSum = 0;
                errorSum = 0;
                break;

            case N8:
                loopMode = CL;
                errorRpmSum = 0;
                errorSum = 0;
                break;

            case N9:
                loopMode = CLT;
                errorRpmSum = 0;
                errorSum = 0;
                break;

            // --------------------------------------------------
            // Kp ADJUSTMENT (pads 2 = up, 5 = down)
            // Only allowed in CLT mode
            // --------------------------------------------------
            case N2:   // Kp++
                if (loopMode == CLT && Np < 200)
                    Np++;
                break;

            case N5:   // Kp--
                if (loopMode == CLT && Np > 0)
                    Np--;
                break;

            // --------------------------------------------------
            // Ki ADJUSTMENT (pads 3 = up, 6 = down)
            // Only allowed in CLT mode
            // --------------------------------------------------
            case N3:   // Ki++
                if (loopMode == CLT && Ni < 200)
                    Ni++;
                break;

            case N6:   // Ki--
                if (loopMode == CLT && Ni > 0)
                    Ni--;
                break;

            // --------------------------------------------------
            // CLEAR Kp and Ki (pad 0)
            // --------------------------------------------------
            case N0:
                if (loopMode == CLT) {
                    Np = 0;
                    Ni = 0;
                    errorRpmSum = 0;
                    errorSum = 0;
                }
                break;

            default:
                break;
        }




}



// Timer 1 update
void CallbackMotor (void) {
 timerCount++;
 totalPulses = pulsesA+pulsesB;
 pulsesA = 0;
 pulsesB = 0;
}
// Rotary encoder A rising edge
void CallbackEncA (void) {
 pulsesA++;
}
// Rotary encoder B rising edge
void CallbackEncB (void) {
 pulsesB++;
}
