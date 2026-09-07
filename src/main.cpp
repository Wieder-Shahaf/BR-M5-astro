#include <Arduino.h>
#include <Preferences.h>
#include "M5StickCPlus.h"
#include "Ticker.h"

#include "main_programs.h"
#include "remote_setting_modes.h"
#include "preference_modes.h"

#include "CanonBLERemote.h"
#include "display.h"
#include "led.h"
#include "remote_preferences.h"
#include "timeLapse_management.h"
#include "remote_management.h"

#define LOG_LOCAL_LEVEL ESP_LOG_ERROR
#include <esp_log.h>
#include <esp32-hal-log.h>

const String m_nameRemote = "BR-M5";
CanonBLERemote canonBle(m_nameRemote);

Display M5_display(&M5.Lcd, m_nameRemote);

const String m_prefsNamespace = "BR-M5-remote";
Preferences m_preferences;
RemotePreferences *m_pRemotePrefs;

Ticker m_blinker;

TimeLapse *m_pTimelapse;
Remote *m_pRemote;
Led m_led;
bool m_checkButtonState = true;

// Battery refresh scheduling (main-loop, not timer-task).
unsigned long m_nextBatteryRefresh = 0;
const uint32_t BATTERY_REFRESH_MS = 20000;

// Last values pushed to the display, so we only redraw on change.
int8_t m_lastBatteryPerc = -2; // -2 = nothing pushed yet (-1 means "--%")
bool m_lastCharging = false;

void handleBatteryRefresh();

uint32_t m_sleepCount;
uint32_t m_sleepDuration = 1000 * 60;
bool m_disconnecting = false;

MainPrograms currentMainProgram;

const uint32_t BTN_DEBOUNCE_MS = 100;

// How long to wait for a second click before treating the first as a single
// press. This has to be longer than BTN_DEBOUNCE_MS: previously the single
// press was emitted after only BTN_DEBOUNCE_MS, which also cleared the
// "waiting for a second click" flag, so a double click had to land inside
// 100ms to register at all. A comfortable double click is 150-400ms.
const uint32_t BTN_DOUBLE_CLICK_MS = 400;

enum Pages
{
    MAIN_MODES,
    SETTINGS_MODE,
    SETTINGS_REMOTE,
    SETTINGS_TIMELAPSE,
    WAITING,
    DISCONNECTING,
    RECONNECTING,
} m_currentPage;

PreferenceModes m_currentPrefMode = PreferenceModes::DISPLAY_NEG;
bool m_deviceBeep = true;
bool m_deviceLed = true;

RemoteSettingModes m_currentRemoteSettingPage = RemoteSettingModes::DELAY;

bool m_btnADebounceStart = false;
bool m_btnBDebounceStart = false;

bool m_checkASecondClick = false;
bool m_checkBSecondClick = false;

void blink()
{
    digitalWrite(M5_LED, !digitalRead(M5_LED));
}

void set_current_program_display()
{
    switch (currentMainProgram)
    {
    case MainPrograms::REMOTE:
        M5_display.setRemoteMenuScreen(m_pRemote->getDelay(),
                                       m_pRemote->getShots(),
                                       m_pRemote->getInterval(),
                                       "Ready");
        break;

    case MainPrograms::TIMELAPSE:
        M5_display.setTimelapseMenuScreen(m_pTimelapse->getInterval(),
                                          "Ready for timelapse");
        break;

    case MainPrograms::PREFERENCES:
        m_currentPrefMode = PreferenceModes::DISPLAY_NEG;
        M5_display.setPreferencesScreen(m_currentPrefMode, m_deviceLed, m_deviceBeep);
        break;

    default:
        break;
    }
}

void setRemoteSettingDisplay()
{
    M5_display.setRemoteMenuSettings(m_pRemote->getDelay(),
                                     m_pRemote->getShots(),
                                     m_pRemote->getInterval(),
                                     m_currentRemoteSettingPage);
}

void beep(int duration)
{
    if (m_deviceBeep)
    {
        M5.Beep.setBeep(4000, duration);
        M5.Beep.beep();
    }

    if (m_deviceLed)
    {
        m_led.setDuration(duration);
        m_led.on();
    }
}

