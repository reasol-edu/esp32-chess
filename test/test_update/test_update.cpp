#include <Arduino.h>
#include <unity.h>
#include <string>
#include "fw_logic.h"
#include "fw_marker.h"
#include "save_format.h"
#include "settings.h"
#include "../../include/version.h"
void setUp() {}
void tearDown() {}

void test_versions() {
    TEST_ASSERT_TRUE(fw_is_newer("0.2.0", "v0.2.1")); TEST_ASSERT_TRUE(fw_is_newer("0.9.9", "v0.10.0")); TEST_ASSERT_TRUE(fw_is_newer("1.0", "v1.0.1"));
    TEST_ASSERT_TRUE(fw_is_newer("0.2.0-dev", "v0.2.0")); TEST_ASSERT_FALSE(fw_is_newer("0.2.0", "v0.2.0-rc1"));
    TEST_ASSERT_FALSE(fw_is_newer("0.2.0", "v0.2.0")); TEST_ASSERT_FALSE(fw_is_newer("0.2.0", "v0.1.9"));
    for (const char *bad : {"", "v", "abc", "1.2.x", "1..2", "1.2.3.4", "99999.1", "-1.0"}) { TEST_ASSERT_FALSE_MESSAGE(fw_version(bad).valid, bad); TEST_ASSERT_FALSE(fw_is_newer("0.2.0", bad)); }
    TEST_ASSERT_FALSE(fw_version(nullptr).valid);
}
void test_asset_names() {   // los nombres de verdad de la v0.1.0
    TEST_ASSERT_TRUE(fw_asset_is("esp32-chess-v0.1.0-app.bin", "v0.1.0", ""));
    TEST_ASSERT_FALSE(fw_asset_is("esp32-chess-v0.1.0-placa-original-app.bin", "v0.1.0", ""));
    TEST_ASSERT_TRUE(fw_asset_is("esp32-chess-v0.1.0-placa-original-app.bin", "v0.1.0", "-placa-original"));
    TEST_ASSERT_FALSE(fw_asset_is("esp32-chess-v0.1.0-completo.bin", "v0.1.0", ""));
}

static const std::string SHA(64, 'a');
static std::string rel(const char *tag, const char *extra = "", std::string digest = "sha256:" + SHA, const char *scheme = "https", long size = 1900000) {
    std::string t = tag, a;
    for (const char *s : {"", "-placa-original"})
        a += std::string(a.empty() ? "" : ",") + "{\"name\":\"esp32-chess-" + t + s + "-app.bin\",\"size\":" + std::to_string(size) + ",\"digest\":\"" + digest + "\",\"browser_download_url\":\"" + scheme + "://x/" + t + s + "\"}";
    return "{\"tag_name\":\"" + t + "\",\"body\":\"notas \\\"largas\\\"\"" + extra + ",\"assets\":[{\"name\":\"SHA256SUMS\",\"size\":9}," + a + "]}";
}
static FwReleaseList parse(std::string j, const char *suffix = "") { FwReleaseList l; fw_parse_releases(j.c_str(), suffix, "0.2.0", 4000000, l); return l; }

void test_list_sorted_and_filtered() {
    FwReleaseList l = parse("[" + rel("v0.2.0") + "," + rel("v0.3.0-rc1", ",\"prerelease\":true") + "," + rel("v0.2.1") + "," + rel("v0.1.0") + "," + rel("v0.9.0", ",\"draft\":true") + "," + rel("manual") + "]");
    TEST_ASSERT_TRUE(l.readable); TEST_ASSERT_EQUAL(3, l.n);
    TEST_ASSERT_EQUAL_STRING("v0.3.0-rc1", l.rel[0].tag); TEST_ASSERT_EQUAL_STRING("v0.2.1", l.rel[1].tag); TEST_ASSERT_EQUAL_STRING("v0.2.0", l.rel[2].tag);
    TEST_ASSERT_TRUE(l.rel[0].prerelease); TEST_ASSERT_EQUAL(1, fw_latest(l));   // la de prueba no se propone
    TEST_ASSERT_EQUAL_STRING("https://x/v0.2.1", l.rel[1].url); TEST_ASSERT_EQUAL_HEX8(0xAA, l.rel[1].sha256[31]); TEST_ASSERT_EQUAL(1900000, l.rel[1].size);
    TEST_ASSERT_EQUAL_STRING("https://x/v0.2.1-placa-original", parse("[" + rel("v0.2.1") + "]", "-placa-original").rel[0].url);
}
void test_list_rejects_unsafe() {
    TEST_ASSERT_EQUAL(0, parse("[" + rel("v0.2.1", "", "") + "]").n);                                   // sin huella
    TEST_ASSERT_EQUAL(0, parse("[" + rel("v0.2.1", "", "sha256:" + std::string(64, 'g')) + "]").n);
    TEST_ASSERT_EQUAL(0, parse("[" + rel("v0.2.1", "", "sha256:" + SHA, "http") + "]").n);              // sin cifrar
    TEST_ASSERT_EQUAL(0, parse("[" + rel("v0.2.1", "", "sha256:" + SHA, "https", 4000001) + "]").n);    // no cabe
    TEST_ASSERT_EQUAL(0, parse("[" + rel("v0.2.1", "", "sha256:" + SHA, "https", 0) + "]").n);
    TEST_ASSERT_TRUE(parse("[]").readable);
    for (const char *bad : {"", "{\"message\":\"rate limit\"}", "[{\"tag_name\":", "<html>"}) TEST_ASSERT_FALSE(parse(bad).readable);
    TEST_ASSERT_EQUAL(0, parse("[{},null,3,{\"tag_name\":\"v0.2.1\"}]").n);
    TEST_ASSERT_EQUAL(-1, fw_latest(parse("[]")));
}
void test_list_data_model() {   // se sabe antes de descargar si una versión entiende los datos de ahora
    std::string one = rel("v0.2.1"), two = rel("v0.3.0");
    two.insert(two.rfind("]"), ",{\"name\":\"esp32-chess-v0.3.0-datos-3.txt\",\"size\":9}");
    FwReleaseList l = parse("[" + one + "," + two + "]");
    TEST_ASSERT_EQUAL(3, l.rel[0].model); TEST_ASSERT_EQUAL(0, l.rel[1].model);
    TEST_ASSERT_EQUAL(12, fw_model_asset("esp32-chess-v1.0.0-datos-12.txt", "v1.0.0"));
    for (const char *bad : {"esp32-chess-v1.0.1-datos-12.txt", "esp32-chess-v1.0.0-datos-.txt", "esp32-chess-v1.0.0-datos-2x.txt", "esp32-chess-v1.0.0-datos--2.txt", "SHA256SUMS"})
        TEST_ASSERT_EQUAL_MESSAGE(0, fw_model_asset(bad, "v1.0.0"), bad);
}

