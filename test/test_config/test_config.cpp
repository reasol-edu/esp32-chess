#include <Arduino.h>
#include <unity.h>
#include <string.h>
#include "config_host.h"
#include "ip_logic.h"
#include "pin_lock.h"
#include "save_format.h"
void setUp() {}
void tearDown() {}

void test_settings_defaults_are_closed() {
    Settings s;
    TEST_ASSERT_FALSE(s.wifiOn); TEST_ASSERT_EQUAL_STRING("", s.pin); TEST_ASSERT_EQUAL_STRING("ajedrez", s.host);
    TEST_ASSERT_FALSE(s.webOn); TEST_ASSERT_FALSE(s.playOn); TEST_ASSERT_FALSE(s.updNotify); TEST_ASSERT_EQUAL_STRING("", s.webCode);
}
void test_settings_roundtrip() {
    Settings a, b; uint8_t buf[SETTINGS_BYTES];
    a.wifiOn = a.ipManual = true;
    memset(a.ssid, 's', 32); memset(a.pass, 'p', 63); strcpy(a.host, "sala-3"); strcpy(a.pin, "0420");
    a.webOn = a.updNotify = true; strcpy(a.webCode, "0077");
    a.ip = 0xC0A80132; a.mask = 0xFFFFFF00; a.gw = 0xC0A80101; a.dns = 0x01010101;
    size_t n = settings_encode(a, buf, sizeof buf);
    TEST_ASSERT_EQUAL(SETTINGS_BYTES, n);
    TEST_ASSERT_TRUE(settings_decode(buf, n, b));
    TEST_ASSERT_TRUE(b.wifiOn && b.ipManual);
    TEST_ASSERT_EQUAL_STRING(a.ssid, b.ssid); TEST_ASSERT_EQUAL_STRING(a.pass, b.pass);
    TEST_ASSERT_EQUAL_STRING("sala-3", b.host); TEST_ASSERT_EQUAL_STRING("0420", b.pin);
    TEST_ASSERT_TRUE(b.webOn && b.updNotify); TEST_ASSERT_EQUAL_STRING("0077", b.webCode); TEST_ASSERT_FALSE(b.playOn);
    a.webOn = false; a.playOn = true; TEST_ASSERT_TRUE(settings_decode(buf, settings_encode(a, buf, sizeof buf), b)); TEST_ASSERT_TRUE(!b.webOn && b.playOn);
    TEST_ASSERT_EQUAL_HEX32(a.ip, b.ip); TEST_ASSERT_EQUAL_HEX32(a.mask, b.mask); TEST_ASSERT_EQUAL_HEX32(a.gw, b.gw); TEST_ASSERT_EQUAL_HEX32(a.dns, b.dns);
    TEST_ASSERT_EQUAL(0, settings_encode(a, buf, sizeof buf - 1));
}
void test_settings_v1_still_loads() {   // los guardados antes de existir la página web
    Settings a, b; uint8_t buf[SETTINGS_BYTES];
    strcpy(a.ssid, "casa"); strcpy(a.pin, "1234"); a.wifiOn = true;
    settings_encode(a, buf, sizeof buf);
    buf[1] = 1;
    uint16_t c = save_crc16(buf, SETTINGS_BYTES_V1 - 2);
    buf[SETTINGS_BYTES_V1 - 2] = c & 0xFF; buf[SETTINGS_BYTES_V1 - 1] = c >> 8;
    TEST_ASSERT_TRUE(settings_decode(buf, SETTINGS_BYTES_V1, b));
    TEST_ASSERT_EQUAL_STRING("casa", b.ssid); TEST_ASSERT_EQUAL_STRING("1234", b.pin); TEST_ASSERT_TRUE(b.wifiOn);
    TEST_ASSERT_FALSE(b.webOn); TEST_ASSERT_EQUAL_STRING("", b.webCode);
    TEST_ASSERT_FALSE(settings_decode(buf, 0, b));
}
void test_settings_reject_damage() {
    Settings a, b; uint8_t buf[SETTINGS_BYTES]; strcpy(b.host, "intacto");
    size_t n = settings_encode(a, buf, sizeof buf);
    TEST_ASSERT_FALSE(settings_decode(buf, n - 1, b));
    for (size_t i = 0; i < n; i += 7) { buf[i] ^= 4; TEST_ASSERT_FALSE(settings_decode(buf, n, b)); buf[i] ^= 4; }
    TEST_ASSERT_EQUAL_STRING("intacto", b.host);
}
void test_extra_roundtrip_and_limits() {
    Settings a, b; uint8_t buf[EXTRA_MAX] = {};
    TEST_ASSERT_EQUAL(100, a.bright); TEST_ASSERT_FALSE(a.flip); TEST_ASSERT_TRUE(a.tuning == Tuning());
    TEST_ASSERT_EQUAL(50, a.tuning.t[2].time100); TEST_ASSERT_EQUAL(20, a.tuning.t[2].depth);   // el Dragón de fábrica
    a.bright = 35; a.flip = true; a.tuning.t[2] = {12, 5, 600}; a.tuning.t[0].depth = 1;
    strcpy(b.ssid, "casa");
    size_t n = extra_encode(a, buf, sizeof buf);
    TEST_ASSERT_EQUAL(EXTRA_BYTES, n); TEST_ASSERT_TRUE(EXTRA_BYTES <= EXTRA_MAX);
    TEST_ASSERT_TRUE(extra_decode(buf, n, b));
    TEST_ASSERT_EQUAL(35, b.bright); TEST_ASSERT_TRUE(b.flip); TEST_ASSERT_TRUE(a.tuning == b.tuning); TEST_ASSERT_EQUAL_STRING("casa", b.ssid);
    TEST_ASSERT_EQUAL(0, extra_encode(a, buf, EXTRA_BYTES - 1));
    // dañado: no se toca nada
    Settings c;
    for (size_t i = 0; i < n; i++) { buf[i] ^= 4; TEST_ASSERT_FALSE(extra_decode(buf, n, c)); buf[i] ^= 4; }
    for (size_t i = 0; i < n; i++) TEST_ASSERT_FALSE(extra_decode(buf, i, c));
    TEST_ASSERT_EQUAL(100, c.bright); TEST_ASSERT_TRUE(c.tuning == Tuning());
    // valores fuera de sitio: ni pantalla a oscuras ni niveles que no contesten
    a.bright = 0; a.tuning.t[1] = {0, 200, 0}; a.tuning.t[2] = {99, 0, 60000};
    TEST_ASSERT_TRUE(extra_decode(buf, extra_encode(a, buf, sizeof buf), b));
    TEST_ASSERT_EQUAL(BRIGHT_MIN, b.bright);
    TEST_ASSERT_TRUE((b.tuning.t[1] == LevelTune{1, TUNE_MAX_RANDOM, 1})); TEST_ASSERT_TRUE((b.tuning.t[2] == LevelTune{TUNE_MAX_DEPTH, 0, TUNE_MAX_TIME}));
}
void test_extra_other_lengths() {   // de una versión posterior, con más campos, y de una con menos
    Settings a, b; uint8_t buf[EXTRA_MAX];
    a.bright = 40; a.tuning.t[0].depth = 7;
    size_t n = extra_encode(a, buf, sizeof buf);
    auto seal = [&](size_t body) { uint16_t c = save_crc16(buf, body); buf[body] = c & 0xFF; buf[body + 1] = c >> 8; return body + 2; };
    buf[n - 2] = 77; buf[n - 1] = 78;
    TEST_ASSERT_TRUE(extra_decode(buf, seal(n), b)); TEST_ASSERT_EQUAL(40, b.bright); TEST_ASSERT_TRUE(a.tuning == b.tuning);
    b.tuning.t[0].depth = 9;
    TEST_ASSERT_TRUE(extra_decode(buf, seal(4), b)); TEST_ASSERT_EQUAL(40, b.bright); TEST_ASSERT_TRUE(b.tuning == Tuning());
}
static void host_is(const char *in, const char *want) { char o[HOST_LEN]; host_sanitize(o, in); TEST_ASSERT_EQUAL_STRING(want, o); }
void test_host_names() {
    host_is("Ajedrez de Íñigo", "ajedrez-de-inigo");
    host_is("--Sala  3!--", "sala-3");
    host_is("", "ajedrez"); host_is("¡¿?!", "ajedrez"); host_is("---", "ajedrez");
    host_is("sala.local", "salalocal");
    host_is("abcdefghijklmnopqrstuvwxyz0123456789", "abcdefghijklmnopqrstuvwxyz012345");
    host_is("a\xC3", "a");   // UTF-8 truncado
}
void test_wifi_password_rules() {
    TEST_ASSERT_EQUAL(1, wifi_pass_check("1234567")); TEST_ASSERT_EQUAL(0, wifi_pass_check("12345678"));
    char b[66]; memset(b, 'x', 65); b[64] = 0; TEST_ASSERT_EQUAL(2, wifi_pass_check(b)); b[63] = 0; TEST_ASSERT_EQUAL(0, wifi_pass_check(b));
    TEST_ASSERT_EQUAL(3, wifi_pass_check("contrase\xC3\xB1" "a"));
}
void test_ip_rules() {
    uint32_t v; char t[16];
    TEST_ASSERT_TRUE(ip_parse("192.168.1.50", v)); ip_text(v, t); TEST_ASSERT_EQUAL_STRING("192.168.1.50", t);
    TEST_ASSERT_FALSE(ip_parse("192.168.1", v)); TEST_ASSERT_FALSE(ip_parse("256.1.1.1", v));
    TEST_ASSERT_TRUE(IpError::OK == ip_check("192.168.1.50", "255.255.255.0", "192.168.1.1", "1.1.1.1"));
    TEST_ASSERT_TRUE(IpError::GATEWAY_SUBNET == ip_check("192.168.1.50", "255.255.255.0", "192.168.2.1", "1.1.1.1"));
    TEST_ASSERT_TRUE(IpError::MASK == ip_check("192.168.1.50", "255.0.255.0", "192.168.1.1", "1.1.1.1"));
}
void test_pin_locks_and_doubles() {
    PinLock l = PinLock(); uint32_t now = 0xFFFFFF00u;   // cerca del desbordamiento de millis()
    for (int i = 0; i < 4; i++) TEST_ASSERT_EQUAL(PIN_BAD, pin_try(l, "0000", "1234", now, 1000, 5, 60000));
    TEST_ASSERT_EQUAL(PIN_LOCKED, pin_try(l, "0000", "1234", now, 1000, 5, 60000));
    TEST_ASSERT_EQUAL(PIN_LOCKED, pin_try(l, "1234", "1234", now + 59999, 1000, 5, 60000));   // ni el bueno
    now += 60001;
    for (int i = 0; i < 5; i++) pin_try(l, "9999", "1234", now, 1000, 5, 60000);
    TEST_ASSERT_EQUAL(120000, pin_lock_left_ms(l, now));
    now += 120001;
    TEST_ASSERT_EQUAL(PIN_OK, pin_try(l, "1234", "1234", now, 1000, 5, 60000));
    TEST_ASSERT_TRUE(pin_unlocked(l, "1234", now + 999)); TEST_ASSERT_FALSE(pin_unlocked(l, "1234", now + 1001));
    TEST_ASSERT_TRUE(pin_unlocked(l, "", now + 5000));
}
void test_ap_list() {
    NetAp v[NET_MAX_APS]; int n = 0;
    net_ap_add(v, n, "casa", -70, true); net_ap_add(v, n, "", -20, true); net_ap_add(v, n, "vecino", -60, true);
    net_ap_add(v, n, "casa", -50, true); net_ap_add(v, n, "casa", -80, true);
    TEST_ASSERT_EQUAL(2, n); TEST_ASSERT_EQUAL_STRING("casa", v[0].ssid); TEST_ASSERT_EQUAL(-50, v[0].rssi);
    for (int i = 0; i < 30; i++) { char s[8]; snprintf(s, sizeof s, "r%d", i); net_ap_add(v, n, s, -90 + i, false); }
    TEST_ASSERT_EQUAL(NET_MAX_APS, n);
    for (int i = 1; i < n; i++) TEST_ASSERT_TRUE(v[i - 1].rssi >= v[i].rssi);
}
void test_fail_reasons() {
    TEST_ASSERT_TRUE(NetFail::NONE == net_fail(8)); TEST_ASSERT_TRUE(NetFail::PASSWORD == net_fail(15));
    TEST_ASSERT_TRUE(NetFail::PASSWORD == net_fail(202)); TEST_ASSERT_TRUE(NetFail::NOT_FOUND == net_fail(201)); TEST_ASSERT_TRUE(NetFail::OTHER == net_fail(4));
}
int main() {
    UNITY_BEGIN();
    RUN_TEST(test_settings_defaults_are_closed); RUN_TEST(test_settings_roundtrip); RUN_TEST(test_settings_v1_still_loads); RUN_TEST(test_settings_reject_damage);
    RUN_TEST(test_extra_roundtrip_and_limits); RUN_TEST(test_extra_other_lengths);
    RUN_TEST(test_host_names); RUN_TEST(test_wifi_password_rules); RUN_TEST(test_ip_rules);
    RUN_TEST(test_pin_locks_and_doubles); RUN_TEST(test_ap_list); RUN_TEST(test_fail_reasons);
    return UNITY_END();
}