void trigger()
{
#ifdef DEMO_MODE
    // Demo builds never talk to the camera.
    log_i("[DEMO] trigger()");
#else
    canonBle.trigger();
#endif
}

// Shooting screen redraw control. We refresh the "time to next shot" on a
// slow cadence, but redraw immediately when the shot count, countdown, or
// state changes. Redrawing every 20ms loop would flicker.
unsigned long m_nextShootingRefresh = 0;
const uint32_t SHOOTING_REFRESH_MS = 1000;

// How long the COMPLETE screen stays up before returning to Ready.
unsigned long m_completeScreenUntil = 0;
const uint32_t COMPLETE_SCREEN_MS = 5000;

int m_lastDrawnShotsTaken = -1;
int m_lastDrawnRemainingDelay = -1;
bool m_lastDrawnShooting = false;

void setRemoteShootingDisplay(String t_status)
{
    M5_display.setRemoteShootingScreen(m_pRemote->getShotsTaken(),
                                       m_pRemote->getShots(),
                                       m_pRemote->getInterval(),
                                       m_pRemote->getTimeToNextTrigger(),
                                       m_pRemote->getRemainingDelay(),
                                       t_status);
}

void remoteFinished()
{
    // Show the final count so the user can confirm the programmed sequence
    // reached its requested total, then fall back to Ready after a moment.
    // getShotsTaken() is read before Remote clears its progress, so this
    // reports what was actually sent rather than assuming the full count.
    int taken = m_pRemote->getShotsTaken();
    int total = m_pRemote->getTotalShots();

    if (taken > 0) // a real sequence finished (not an instant single shot)
    {
        M5_display.setRemoteShootingScreen(taken,
                                           total,
                                           m_pRemote->getInterval(),
                                           0,
                                           0,
                                           "COMPLETE");

        m_completeScreenUntil = millis() + COMPLETE_SCREEN_MS;
    }
    else
    {
        M5_display.setRemoteMenuScreen(m_pRemote->getDelay(),
                                       m_pRemote->getShots(),
                                       m_pRemote->getInterval(),
                                       "Ready");
    }

    m_nextShootingRefresh = 0;
    m_lastDrawnShotsTaken = -1;
    m_lastDrawnRemainingDelay = -1;
    m_lastDrawnShooting = false;
}

