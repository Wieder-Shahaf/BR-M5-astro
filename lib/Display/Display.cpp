#include "Display.h"

/* --------------------------------- Constructor -----------------------------------*/

Display::Display(M5Display *t_pLcd, String t_nameRemote) : m_displayBuffer(t_pLcd),
                                                           m_name(t_nameRemote)
{
    m_displayBuffer.createSprite(M5.Lcd.width(), M5.Lcd.height());
    m_displayBuffer.setTextColor((m_negative ? TFT_WHITE : TFT_BLACK));
    m_displayBuffer.setCursor(0, 0);
}

/* --------------------------------- Public methods ---------------------------------*/

void Display::setInitScreen(int t_state)
{
    log_i("state %d", t_state);
    m_lastRotation = 1;
    M5.Lcd.setRotation(1);

    m_displayBuffer.deleteSprite();
    m_displayBuffer.createSprite(M5.Lcd.width(), M5.Lcd.height());

    m_displayBuffer.fillRect(0, 0, M5.Lcd.width(), M5.Lcd.height(),
                             (m_negative ? TFT_BLACK : TFT_WHITE));

    setTextAttributes(m_fontName, 2, 0);
    m_displayBuffer.drawString(m_name, 120 - (m_displayBuffer.textWidth(m_name) / 2.0),
                               20 + m_fontName->glyph->height);

    // buffer.setTextSize(1);
    // buffer.setFreeFont(m_fontText);
    // buffer.drawString("Pairing in progress", 120 - (buffer.textWidth("Pairing in progress") / 2.0), 95);
    if (t_state == 0) // pairing
    {
        setTextAttributes(m_fontText, 1, 0);
        m_displayBuffer.drawString("Pairing in progress",
                                   120 - (m_displayBuffer.textWidth("Pairing in progress") / 2.0),
                                   95);
    }

    if (t_state == 1) // waiting camera
    {
        setTextAttributes(m_fontText, 1, 0);
        m_displayBuffer.drawString("Waiting for camera",
                                   120 - (m_displayBuffer.textWidth("Waiting for camera") / 2.0),
                                   95);
    }

    if (t_state == 2) // sleep mode
    {
        setTextAttributes(m_fontText, 1, 0);
        m_displayBuffer.drawString("Press a button...",
                                   120 - (m_displayBuffer.textWidth("Press a button...") / 2.0),
                                   95);
    }

    // m_displayBuffer.setTextSize(2);
    // m_displayBuffer.setCursor(10, 70);
    // m_displayBuffer.printf("Waiting for connection");
    m_displayBuffer.pushSprite(0, 0);
}

void Display::setSettingsModeScreen(MainPrograms t_mode)
{
    if (m_lastRotation != 1) // have to rotate the display
    {
        M5.Lcd.setRotation(1);

        m_displayBuffer.deleteSprite();
        m_displayBuffer.createSprite(M5.Lcd.width(), M5.Lcd.height());

        m_lastRotation = 1;
        log_v("Rotated display");
    }

    const int32_t w = M5.Lcd.width();
    const int32_t h = M5.Lcd.height();

    m_displayBuffer.fillRect(0, 0, w, h, (m_negative ? TFT_BLACK : TFT_WHITE));

    drawWideHeader("Mode");

    static const char *const items[] = {"Remote", "Timelapse", "Preferences"};
    drawWideList(items, 3, static_cast<int>(toUint8(t_mode)));

    m_displayBuffer.pushSprite(0, 0);
}

