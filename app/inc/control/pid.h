#pragma once

typedef struct {
    // Controller gains
    float Kp;
    float Ki;
    float Kd;

    // Derivative low-pass filter time constant (seconds)
    float tau;

    // Output limits
    float lim_min;
    float lim_max;

    // Sample time (seconds)
    float T;

    // Controller memory (internal state)
    float integrator;
    float prev_error;
    float differentiator;
    float prev_measurement;
    float setpoint;

    // Controller output
    float out;
} PIDController;

void PID_Init(PIDController *pid);
float PID_Update(PIDController *pid, float measurement);