void loop()
{
    // Update buttons state
    M5.update();
    m_led.update();

    handleBatteryRefresh();

    bool btnAPressDebounced = false;
    bool btnBPressDebounced = false;

    bool btnADoublePress = false;
    bool btnBDoublePress = false;

    bool btnALongPress = false;
    bool btnBLongPress = false;

    // checkButtonState used to prevent making an action when a button is released after a long press
    if (M5.BtnB.pressedFor(700) && m_checkButtonState)
    {
        m_checkButtonState = false;
        btnBLongPress = true;
    }

    if (M5.BtnA.pressedFor(700) && m_checkButtonState)
    {
        m_checkButtonState = false;
        btnALongPress = true;
    }

    if (M5.BtnA.wasReleased() && m_checkButtonState)
    {
        m_btnADebounceStart = true;

        if (m_checkASecondClick)
        {
            m_checkASecondClick = false;
            btnADoublePress = true;
            m_btnADebounceStart = false;
        }
        else
        {
            m_checkASecondClick = true;
        }
    }

    // btn A: emit the single press only once the double-click window has
    // passed without a second click arriving.
    if (m_btnADebounceStart && m_checkButtonState &&
        millis() - M5.BtnA.lastChange() > BTN_DOUBLE_CLICK_MS)
    {
        btnAPressDebounced = true;
        m_btnADebounceStart = false;
        m_checkASecondClick = false;
        m_sleepCount = millis() + m_sleepDuration;
    }

    if (M5.BtnB.wasReleased() && m_checkButtonState)
    {
        m_btnBDebounceStart = true;

        if (m_checkBSecondClick)
        {
            m_checkBSecondClick = false;
            btnBDoublePress = true;
            m_btnBDebounceStart = false;
        }
        else
        {
            m_checkBSecondClick = true;
        }
    }

    // btn B: same as A, wait out the double-click window first.
    if (m_btnBDebounceStart && m_checkButtonState &&
        millis() - M5.BtnB.lastChange() > BTN_DOUBLE_CLICK_MS)
    {
        btnBPressDebounced = true;
        m_btnBDebounceStart = false;

        m_checkBSecondClick = false;
        m_sleepCount = millis() + m_sleepDuration;
    }

    // Never auto-sleep while a finite Remote sequence is running: the sleep
    // path disconnects the camera, which would silently abort an unattended
    // astro run. The idle timer only counts button inactivity, and shooting
    // does not press buttons, so an active sequence must be exempt here in
    // the same way TIMELAPSE already is.
    bool remoteSequenceActive = (currentMainProgram == MainPrograms::REMOTE) &&
                                m_pRemote->isStarted();

    if (remoteSequenceActive)
    {
        m_sleepCount = millis() + m_sleepDuration;
    }

#ifdef DEMO_MODE
    const bool bleConnected = true; // demo build: pretend the camera is there
#else
    const bool bleConnected = canonBle.isConnected();
#endif

    if (currentMainProgram != MainPrograms::TIMELAPSE &&
        !remoteSequenceActive &&
        bleConnected && (long)(millis() - m_sleepCount) > 0 && !m_disconnecting) // going to sleep mode to release camera and remote
    {
        log_v("Going to sleep, disconnecting camera...");
        m_disconnecting = true;
        m_currentPage = DISCONNECTING; // using current page will lock other interactions
        canonBle.disconnect();
    }

    if (!bleConnected && (m_currentPage != DISCONNECTING &&
                                    m_currentPage != WAITING &&
                                    m_currentPage != RECONNECTING &&
                                    currentMainProgram != MainPrograms::PREFERENCES)) // camera disconnected
    {
        log_v("Camera disconnected");

        // If a sequence was running, abort it rather than continuing to send
        // triggers into a dead link, which would inflate the progress count
        // with photographs that were never taken.
        if (currentMainProgram == MainPrograms::REMOTE && m_pRemote->isStarted())
        {
            log_e("[REMOTE] BLE lost mid-sequence at %d/%d, aborting",
                  m_pRemote->getShotsTaken(), m_pRemote->getTotalShots());

            m_pRemote->startOnOFF(); // toggles a running sequence to stopped
            m_completeScreenUntil = 0;
        }

        m_currentPage = DISCONNECTING; // using current page will lock other interactions
    }

    switch (m_currentPage)
    {
    case DISCONNECTING:
        if (!canonBle.isConnected())
        {
            log_d("Camera sleep or disconnected!, change screen");
            M5.Axp.ScreenBreath(RemotePreferences::DEFAULT_LOW_BRIGHTNESS);
            m_currentPage = WAITING;
            m_disconnecting = false;
            M5_display.setInitScreen(2);
        }
        break;

    case RECONNECTING:
        if (canonBle.isConnected())
        {
            log_v("Camera reconnected!");
            m_currentPage = MAIN_MODES;
            set_current_program_display();

            M5.Axp.ScreenBreath(m_pRemotePrefs->getBrightness());
        }
        break;

    case WAITING:
        if (btnAPressDebounced || btnBPressDebounced)
        {
            log_d("Reconnecting camera... change screen");
            M5_display.setInitScreen(1);

            canonBle.forceCameraConnection(); // to wake up the camera from sleep
            m_currentPage = RECONNECTING;
        }
        break;

    case SETTINGS_MODE:
        if (btnBLongPress || btnAPressDebounced) // go back to previous mode
        {
            m_currentPage = MAIN_MODES;
            set_current_program_display();
            break;
        }

        // // update mode settings
        // if (btnAPressDebounced)
        // {
        //     current_page = MAIN_MODES;
        //     set_current_program_display();
        //     break;
        // }

        if (btnBPressDebounced)
        {
            currentMainProgram++;
            if (currentMainProgram == MainPrograms::REMOTE || currentMainProgram == MainPrograms::TIMELAPSE) // ignore preferences mode
            {
                m_pRemotePrefs->setShootingMode(currentMainProgram);
            }
            M5_display.setSettingsModeScreen(currentMainProgram);
            break;
        }
        break;

    case SETTINGS_REMOTE:
        if (btnALongPress)
        {
            m_currentPage = MAIN_MODES;
            M5_display.setRemoteMenuScreen(m_pRemote->getDelay(),
                                           m_pRemote->getShots(),
                                           m_pRemote->getInterval(),
                                           "Ready");
            break;
        }

        if (btnBLongPress)
        {
            m_currentRemoteSettingPage++;
            setRemoteSettingDisplay();
            break;
        }

        // update remote settings
        if (M5.BtnA.wasReleased() && m_checkButtonState)
        {
            switch (m_currentRemoteSettingPage)
            {
            case RemoteSettingModes::DELAY:
                m_pRemote->decDelay();
                break;

            case RemoteSettingModes::SHOTS:
                m_pRemote->decShots();
                break;

            case RemoteSettingModes::INTERVAL:
                if (m_pRemote->getShots() > 1)
                {
                    m_pRemote->decInterval();
                }
                break;

            default:
                break;
            }

            setRemoteSettingDisplay();
            break;
        }

        if (M5.BtnB.wasReleased() && m_checkButtonState)
        {
            switch (m_currentRemoteSettingPage)
            {
            case RemoteSettingModes::DELAY:
                m_pRemote->incDelay();
                break;

            case RemoteSettingModes::SHOTS:
                m_pRemote->incShots();
                break;

            case RemoteSettingModes::INTERVAL:
                if (m_pRemote->getShots() > 1)
                {
                    m_pRemote->incInterval();
                }
                break;

            default:
                break;
            }

            setRemoteSettingDisplay();
            break;
        }
        break;

    case SETTINGS_TIMELAPSE:
        if (btnALongPress)
        {
            m_currentPage = MAIN_MODES;
            M5_display.setTimelapseMenuScreen(m_pTimelapse->getInterval(), "Ready for timelapse");
            break;
        }

        // update timelapse settings
        if (M5.BtnA.wasReleased() && m_checkButtonState)
        {
            m_pTimelapse->decDelay();
            M5_display.setTimelapseMenuScreen(m_pTimelapse->getInterval(), "Setting interval");
            break;
        }

        if (M5.BtnB.wasReleased() && m_checkButtonState)
        {
            m_pTimelapse->incDelay();
            M5_display.setTimelapseMenuScreen(m_pTimelapse->getInterval(), "Setting interval");
            break;
        }

        break;

    case MAIN_MODES:
        switch (currentMainProgram)
        {
        case MainPrograms::REMOTE:
            if (btnALongPress)
            {
                log_v("focusing...");
                canonBle.focus();
                break;
            }

            if (btnBLongPress)
            {
                m_currentPage = SETTINGS_REMOTE;
                setRemoteSettingDisplay();
                break;
            }

            if (btnADoublePress)
            {
                log_i("Double A");
                m_pRemote->startNow();
                break;
            }

            // Double click btn B, go to mode settings
            if (btnBDoublePress)
            {
                m_currentPage = SETTINGS_MODE;
                M5_display.setSettingsModeScreen(MainPrograms::REMOTE);
                break;
            }

            // update remote shooting
            m_pRemote->update();

            // COMPLETE screen has been shown long enough, return to Ready.
            if (m_completeScreenUntil != 0 &&
                (long)(millis() - m_completeScreenUntil) >= 0)
            {
                m_completeScreenUntil = 0;
                M5_display.setRemoteMenuScreen(m_pRemote->getDelay(),
                                               m_pRemote->getShots(),
                                               m_pRemote->getInterval(),
                                               "Ready");
            }

            // Live progress while a sequence is running. Redraw when
            // something the user can see actually changed, plus a slow tick
            // to keep the "next shot" countdown moving.
            if (m_pRemote->isStarted())
            {
                int shotsTaken = m_pRemote->getShotsTaken();
                int remainingDelay = m_pRemote->getRemainingDelay();
                bool shooting = m_pRemote->isShooting();

                bool changed = (shotsTaken != m_lastDrawnShotsTaken) ||
                               (remainingDelay != m_lastDrawnRemainingDelay) ||
                               (shooting != m_lastDrawnShooting);

                if (changed || (long)(millis() - m_nextShootingRefresh) >= 0)
                {
                    m_lastDrawnShotsTaken = shotsTaken;
                    m_lastDrawnRemainingDelay = remainingDelay;
                    m_lastDrawnShooting = shooting;

                    m_nextShootingRefresh = millis() + SHOOTING_REFRESH_MS;
                    setRemoteShootingDisplay("SHOOTING");
                }
            }

            if (btnAPressDebounced)
            {
                if (m_pRemote->startOnOFF())
                {
                    log_v("Start remote");

                    m_lastDrawnShotsTaken = -1; // force an immediate draw
                    m_lastDrawnRemainingDelay = -1;
                    m_lastDrawnShooting = false;

                    m_nextShootingRefresh = millis() + SHOOTING_REFRESH_MS;
                    setRemoteShootingDisplay("SHOOTING");
                }
                else
                {
                    log_v("Stop remote");

                    m_completeScreenUntil = 0;

                    M5_display.setRemoteMenuScreen(m_pRemote->getDelay(),
                                                   m_pRemote->getShots(),
                                                   m_pRemote->getInterval(),
                                                   "Ready");
                }

                break;
            }
            break;

        case MainPrograms::TIMELAPSE:
            if (btnBLongPress)
            {
                m_currentPage = SETTINGS_TIMELAPSE;
                M5_display.setTimelapseMenuScreen(m_pTimelapse->getInterval(), "Setting interval");
                break;
            }

            if (btnALongPress)
            {
                log_v("focusing...");
                canonBle.focus();
                break;
            }

            if (btnBDoublePress)
            {
                m_currentPage = SETTINGS_MODE;
                M5_display.setSettingsModeScreen(MainPrograms::TIMELAPSE);
                break;
            }

            // update timelapse shooting

            // Update timelapse logic
            m_pTimelapse->update();

            // Stop or start timelapse
            if (btnAPressDebounced)
            {
                if (canonBle.forceCameraConnection())
                {
                    if (m_pTimelapse->recordingOnOFF())
                    {
                        log_v("Start timelapse");
                        M5_display.setTimelapseMenuScreen(m_pTimelapse->getInterval(),
                                                          "Shooting timelapse");
                    }
                    else
                    {
                        log_v("Stop timelapse");
                        M5_display.setTimelapseMenuScreen(m_pTimelapse->getInterval(),
                                                          "Ready for timelapse");
                    }
                }
                break;
            }
            // The break above is inside the btnAPressDebounced block, so
            // without this one TIMELAPSE fell through into PREFERENCES: a B
            // click in Timelapse mode also advanced the hidden preferences
            // marker, and an A press could toggle a preference.
            break;

        case MainPrograms::PREFERENCES:
            // Double click btn B, go to mode settings
            if (btnBDoublePress)
            {
                m_currentPage = SETTINGS_MODE;
                M5_display.setSettingsModeScreen(MainPrograms::PREFERENCES);
                break;
            }

            if (btnBPressDebounced)
            {
                m_currentPrefMode++;
                M5_display.setPreferencesScreen(m_currentPrefMode, m_deviceLed, m_deviceBeep);
            }

            if (btnAPressDebounced)
            {
                switch (m_currentPrefMode)
                {
                case PreferenceModes::DISPLAY_NEG:
                {
                    bool neg = M5_display.toggleDisplay();
                    m_pRemotePrefs->setDisplayNeg(neg);
                }
                break;

                case PreferenceModes::LED:
                    m_deviceLed = !m_deviceLed;
                    m_pRemotePrefs->setDeviceLed(m_deviceLed);
                    break;
                case PreferenceModes::BUZZER:
                    m_deviceBeep = !m_deviceBeep;
                    // Was setDeviceBuzzer(m_deviceLed): the buzzer preference
                    // was saved from the LED value, so the buzzer setting
                    // reverted to the LED's state on the next reboot.
                    m_pRemotePrefs->setDeviceBuzzer(m_deviceBeep);
                    break;
                }

                M5_display.setPreferencesScreen(m_currentPrefMode, m_deviceLed, m_deviceBeep);
            }

            break;
        }

        break;

    default:
        break;
    }

    if (M5.BtnA.wasReleased())
    {
        m_checkButtonState = true;
    }

    if (M5.BtnB.wasReleased())
    {
        m_checkButtonState = true;
    }

    delay(20);
}