void Display::setTimelapseMenuScreen(int t_delay, String t_status)
{
    log_i("status: %s", t_status.c_str());

    if (m_lastRotation != 1)
    {
        M5.Lcd.setRotation(1);

        m_displayBuffer.deleteSprite();
        m_displayBuffer.createSprite(M5.Lcd.width(), M5.Lcd.height());

        m_lastRotation = 1;
        log_v("Rotated display");
    }

    m_displayBuffer.fillRect(0, 0, M5.Lcd.width(), M5.Lcd.height(),
                             (m_negative ? TFT_BLACK : TFT_WHITE));

    drawHeader(false);
    drawFooter(false, t_status);

    // 12pt label (29px) then an 18pt value (42px). The value used to be 24pt
    // at y=60, which spans to y=116 and ran into the footer rule at y=107.
    setTextAttributes(m_fontTextSmall, 1, 1); // top centre
    m_displayBuffer.drawString("Interval (secs)", M5.Lcd.width() / 2, 32);

    setTextAttributes(m_fontTitles18, 1, 1);
    m_displayBuffer.drawFloat(static_cast<float>(t_delay) / 1000.0, 1,
                              M5.Lcd.width() / 2, 54);

    // Timelapse has no other visible way out, so spell it out.
    setTextAttributes(m_fontTextSmall, 1, 1);
    m_displayBuffer.drawString("B x2 = mode", M5.Lcd.width() / 2, 88);

    m_displayBuffer.pushSprite(0, 0);
}

void Display::setRemoteMenuScreen(int t_delay, int t_shots, unsigned long t_interval, String t_status)
{
    log_i("remote screen");

    if (m_lastRotation != 1)
    {
        M5.Lcd.setRotation(1);

        m_displayBuffer.deleteSprite();
        m_displayBuffer.createSprite(M5.Lcd.width(), M5.Lcd.height());

        m_lastRotation = 1;
        log_v("Rotated display");
    }

    const int32_t w = M5.Lcd.width();
    const int32_t h = M5.Lcd.height();

    m_displayBuffer.fillRect(0, 0, w, h, (m_negative ? TFT_BLACK : TFT_WHITE));

    drawWideHeader(t_status);

    // Three settings side by side. Portrait stacked these vertically, which
    // does not fit in 135px of height.
    drawWideField("Delay", String(t_delay), w / 6);
    drawWideField("Shots", String(t_shots), w / 2);

    String intervalText = (t_shots == 1)
                              ? String("-")
                              : String(t_interval / 1000.0, 1);
    drawWideField("Interval", intervalText, (w * 5) / 6);

    m_displayBuffer.pushSprite(0, 0);
}

void Display::setRemoteShootingScreen(int t_shotsTaken,
                                      int t_totalShots,
                                      unsigned long t_interval,
                                      unsigned long t_timeToNext,
                                      int t_remainingDelay,
                                      String t_status)
{
    // Landscape (240x135). Vertical positions are derived from the real
    // FreeSerif line heights (yAdvance): 9pt = 22px, 12pt = 29px,
    // 18pt = 42px, 24pt = 56px. Earlier values were guessed from browser
    // metrics and were far too tight, so the counter overlapped the bar and
    // the bottom row ran off the panel.
    if (m_lastRotation != 1)
    {
        M5.Lcd.setRotation(1);

        m_displayBuffer.deleteSprite();
        m_displayBuffer.createSprite(M5.Lcd.width(), M5.Lcd.height());

        m_lastRotation = 1;
        log_v("Rotated display");
    }

    const int32_t w = M5.Lcd.width();
    const int32_t h = M5.Lcd.height();

    m_displayBuffer.fillRect(0, 0, w, h, (m_negative ? TFT_BLACK : TFT_WHITE));

    const uint32_t fg = (m_negative ? TFT_WHITE : TFT_BLACK);

    drawWideHeader(t_status);

    if (t_remainingDelay > 0) // still counting down before the first shot
    {
        // "Starting in" (12pt, 29px) / number (18pt, 42px) / "N shots" (9pt)
        setTextAttributes(m_fontText, 1, 1); // top centre
        m_displayBuffer.drawString("Starting in", w / 2, 30);

        setTextAttributes(m_fontTitles18, 1, 1);
        m_displayBuffer.drawNumber(t_remainingDelay, w / 2, 62);

        setTextAttributes(m_fontTextSmall, 1, 1);
        m_displayBuffer.drawString(String(t_totalShots) + " shots", w / 2, 107);

        m_displayBuffer.pushSprite(0, 0);
        return;
    }

    // Counter (18pt, 42px tall) sitting clear of the bar below it
    setTextAttributes(m_fontTitles18, 1, 1); // top centre
    m_displayBuffer.drawString(String(t_shotsTaken) + " / " + String(t_totalShots),
                               w / 2, 26);

    // Progress bar
    const int32_t barX = 12;
    const int32_t barY = 72;
    const int32_t barW = w - 24;
    const int32_t barH = 9;

    m_displayBuffer.drawRect(barX, barY, barW, barH, fg);

    if (t_totalShots > 0 && t_shotsTaken > 0)
    {
        int32_t filled = (int32_t)((float)barW * t_shotsTaken / t_totalShots);
        if (filled > barW)
        {
            filled = barW;
        }
        m_displayBuffer.fillRect(barX, barY, filled, barH, fg);
    }

    // Bottom row: label above value, three columns. 9pt lines are 22px, so
    // the label sits at 88 and the value at 108, leaving a 5px margin.
    int remaining = t_totalShots - t_shotsTaken;
    if (remaining < 0)
    {
        remaining = 0;
    }

    const int32_t labelY = 86;
    const int32_t valueY = 109;

    setTextAttributes(m_fontTextSmall, 1, 0); // top left
    m_displayBuffer.drawString("Interval", 10, labelY);
    m_displayBuffer.drawString(String(t_interval / 1000.0, 1) + "s", 10, valueY);

    m_displayBuffer.setTextDatum(1); // top centre
    m_displayBuffer.drawString("Next", w / 2, labelY);
    m_displayBuffer.drawString(String(t_timeToNext / 1000.0, 1) + "s", w / 2, valueY);

    m_displayBuffer.setTextDatum(2); // top right
    m_displayBuffer.drawString("Left", w - 10, labelY);
    m_displayBuffer.drawString(String(remaining), w - 10, valueY);

    m_displayBuffer.pushSprite(0, 0);
}