// Si esto falla es que ha cambiado algo que se guarda. ¿Lo sabría leer la versión publicada anterior? Si no, sube DATA_MODEL_VERSION
// (include/version.h) y, en cualquier caso, actualiza aquí los números.
void test_data_model_matches_formats() {
    uint8_t b[256];
    TEST_ASSERT_EQUAL(1, DATA_MODEL_VERSION);
    SaveWriter w(b, sizeof b); SaveHeader h; w.begin(h);
    TEST_ASSERT_EQUAL_MESSAGE(2, b[1], "partidas"); TEST_ASSERT_EQUAL_MESSAGE(56, SAVE_HEADER_BYTES, "partidas");
    TEST_ASSERT_EQUAL_MESSAGE(1, (prefs_encode(GamePrefs(), b, sizeof b), b[1]), "preferencias");
    TEST_ASSERT_EQUAL_MESSAGE(2, (settings_encode(Settings(), b, sizeof b), b[1]), "ajustes");
    TEST_ASSERT_EQUAL_MESSAGE(12, CLOCK_BYTES, "reloj");
}
void test_list_keeps_newest() {
    std::string j = "[";
    for (int i = 0; i < 10; i++) j += (i ? "," : "") + rel(("v0.2." + std::to_string(i * 7 % 10)).c_str());
    FwReleaseList l = parse(j + "]");
    TEST_ASSERT_EQUAL(FW_MAX_RELEASES, l.n);
    for (int i = 0; i < l.n; i++) TEST_ASSERT_EQUAL_STRING(("v0.2." + std::to_string(9 - i)).c_str(), l.rel[i].tag);
    TEST_ASSERT_EQUAL(2, fw_find(l, "v0.2.7")); TEST_ASSERT_EQUAL(-1, fw_find(l, "v0.2.1"));
}

static FwMarkCheck scan(const std::string &img, size_t step, FwMark mine = {"jc1060p470", 2}) {
    FwMarkScanner s;
    for (size_t i = 0; i < img.size(); i += step) s.feed((const uint8_t *)img.data() + i, std::min(step, img.size() - i));
    return fw_mark_check(s, mine);
}
void test_marker() {
    std::string z(1, '\0'), pre = std::string("\xE9xx##ajedrez-") + z + FW_MARK_PREFIX + z;   // el prefijo suelto (lo lleva el propio buscador) no cuenta
    for (size_t step : {1, 3, 7, 4096}) {
        TEST_ASSERT_TRUE(FwMarkCheck::OK == scan(pre + FW_MARK_PREFIX "jc1060p470:2" + z + "zz", step));
        TEST_ASSERT_TRUE(FwMarkCheck::OK == scan(pre + FW_MARK_PREFIX "jc1060p470:3" + z, step));
        TEST_ASSERT_TRUE(FwMarkCheck::OLD_MODEL == scan(pre + FW_MARK_PREFIX "jc1060p470:1" + z, step));
        TEST_ASSERT_TRUE(FwMarkCheck::OTHER_BOARD == scan(pre + FW_MARK_PREFIX "jc1060p470_v1:2" + z, step));
        TEST_ASSERT_TRUE(FwMarkCheck::MISSING == scan(pre, step));
        TEST_ASSERT_TRUE(FwMarkCheck::MISSING == scan(pre + FW_MARK_PREFIX "jc1060p470:x" + z, step));
        TEST_ASSERT_TRUE(FwMarkCheck::OK == scan(pre + FW_MARK_PREFIX + std::string(60, 'a') + z + FW_MARK_PREFIX "jc1060p470:2" + z, step));
    }
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_versions); RUN_TEST(test_asset_names); RUN_TEST(test_list_sorted_and_filtered);
    RUN_TEST(test_list_rejects_unsafe); RUN_TEST(test_list_keeps_newest); RUN_TEST(test_marker);
    RUN_TEST(test_list_data_model); RUN_TEST(test_data_model_matches_formats);
    return UNITY_END();
}