// LiPo discharge curve: voltage (V) -> approximate state of charge (%).
// Li-ion cells are not linear, so interpolate between measured points rather
// than assuming a straight line. This is an approximation, not a calibrated
// fuel gauge -- it is intended to be stable and monotonic, not precise.
struct BatteryCurvePoint
{
    float voltage;
    int8_t percent;
};

static constexpr BatteryCurvePoint BATTERY_CURVE[] = {
    {4.20f, 100}, {4.15f, 95}, {4.10f, 90}, {4.05f, 82}, {4.00f, 75},
    {3.95f, 65},  {3.90f, 55}, {3.85f, 45}, {3.80f, 35}, {3.75f, 25},
    {3.70f, 15},  {3.60f, 8},  {3.50f, 3},  {3.30f, 0}};

static constexpr size_t BATTERY_CURVE_SIZE =
    sizeof(BATTERY_CURVE) / sizeof(BATTERY_CURVE[0]);

// Exponential moving average of the raw voltage, so the displayed percentage
// does not jump around with ADC noise or momentary load from the BLE radio.
float m_batteryVoltageAvg = 0.0f;
const float BATTERY_EMA_ALPHA = 0.3f;

int8_t percentForVoltage(float t_voltage)
{
    if (t_voltage >= BATTERY_CURVE[0].voltage)
    {
        return 100;
    }

    for (size_t i = 1; i < BATTERY_CURVE_SIZE; i++)
    {
        if (t_voltage >= BATTERY_CURVE[i].voltage)
        {
            // Linear interpolation between the two surrounding curve points
            const BatteryCurvePoint &upper = BATTERY_CURVE[i - 1];
            const BatteryCurvePoint &lower = BATTERY_CURVE[i];

            float span = upper.voltage - lower.voltage;
            float ratio = (t_voltage - lower.voltage) / span;

            float percent = lower.percent + ratio * (upper.percent - lower.percent);

            return (int8_t)round(percent);
        }
    }

    return 0;
}

