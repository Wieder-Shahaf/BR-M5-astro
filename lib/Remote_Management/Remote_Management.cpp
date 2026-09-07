#include "Remote_Management.h"

/* --------------------------------- Constructor -----------------------------------*/

Remote::Remote(RemotePreferences *t_pPreferences,
               void (*t_pFuncBeep)(int), void (*t_pFuncTrigger)(), void (*t_pFuncFinished)())
    : m_pPreferences(t_pPreferences),
      m_pFuncBeep(t_pFuncBeep),
      m_pFuncTrigger(t_pFuncTrigger),
      m_pFuncFinished(t_pFuncFinished),
      m_startedCountdown(false),
      m_startedShots(false),
      m_delay(t_pPreferences->getDelay()),
      m_shots(t_pPreferences->getShots()),
      m_interval(t_pPreferences->getInterval())
{
}

/* --------------------------------- Public methods ---------------------------------*/

void Remote::update()
{
    if (m_startedCountdown)
    {
        if (m_delay == 0) // bypass countdown
        {
            startTrigger();
        }
        else // apply countdown
        {
            if (m_remainingDelay < 2)
            {
                if ((long)(millis() - m_125) >= 0) // every 125ms
                {
                    m_125 = millis() + 125;

                    log_v("QUICK BEEP");
                    m_pFuncBeep(50);
                }
            }
            else
            {
                if ((long)(millis() - m_500) >= 0) // every 500ms
                {
                    m_500 = millis() + 500;

                    log_v("BEEP");
                    m_pFuncBeep(200);
                }
            }

            if ((long)(millis() - m_1000) >= 0) // every second
            {
                m_1000 = millis() + 1000;

                m_remainingDelay--;

                log_d("Remaining seconds: %d", m_remainingDelay);

                // Start on the tick that reaches zero. Previously an extra
                // tick was needed to notice the counter had hit zero, so a
                // 5s delay actually took 6s before the first shot.
                if (m_remainingDelay <= 0)
                {
                    log_i("Start Shots logic");

                    startTrigger();
                }
            }
        }
    }

    if (m_startedShots)
    {
        // Guard against an inconsistent state (e.g. m_startedShots set without
        // a valid remaining count). Finish rather than spin forever.
        if (m_remainingShots <= 0)
        {
            log_w("[REMOTE] Shooting flag set with no remaining shots, finishing");

            m_startedShots = false;
            m_remainingShots = -1;

            m_pFuncFinished();
            return;
        }

        // The first shot fires immediately; later shots wait for the interval.
        // Signed comparison avoids the millis() rollover bug of "millis() > x".
        if (m_firstShotPending || (long)(millis() - m_timeNextTrigger) >= 0)
        {
            m_firstShotPending = false;

            m_remainingShots--;

            log_i("[REMOTE] Trigger %d/%d", m_shots - m_remainingShots, m_shots);
            m_pFuncTrigger();

            if (m_remainingShots == 0) // last requested shot taken, finish now
            {
                log_i("[REMOTE] Sequence complete");

                m_startedShots = false;

                m_pFuncFinished();
            }
            else
            {
                m_timeNextTrigger = millis() + m_interval;
            }
        }
    }
}

void Remote::incDelay()
{
    int step = DELAY_INCREMENT * nextStepMultiplier(AccelField::DELAY);

    if (m_delay + step > static_cast<int>(MAX_DELAY))
    {
        m_delay = MAX_DELAY;
    }
    else
    {
        m_delay += step;
    }
    m_pPreferences->setDelay(m_delay);
}

void Remote::decDelay()
{
    int step = DELAY_INCREMENT * nextStepMultiplier(AccelField::DELAY);

    if (m_delay - step < static_cast<int>(MIN_DELAY))
    {
        m_delay = MIN_DELAY;
    }
    else
    {
        m_delay -= step;
    }
    m_pPreferences->setDelay(m_delay);
}

void Remote::incShots()
{
    int step = nextStepMultiplier(AccelField::SHOTS);

    if (m_shots + step > MAX_SHOTS)
    {
        m_shots = MAX_SHOTS;
    }
    else
    {
        m_shots += step;
    }
    m_pPreferences->setShots(m_shots);
}

void Remote::decShots()
{
    int step = nextStepMultiplier(AccelField::SHOTS);

    if (m_shots - step < static_cast<int>(MIN_SHOTS))
    {
        m_shots = MIN_SHOTS;
    }
    else
    {
        m_shots -= step;
    }
    m_pPreferences->setShots(m_shots);
}

void Remote::incInterval()
{
    unsigned long step =
        INTERVAL_INCREMENT * (unsigned long)nextStepMultiplier(AccelField::INTERVAL);

    if (m_interval + step > MAX_INTERVAL)
    {
        m_interval = MAX_INTERVAL;
    }
    else
    {
        m_interval += step;
    }
    m_pPreferences->setInterval(m_interval);
}

