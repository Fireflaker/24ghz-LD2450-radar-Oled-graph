/**
 * 🔭 HLK-LD2450 PRECISION RADAR v4.7 ✨
 * Fixed Y-Axis Inversion + Moved Speed Text to Top
 */

#include <Arduino.h>
#include <Wire.h>
#include <SPI.h>
#include <U8g2lib.h>
#include <Adafruit_NeoPixel.h>
#include <WiFi.h>

#define NEOPIX_PIN 48
Adafruit_NeoPixel pixels(1, NEOPIX_PIN, NEO_GRB + NEO_KHZ800);

U8G2_SSD1306_128X64_NONAME_F_HW_I2C u8g2_mini(U8G2_R0, U8X8_PIN_NONE);
U8G2_SSD1306_128X64_NONAME_F_4W_HW_SPI u8g2_main(U8G2_R0, 13, 14, 10);

const char *ssid = "832";
const char *password = "83221266";

#define RADAR_RX 16
#define RADAR_TX 17
HardwareSerial RadarSerial(2);

// Targets
struct Target
{
    int16_t x, y, v;
    uint16_t d;
    bool valid;
    uint32_t age;
};
Target targets[3] = {};
int num_targets = 0;
uint32_t last_rx = 0, frame_cnt = 0, fps = 0, last_fps = 0;
int rssi = 0;
uint32_t last_disp = 0;
uint32_t last_target_time = 0;
bool main_display_on = true;
uint8_t raw[128];
uint8_t raw_pos = 0;

// Precision trails
int16_t trail_x[64], trail_y[64];
uint8_t trail_n = 0;
uint8_t trail_age[64];

void push_trail(int16_t x, int16_t y)
{
    if (trail_n < 63)
        trail_n++;
    for (int i = trail_n; i > 0; i--)
    {
        trail_x[i - 1] = trail_x[i - 2];
        trail_y[i - 1] = trail_y[i - 2];
        trail_age[i - 1] = trail_age[i - 2];
    }
    trail_x[0] = x;
    trail_y[0] = y;
    trail_age[0] = 0;
    for (int i = 1; i < trail_n; i++)
        trail_age[i]++;
}

void setup()
{
    Serial.begin(115200);
    delay(500);
    Serial.println("\n🔭 LD2450 PRECISION RADAR v4.7");

    pixels.begin();
    pixels.clear();
    pixels.show();

    Wire.begin(8, 9);
    u8g2_mini.begin();
    u8g2_mini.setFont(u8g2_font_6x10_tf);
    SPI.begin(12, -1, 11, 13);
    u8g2_main.begin();
    u8g2_main.setFont(u8g2_font_5x8_mr);

    WiFi.mode(WIFI_STA);
    WiFi.begin(ssid, password);

    RadarSerial.begin(256000, SERIAL_8N1, RADAR_RX, RADAR_TX);
}

