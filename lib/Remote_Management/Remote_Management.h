#ifndef REMOTE_MANAGEMENT_H_
#define REMOTE_MANAGEMENT_H_

#include <Arduino.h>

#include "remote_preferences.h"

class Remote
{
public:
    Remote(RemotePreferences *t_pPreferences,
           void (*t_pFuncBeep)(int), void (*t_pFuncTrigger)(), void (*t_pFuncFinished)());

    void update();

    void incDelay();
    void decDelay();

    void incShots();
    void decShots();

    void incInterval();
    void decInterval();

    bool startOnOFF();
    void startNow();

    bool isStarted();

    int getDelay();
    int getShots();
    int getInterval();

    // Progress reporting for the shooting screen.
    // These report sequence progress only; the configured shot count
    // (getShots()) is a separate concept and is never modified by a sequence.
    int getShotsTaken();      // shutter commands sent so far
    int getRemainingShots();  // shutter commands still to send
    int getTotalShots();      // configured total for this sequence
    int getRemainingDelay();
    unsigned long getTimeToNextTrigger();
    bool isShooting();

private:
    static constexpr unsigned int MIN_DELAY = 0;  // s
    static constexpr unsigned int MIN_SHOTS = 1;
    static constexpr unsigned long MIN_INTERVAL = 600;  // ms

    static constexpr unsigned int DELAY_INCREMENT = 1;  // s
    static constexpr unsigned long INTERVAL_INCREMENT = 100;  // ms

    static constexpr int MAX_SHOTS = 9999;
    static constexpr unsigned long MAX_INTERVAL = 3600000;  // 1 hour, ms
    static constexpr unsigned int MAX_DELAY = 3600;         // 1 hour, s

    // Click acceleration, shared by shots, interval and delay. An isolated
    // click always changes the value by one base increment, so exact values
    // stay reachable; a rapid cadence multiplies the step, and pausing
    // resets it.
    static constexpr unsigned long ACCEL_WINDOW_MS = 400;
    static constexpr int ACCEL_AFTER_CLICKS = 4;

    // Which field the current click streak belongs to. Switching fields
    // restarts the streak, so speed built up on one value does not carry
    // over to the next.
    enum class AccelField : uint8_t
    {
        NONE = 0,
        SHOTS,
        INTERVAL,
        DELAY
    };

    unsigned long m_lastAccelChange = 0;
    int m_accelClickStreak = 0;
    AccelField m_accelField = AccelField::NONE;

    // Returns how many base increments this click should apply.
    int nextStepMultiplier(AccelField t_field);

    RemotePreferences *m_pPreferences;
    bool m_startedCountdown;
    bool m_startedShots;

    int m_remainingDelay = -1;
    int m_remainingShots = -1;
    bool m_firstShotPending = false;

    int m_delay;  // ms
    int m_shots;
    unsigned long m_interval;  // ms

    void (*m_pFuncBeep)(int);
    void (*m_pFuncTrigger)();
    void (*m_pFuncFinished)();

    unsigned long m_125 = 0;
    unsigned long m_500 = 0;
    unsigned long m_1000 = 0;
    unsigned long m_timeNextTrigger = 0;

    void launch();
    void stop();

    void startTrigger();
};

#endif  // REMOTE_MANAGEMENT_H_