void Display::setRemoteMenuSettings(int t_delay, int t_shots, unsigned long t_interval, RemoteSettingModes t_settingMode)
{
    log_i("setting: %d", t_settingMode);

    if (m_lastRotation != 1)
    {
        M5.Lcd.setRotation(1);

        m_displayBuffer.deleteSprite();
        m_displayBuffer.createSprite(M5.Lcd.width(), M5.Lcd.height());

        m_lastRotation = 1;
        log_v("Rotated display");
    }

    const int32_t w = M5.Lcd.width();
    const int32_t h = M5.Lcd.height();

    m_displayBuffer.fillRect(0, 0, w, h, (m_negative ? TFT_BLACK : TFT_WHITE));

    drawWideHeader("Settings");

    // All three values stay visible so you can see the whole configuration
    // while editing one of them; the active field is underlined.
    String intervalText = (t_shots == 1)
                              ? String("-")
                              : String(t_interval / 1000.0, 1);

    drawWideField("Delay", String(t_delay), w / 6);
    drawWideField("Shots", String(t_shots), w / 2);
    drawWideField("Interval", intervalText, (w * 5) / 6);

    int32_t markerX = w / 2;
    switch (t_settingMode)
    {
    case RemoteSettingModes::DELAY:
        markerX = w / 6;
        break;

    case RemoteSettingModes::SHOTS:
        markerX = w / 2;
        break;

    case RemoteSettingModes::INTERVAL:
        markerX = (w * 5) / 6;
        break;
    }

    const uint32_t fg = (m_negative ? TFT_WHITE : TFT_BLACK);
    m_displayBuffer.fillRect(markerX - 28, 99, 56, 2, fg);

    // Up/down hints, so it is obvious which button does what. 9pt is 22px
    // tall, so y=106 ends at 128 and clears the bottom of the panel.
    setTextAttributes(m_fontTextSmall, 1, 1);
    m_displayBuffer.drawString("- A            B +", w / 2, 106);

    m_displayBuffer.pushSprite(0, 0);
}