int8_t getBatteryLevel(void)
{
    float voltage = M5.Axp.GetBatVoltage();

    // A wildly out-of-range reading means the ADC gave us nonsense; report
    // unavailable (-1) so the display shows "--%" instead of a bogus number.
    if (voltage < 2.0f || voltage > 5.0f)
    {
        log_w("[BATTERY] implausible voltage=%.2fV, reporting unavailable", voltage);
        return -1;
    }

    if (m_batteryVoltageAvg <= 0.0f) // first sample, seed the average
    {
        m_batteryVoltageAvg = voltage;
    }
    else
    {
        m_batteryVoltageAvg = (BATTERY_EMA_ALPHA * voltage) +
                              ((1.0f - BATTERY_EMA_ALPHA) * m_batteryVoltageAvg);
    }

    int8_t percent = percentForVoltage(m_batteryVoltageAvg);

    // Clamp defensively; the curve should already guarantee this range.
    if (percent > 100)
    {
        percent = 100;
    }
    else if (percent < 0)
    {
        percent = 0;
    }

    return percent;
}

// Charging detection.
//
// M5.Axp.GetBatState() cannot be used: the installed M5StickC-Plus library
// implements it as "Read8bit(0x01) | 0x20" -- a bitwise OR, not AND -- which
// is always non-zero, so it unconditionally returns true.
//
// AXP192 registers used here:
//   0x00 bit 2 (0x04) : VBUS present and usable (USB plugged in)
//   0x01 bit 6 (0x40) : battery charging (clears when the battery is full)
//
// Both are required so that "USB connected but battery already full" reports
// not-charging, and so a single bit's polarity cannot make the icon stick on.
bool isCharging(void)
{
    uint8_t powerStatus = M5.Axp.Read8bit(0x00);
    uint8_t chargeStatus = M5.Axp.Read8bit(0x01);

    bool vbusPresent = (powerStatus & 0x04) != 0;
    bool charging = (chargeStatus & 0x40) != 0;

    return vbusPresent && charging;
}