void Remote::decInterval()
{
    unsigned long step =
        INTERVAL_INCREMENT * (unsigned long)nextStepMultiplier(AccelField::INTERVAL);

    // m_interval is unsigned: compare before subtracting so a large step
    // cannot wrap around to a huge value.
    if (m_interval < MIN_INTERVAL + step)
    {
        m_interval = MIN_INTERVAL;
    }
    else
    {
        m_interval -= step;
    }
    m_pPreferences->setInterval(m_interval);
}

bool Remote::startOnOFF()
{
    if (m_startedCountdown || m_startedShots)
    {
        stop();
        return false;
    }
    else
    {
        launch();
        return true;
    }
}

void Remote::startNow()
{
    // Immediate single shot. Previously this set m_startedShots = true without
    // initialising m_remainingShots, which either fired a second unwanted
    // trigger or left the object stuck in a shooting state.
    if (m_startedCountdown || m_startedShots)
    {
        log_w("[REMOTE] Ignoring instant shot, sequence already running");
        return;
    }

    log_i("[REMOTE] Instant single shot");

    m_pFuncTrigger();

    m_startedCountdown = false;
    m_startedShots = false;
    m_remainingDelay = -1;
    m_remainingShots = -1;

    m_pFuncFinished();
}

bool Remote::isStarted()
{
    // A finite sequence is active during the countdown OR while shooting.
    // This previously returned only the countdown state, so callers could not
    // tell that a sequence was still running.
    return m_startedCountdown || m_startedShots;
}

int Remote::getDelay()
{
    return m_delay;
}

int Remote::getShots()
{
    return m_shots;
}

int Remote::getInterval()
{
    return m_interval;
}

int Remote::getShotsTaken()
{
    if (m_remainingShots < 0) // not running
    {
        return 0;
    }

    return m_shots - m_remainingShots;
}

int Remote::getRemainingShots()
{
    if (m_remainingShots < 0) // not running
    {
        return 0;
    }

    return m_remainingShots;
}

int Remote::getTotalShots()
{
    return m_shots;
}

int Remote::getRemainingDelay()
{
    return m_remainingDelay;
}

unsigned long Remote::getTimeToNextTrigger()
{
    if (!m_startedShots || m_firstShotPending)
    {
        return 0;
    }

    // Signed difference is rollover-safe.
    long remaining = (long)(m_timeNextTrigger - millis());

    return remaining > 0 ? (unsigned long)remaining : 0;
}

bool Remote::isShooting()
{
    return m_startedShots;
}

/* --------------------------------- Private methods ---------------------------------*/

void Remote::launch()
{
    log_i("[REMOTE] Starting sequence: delay=%ds shots=%d interval=%lums",
          m_delay, m_shots, m_interval);

    m_remainingDelay = m_delay;
    m_remainingShots = m_shots;

    m_startedCountdown = true;
    m_startedShots = false;
    m_firstShotPending = true;

    // Seed the countdown timers. Without this, the first tick fires
    // immediately on the next update() and consumes one count before the
    // countdown really begins, making a 5s delay take 6s.
    unsigned long now = millis();
    m_1000 = now + 1000;
    m_500 = now;
    m_125 = now;
}

void Remote::stop()
{
    // Manual early stop. Only sequence progress is cleared; the user's
    // configured m_shots value is left untouched.
    log_i("[REMOTE] Sequence stopped by user after %d/%d",
          getShotsTaken(), m_shots);

    m_startedCountdown = false;
    m_startedShots = false;
    m_firstShotPending = false;

    m_remainingDelay = -1;
    m_remainingShots = -1;
}

void Remote::startTrigger()
{
    m_startedCountdown = false;

    log_i("START SHOTS");
    m_startedShots = true;
}

// Returns how many base increments a click should apply.
//
// An isolated click (or the first few of a burst) applies exactly one, so
// exact values stay selectable. Clicking rapidly builds a streak and grows
// the multiplier, making large targets reachable in a handful of presses.
// Pausing longer than ACCEL_WINDOW_MS, or moving to a different field,
// resets to single steps.
int Remote::nextStepMultiplier(AccelField t_field)
{
    unsigned long now = millis();

    bool sameField = (t_field == m_accelField);
    bool inWindow = (m_lastAccelChange != 0) &&
                    ((long)(now - m_lastAccelChange) < (long)ACCEL_WINDOW_MS);

    if (sameField && inWindow)
    {
        if (m_accelClickStreak < 1000) // avoid unbounded growth
        {
            m_accelClickStreak++;
        }
    }
    else
    {
        m_accelClickStreak = 0; // paused, or switched field
    }

    m_accelField = t_field;
    m_lastAccelChange = now;

    if (m_accelClickStreak < ACCEL_AFTER_CLICKS)
    {
        return 1;
    }
    if (m_accelClickStreak < ACCEL_AFTER_CLICKS + 6)
    {
        return 5;
    }
    if (m_accelClickStreak < ACCEL_AFTER_CLICKS + 16)
    {
        return 25;
    }
    return 50;
}