void Display::setPreferencesScreen(PreferenceModes t_mode, bool t_led, bool t_buzzer)
{
    log_i("preferences screen");

    if (m_lastRotation != 1)
    {
        M5.Lcd.setRotation(1);

        m_displayBuffer.deleteSprite();
        m_displayBuffer.createSprite(M5.Lcd.width(), M5.Lcd.height());

        m_lastRotation = 1;
        log_v("Rotated display");
    }

    const int32_t w = M5.Lcd.width();
    const int32_t h = M5.Lcd.height();

    m_displayBuffer.fillRect(0, 0, w, h, (m_negative ? TFT_BLACK : TFT_WHITE));

    drawWideHeader("Preferences");

    static const char *const items[] = {"Display", "LED", "Buzzer"};
    drawWideList(items, 3, static_cast<int>(toUint8(t_mode)));

    // Checkboxes on the right, aligned with the rows drawn by drawWideList()
    const uint32_t fg = (m_negative ? TFT_WHITE : TFT_BLACK);
    // Must match drawWideList()'s firstY/stepY or the boxes drift off the rows.
    const int32_t boxX = w - 34;
    const int32_t firstY = 30;
    const int32_t stepY = 32;

    const bool states[] = {m_negative, t_led, t_buzzer};

    for (int i = 0; i < 3; i++)
    {
        int32_t y = firstY + (i * stepY);

        m_displayBuffer.drawRect(boxX, y + 6, 14, 14, fg);

        if (states[i])
        {
            m_displayBuffer.fillRect(boxX + 3, y + 9, 8, 8, fg);
        }
    }

    m_displayBuffer.pushSprite(0, 0);
}

bool Display::toggleDisplay()
{
    m_negative = !m_negative;
    return !m_negative;
}

void Display::setAddress(String t_extAddress)
{
    m_address = t_extAddress;
    m_address.toUpperCase();
}

void Display::setBatteryInfos(int8_t t_batteryPerc, bool t_charging)
{
    m_batteryPerc = t_batteryPerc;
    m_charging = t_charging;
}

/* --------------------------------- Private methods ---------------------------------*/

void Display::drawHeader(bool t_vertical)
{

    if (t_vertical)
    {
        m_displayBuffer.drawLine(0, 28, M5.Lcd.width(), 28,
                                 (m_negative ? TFT_WHITE : TFT_BLACK)); // top line

        drawBatteryText();

        drawBatteryIcon();
    }
    else
    {
        m_displayBuffer.drawLine(0, 28, M5.Lcd.width(), 28, (m_negative ? TFT_WHITE : TFT_BLACK));

        setTextAttributes(m_fontText, 1, 0);
        m_displayBuffer.drawString(m_address, 120 - (m_displayBuffer.textWidth(m_address) / 2.0), 5);
    }
}

void Display::drawFooter(bool t_vertical, String t_status)
{
    if (t_vertical)
    {
        m_displayBuffer.drawLine(0, M5.Lcd.height() - 28, M5.Lcd.width(), M5.Lcd.height() - 28,
                                 (m_negative ? TFT_WHITE : TFT_BLACK)); // bottom line

        setTextAttributes(m_fontText, 1, 1);
        m_displayBuffer.drawString(t_status, M5.Lcd.width() / 2, M5.Lcd.height() - 23);
    }
    else
    {
        m_displayBuffer.drawLine(0, 107, M5.Lcd.width(), 107, (m_negative ? TFT_WHITE : TFT_BLACK));

        setTextAttributes(m_fontText, 1, 0);
        m_displayBuffer.drawString(t_status, 120 - (m_displayBuffer.textWidth(t_status) / 2.0), 112);
    }
}

void Display::drawWideHeader(String t_status)
{
    const int32_t w = M5.Lcd.width();
    const uint32_t fg = (m_negative ? TFT_WHITE : TFT_BLACK);

    m_displayBuffer.drawLine(0, 22, w, 22, fg);

    setTextAttributes(m_fontTextSmall, 1, 0);
    m_displayBuffer.drawString(t_status, 6, 3);

    drawBatteryText();
    drawBatteryIcon();
}

void Display::drawWideField(String t_label, String t_value, int32_t t_centreX)
{
    // 9pt label (22px) above an 18pt value (42px): 32 + 22 = 54 for the label
    // row, value from 54 to 96. Leaves room below for the Settings underline
    // and button hints without overlapping.
    setTextAttributes(m_fontTextSmall, 1, 1); // top centre

    m_displayBuffer.drawString(t_label, t_centreX, 32);

    setTextAttributes(m_fontTitles18, 1, 1);
    m_displayBuffer.drawString(t_value, t_centreX, 54);
}