// Battery sampling runs from normal loop context on a millis() schedule.
// It deliberately does NOT run from a Ticker: a Ticker callback executes in a
// timer task and would draw to the same sprite buffer as the main loop.
void handleBatteryRefresh()
{
    if ((long)(millis() - m_nextBatteryRefresh) < 0)
    {
        return;
    }
    m_nextBatteryRefresh = millis() + BATTERY_REFRESH_MS;

    int8_t percent = getBatteryLevel();
    bool charging = isCharging();

    log_i("[BATTERY] voltage=%.2fV estimated=%d%% charging=%s",
          m_batteryVoltageAvg, percent, charging ? "true" : "false");

    // Only redraw when something actually changed, to avoid flicker.
    if (percent == m_lastBatteryPerc && charging == m_lastCharging)
    {
        return;
    }

    m_lastBatteryPerc = percent;
    m_lastCharging = charging;

    M5_display.setBatteryInfos(percent, charging);

    switch (m_currentPage)
    {
    case MAIN_MODES:
        // Don't clobber the live shooting screen; its own refresh will
        // pick up the new battery reading on the next tick.
        if (currentMainProgram == MainPrograms::REMOTE &&
            (m_pRemote->isShooting() || m_pRemote->isStarted()))
        {
            break;
        }
        set_current_program_display();
        break;

    case SETTINGS_MODE:
    case SETTINGS_REMOTE:
    case SETTINGS_TIMELAPSE:
        setRemoteSettingDisplay();
        break;

    default:
        break;
    }
}