void loop()
{
    uint32_t now = millis();

    // LD2450 frame parser
    static uint8_t buf[128];
    static uint8_t pos = 0;
    while (RadarSerial.available())
    {
        uint8_t b = RadarSerial.read();
        raw[raw_pos++] = b;
        if (raw_pos >= 128)
            raw_pos = 0;
        Serial.printf("%02X ", b);
        if ((raw_pos % 16) == 0)
            Serial.println();

        buf[pos++] = b;
        last_rx = now;
        frame_cnt++;

        if (pos >= 85 && buf[0] == 0xAA && buf[1] == 0xFF && buf[2] == 0x03 && buf[3] == 0x00 &&
            buf[pos - 2] == 0x55 && buf[pos - 1] == 0xCC)
        {
            num_targets = 0;
            for (int t = 0; t < 3; t++)
            {
                int idx = 4 + t * 8;

                // Correct per manual: X coordinate
                uint16_t x_raw = (uint16_t)(buf[idx + 1] << 8 | buf[idx]);
                if (x_raw & 0x8000)
                {
                    targets[t].x = -(int16_t)x_raw;
                }
                else
                {
                    targets[t].x = (int16_t)x_raw;
                }

                // Y coordinate: subtract 32768 for offset
                uint16_t y_raw = (uint16_t)(buf[idx + 3] << 8 | buf[idx + 2]);
                targets[t].y = (int16_t)(y_raw - 32768);

                // Velocity: bit15=sign, lower 15 bits=magnitude
                uint16_t vraw = (uint16_t)(buf[idx + 5] << 8 | buf[idx + 4]);
                if (vraw & 0x8000)
                {
                    targets[t].v = (int16_t)(vraw & 0x7FFF);
                }
                else
                {
                    targets[t].v = -(int16_t)(vraw & 0x7FFF);
                }

                targets[t].d = buf[idx + 7] << 8 | buf[idx + 6];
                targets[t].valid = (targets[t].d > 50);
                targets[t].age = 0;
                if (targets[t].valid)
                {
                    num_targets++;
                    push_trail(targets[t].x, targets[t].y);
                    last_target_time = now;
                }
            }

            for (int t = 0; t < 3; t++)
                if (!targets[t].valid)
                    targets[t].age++;

            Serial.printf("\n>>> %dT | T1:X%d Y%d V%d D%d | FPS%lu\n", num_targets,
                          targets[0].x, targets[0].y, targets[0].v, targets[0].d, fps);

            pos = 0;
        }
        if (pos >= 128)
            pos = 0;
    }

    if (WiFi.status() == WL_CONNECTED)
        rssi = WiFi.RSSI();
    if (now - last_fps >= 1000)
    {
        fps = frame_cnt * 1000 / (now - last_fps);
        frame_cnt = 0;
        last_fps = now;
    }

    if (num_targets == 0 && now - last_target_time > 5000)
    {
        main_display_on = false;
        u8g2_main.setPowerSave(1);
    }
    else if (num_targets > 0 && !main_display_on)
    {
        main_display_on = true;
        u8g2_main.setPowerSave(0);
    }

    if (now - last_disp >= 50)
    {
        last_disp = now;

        pixels.clear();
        int maxv = 0;
        for (int t = 0; t < 3; t++)
            if (targets[t].valid)
                maxv = max(maxv, abs(targets[t].v));

        uint16_t hue = 0;
        if (num_targets > 0)
        {
            int avg_v = 0;
            for (int t = 0; t < 3; t++)
                if (targets[t].valid)
                    avg_v += targets[t].v;
            avg_v /= max(1, num_targets);
            hue = (uint16_t)constrain(map(avg_v, -100, 100, 240, 0), 0, 360) * 256;
        }

        uint8_t bri = constrain(maxv * 10, 0, 255);
        pixels.setPixelColor(0, pixels.ColorHSV(hue, 255, bri));
        pixels.show();

        // 📊 MINI
        u8g2_mini.clearBuffer();
        u8g2_mini.drawRFrame(0, 0, 128, 64, 3);
        u8g2_mini.setCursor(2, 10);
        u8g2_mini.printf("R:%ddB F:%2lu", rssi, fps);
        u8g2_mini.setCursor(2, 20);
        u8g2_mini.printf("%dT Δt:%lu", num_targets, now - last_rx);

        for (int t = 0; t < 3; t++)
        {
            int ly = 30 + t * 10;
            if (targets[t].valid || targets[t].age < 5)
            {
                char line[24];
                snprintf(line, 24, "T%d:%+4d,%+4d %2dd %2dv", t + 1, targets[t].x / 10, targets[t].y / 10,
                         targets[t].d / 10, targets[t].v);
                u8g2_mini.setCursor(2, ly);
                u8g2_mini.print(line);
            }
        }
        u8g2_mini.drawHLine(0, 54, 128);
        u8g2_mini.setCursor(2, 62);
        uint8_t show_pos = (raw_pos > 3) ? (raw_pos - 4) : (raw_pos + 124);
        u8g2_mini.printf("Raw:%02X%02X%02X%02X", raw[show_pos], raw[(show_pos + 1) % 128],
                         raw[(show_pos + 2) % 128], raw[(show_pos + 3) % 128]);
        u8g2_mini.sendBuffer();

        // 📡 MAIN DISPLAY
        if (main_display_on)
        {
            u8g2_main.clearBuffer();

            // Static rings (2m/5m/8m)
            for (int i = 0; i < 360; i += 4)
            {
                if (i % 8 == 0)
                {
                    u8g2_main.drawCircle(64, 55, 40); // 8m
                    u8g2_main.drawCircle(64, 55, 25); // 5m
                    u8g2_main.drawCircle(64, 55, 10); // 2m
                }
            }
            for (int a = 180; a <= 360; a += 2)
            {
                float rad = a * PI / 180;
                int ex1 = 64 + cos(rad) * 42;
                int ey1 = 55 - sin(rad) * 42;
                int ex2 = 64 + cos(rad) * 45;
                int ey2 = 55 - sin(rad) * 45;
                if ((a / 2) % 2 == 0)
                    u8g2_main.drawLine(ex1, ey1, ex2, ey2);
            }
            u8g2_main.drawDisc(64, 55, 3);

            u8g2_main.setFont(u8g2_font_4x6_tr);
            u8g2_main.drawStr(0, 10, "FPS:");
            u8g2_main.drawStr(90, 10, "T:");
            u8g2_main.drawStr(0, 20, "D:");
            u8g2_main.drawStr(90, 20, "V:");

            const int CX = 64;
            const int CY = 55;
            const float MAX_X_MM = 1000.0f; // ±1m left-right
            const float MAX_Y_MM = 1000.0f; // 0-1m forward
            const float R_MAX_PX = 42.0f;

            // Targets via Cartesian (HIGH SENSITIVITY 1m max)
            // FIX: Invert Y axis so positive Y goes UP (away from origin), not down
            // Targets via Cartesian (HIGH SENSITIVITY 1m max)
            // FIX: Proper coordinate mapping - X left/right, Y forward/back
            for (int t = 0; t < 3; t++)
{
    if (!(targets[t].valid || targets[t].age < 3))
        continue;

    // No constrains on raw values—let math work
    float nx = targets[t].x / MAX_X_MM;
    float ny = targets[t].y / MAX_Y_MM;

    // Clamp radius AFTER calculation (allows quadrants)
    float r = constrain(ny * R_MAX_PX, 0.0f, R_MAX_PX);

    float ang_deg = 90.0f - (90.0f * nx);
    float ang_rad = ang_deg * PI / 180.0f;

    // Single precision trig (faster than double)
    float cos_a = cos(ang_rad);
    float sin_a = sin(ang_rad);

    int px = (int)(CX + cos_a * r + 0.5f);  // Round, don't cast
    int py = (int)(CY - sin_a * r + 0.5f);

    // Only draw if on-screen (skip off-screen dots)
    if (px < 0 || px >= 128 || py < 0 || py >= 64)
        continue;

    int speed_step = constrain(abs(targets[t].v) / 5, 0, 6);
    int speed_sign = (targets[t].v >= 0) ? speed_step : -speed_step;
    char speed_txt[4];
    snprintf(speed_txt, 4, "%+d", speed_sign);

    // Dithered dot
    uint8_t dot_r = speed_step + 1;
    for (int dx = -dot_r; dx <= dot_r; dx++)
    {
        for (int dy = -dot_r; dy <= dot_r; dy++)
        {
            if (dx * dx + dy * dy <= dot_r * dot_r && (dx + dy) % 2 == 0)
            {
                int dpx = px + dx;
                int dpy = py + dy;
                if (dpx >= 0 && dpx < 128 && dpy >= 0 && dpy < 64)
                    u8g2_main.drawPixel(dpx, dpy);
            }
        }
    }

    u8g2_main.setFont(u8g2_font_4x6_tr);
    u8g2_main.drawStr(55 + t * 20, 8, speed_txt);

    // Trails (same logic, cached trig)
    for (int i = 0; i < (trail_n > 12 ? 12 : trail_n); i++)
    {
        float trx = trail_x[i] / MAX_X_MM;
        float try_ = trail_y[i] / MAX_Y_MM;
        float tr = constrain(try_ * R_MAX_PX, 0.0f, R_MAX_PX);
        
        float tang_deg = 90.0f - (90.0f * trx);
        float tang_rad = tang_deg * PI / 180.0f;
        
        int tpx = (int)(CX + cos(tang_rad) * tr + 0.5f);
        int tpy = (int)(CY - sin(tang_rad) * tr + 0.5f);
        
        if (tpx >= 0 && tpx < 128 && tpy >= 0 && tpy < 64)
            u8g2_main.drawPixel(tpx, tpy);
    }
}


            if (num_targets > 0)
            {
                int best = 0;
                int mind = 999999;
                for (int t = 0; t < 3; t++)
                    if (targets[t].valid && targets[t].d < mind)
                    {
                        mind = targets[t].d;
                        best = t;
                    }

                char val[8];
                snprintf(val, 8, "%4lu", targets[best].d / 10);
                u8g2_main.drawStr(18, 20, val);
                snprintf(val, 8, "%+3d", targets[best].v);
                u8g2_main.drawStr(100, 20, val);
                snprintf(val, 8, "%d", num_targets);
                u8g2_main.drawStr(102, 10, val);
                snprintf(val, 8, "%2lu", fps);
                u8g2_main.drawStr(24, 10, val);
            }

            u8g2_main.sendBuffer();
        }
    }
}