void Display::drawWideList(const char *const t_items[], int t_count, int t_selected)
{
    const int32_t w = M5.Lcd.width();
    const uint32_t fg = (m_negative ? TFT_WHITE : TFT_BLACK);

    // Rows down the left, marker in the gutter. 135px of height fits three
    // comfortably at this spacing.
    // 12pt rows are 29px tall, so a 30px step overlapped. 32px step from
    // y=30 gives rows at 30/62/94, the last ending at 123.
    const int32_t firstY = 30;
    const int32_t stepY = 32;

    setTextAttributes(m_fontText, 1, 0);

    for (int i = 0; i < t_count; i++)
    {
        int32_t y = firstY + (i * stepY);

        m_displayBuffer.drawString(t_items[i], 22, y);

        if (i == t_selected)
        {
            m_displayBuffer.fillTriangle(8, y + 1,
                                         16, y + 8,
                                         8, y + 15,
                                         fg);
        }
    }
}

void Display::drawDelay(int t_delay)
{
    setTextAttributes(m_fontText, 1, 0);

    m_displayBuffer.drawString("Delay", 5, 35);

    setTextAttributes(m_fontTitles18, 1, 1);

    m_displayBuffer.drawNumber(t_delay, M5.Lcd.width() / 2, 60);
}

void Display::drawShots(int t_shots)
{
    setTextAttributes(m_fontText, 1, 0);

    m_displayBuffer.drawString("Shots", 5, 98);

    setTextAttributes(m_fontTitles18, 1, 1);

    m_displayBuffer.drawNumber(t_shots, M5.Lcd.width() / 2, 123);
}

void Display::drawInterval(int t_shots, unsigned long t_interval)
{
    setTextAttributes(m_fontText, 1, 0);

    m_displayBuffer.drawString("Interval", 5, 155);

    setTextAttributes(m_fontTitles18, 1, 1);

    if (t_shots == 1)
    {
        m_displayBuffer.drawString("-", M5.Lcd.width() / 2, 180);
    }
    else
    {
        m_displayBuffer.drawFloat(static_cast<float>(t_interval) / 1000.0, 1,
                                  M5.Lcd.width() / 2, 180);
    }
}

void Display::setTextAttributes(const GFXfont *t_pfont, uint8_t t_size, uint8_t t_datum)
{
    m_displayBuffer.setFreeFont(t_pfont);
    m_displayBuffer.setTextColor((m_negative ? TFT_WHITE : TFT_BLACK));
    m_displayBuffer.setTextSize(t_size);
    m_displayBuffer.setTextDatum(t_datum);
}

void Display::drawBatteryText()
{
    String batt_value = "--%";
    if (m_batteryPerc != -1)
    {
        batt_value = String(m_batteryPerc) + "%";
    }

    m_displayBuffer.setFreeFont(m_fontTextSmall);
    m_displayBuffer.setTextColor((m_negative ? TFT_WHITE : TFT_BLACK));
    m_displayBuffer.setTextSize(1);
    m_displayBuffer.setTextDatum(2); // start from top right

    m_displayBuffer.drawString(batt_value, M5.Lcd.width() - 5, 7);
}

void Display::drawBatteryIcon()
{
    if (m_charging)
    {
        // Positioned relative to the right edge, just left of the percentage,
        // so the bolt lands correctly in both portrait (135px) and landscape
        // (240px). A previous absolute x = 74 put it mid-screen in landscape.
        int32_t x = M5.Lcd.width() - 46;
        int32_t y = 4;

        const uint32_t fg = (m_negative ? TFT_WHITE : TFT_BLACK);

        m_displayBuffer.fillTriangle(
            x + 5, y + 0,
            x + 0, y + 8,
            x + 4, y + 8,
            fg);

        m_displayBuffer.fillTriangle(
            x + 4, y + 6,
            x + 8, y + 6,
            x + 3, y + 15,
            fg);
    }
}