void setup()
{
    esp_log_level_set("*", ESP_LOG_INFO);

    M5.begin(true, true, true);

    m_preferences.begin(m_prefsNamespace.c_str(), false);

    m_pRemotePrefs = new RemotePreferences(&m_preferences);

    m_deviceLed = m_pRemotePrefs->getDeviceLed();
    m_deviceBeep = m_pRemotePrefs->getDeviceBuzzer();

    m_pRemote = new Remote(m_pRemotePrefs, &beep, &trigger, &remoteFinished);
    m_pTimelapse = new TimeLapse(m_pRemotePrefs, &trigger);

    currentMainProgram = m_pRemotePrefs->getShootingMode();
    m_currentPage = MAIN_MODES;

    int do_pair = M5.BtnA.isPressed() ? 0 : 1;

    log_v("do pair %d", do_pair);

    M5.Axp.ScreenBreath(m_pRemotePrefs->getBrightness());
    delay(100);
    M5_display.setInitScreen(do_pair);

    // M5.Beep.setVolume(1);

#ifdef DEMO_MODE
    // UI demo build: skip BLE entirely so the interface can be reviewed
    // without a camera present. Never enabled in a normal build.
    log_w("[DEMO] BLE skipped, running UI demo mode");

    M5_display.setAddress("DEMO:UI:PREVIEW");
    set_current_program_display();

    m_nextBatteryRefresh = millis();
    handleBatteryRefresh();

    m_sleepCount = millis() + m_sleepDuration;
    return;
#endif

    canonBle.init();

    delay(500);

    // Pairing
    if (do_pair == 0)
    {
        m_blinker.attach_ms(200, blink);
        // pair() function should be called only when you want to pair with the new camera.
        // After paired, the pair() function should not be called.
        do
        {
            log_v("Pairing...");
        } while (!canonBle.pair(10));

        m_blinker.detach();
        digitalWrite(M5_LED, HIGH);
    }

    delay(500);
    log_v("Setup Done");

    do
    {
        log_v("Waiting for camera...");
    } while (!canonBle.forceCameraConnection());

    M5_display.setAddress(canonBle.getPairedAddressString());
    // M5_display.set_main_menu_screen(m_pTimelapse.get_interval(), "Ready for single shot");
    set_current_program_display();

    // Take an initial battery reading so the header does not sit at "--%"
    // until the first scheduled refresh. Battery refresh is handled by
    // handleBatteryRefresh() from the main loop, not by a Ticker.
    m_nextBatteryRefresh = millis();
    handleBatteryRefresh();

    m_sleepCount = millis() + m_sleepDuration;
}