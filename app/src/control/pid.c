#include "pid.h"

void PID_Init(PIDController *pid) {
    // Clear controller memory
    pid->integrator = 0.0f;
    pid->prev_error = 0.0f;
    pid->differentiator = 0.0f;
    pid->prev_measurement = 0.0f;
    pid->out = 0.0f;
}

float PID_Update(PIDController *pid, float measurement) {
    // 1. Error signal
    float error = pid->setpoint - measurement;

    // 2. Proportional term
    float proportional = pid->Kp * error;

    // 3. Integral term (trapezoidal rule)
    pid->integrator = pid->integrator + 0.5f * pid->Ki * pid->T * (error + pid->prev_error);

    // Anti-windup via dynamic integrator clamping
    float lim_min_int, lim_max_int;
    if (pid->lim_max > proportional) {
        lim_max_int = pid->lim_max - proportional;
    } else {
        lim_max_int = 0.0f;
    }

    if (pid->lim_min < proportional) {
        lim_min_int = pid->lim_min - proportional;
    } else {
        lim_min_int = 0.0f;
    }

    if (pid->integrator > lim_max_int) {
        pid->integrator = lim_max_int;
    } else if (pid->integrator < lim_min_int) {
        pid->integrator = lim_min_int;
    }

    // 4. Derivative term (band-limited, derivative-on-measurement)
    // Note: Minus sign because d(error)/dt = -d(measurement)/dt for constant setpoint
    pid->differentiator = -(2.0f * pid->Kd * (measurement - pid->prev_measurement)
                        + (2.0f * pid->tau - pid->T) * pid->differentiator)
                        / (2.0f * pid->tau + pid->T);

    // 5. Compute output and apply clamping
    pid->out = proportional + pid->integrator + pid->differentiator;

    if (pid->out > pid->lim_max) {
        pid->out = pid->lim_max;
    } else if (pid->out < pid->lim_min) {
        pid->out = pid->lim_min;
    }

    // 6. Store state for next iteration
    pid->prev_error = error;
    pid->prev_measurement = measurement;

    return pid->out;
}