// Host tests: webCmdAllowed, the validator in front of POST /cmd (registered from test_main.cpp).
#include <string.h>
#include <unity.h>

#include <initializer_list>

#include "model/web_cmd.h"

static bool allowed(const char *s) { return webCmdAllowed(s, strlen(s)); }

static void test_web_cmd_origin() {
  TEST_ASSERT_TRUE(webCmdOriginAllowed("http://192.168.1.20", "192.168.1.20"));
  TEST_ASSERT_TRUE(webCmdOriginAllowed("http://sports-board.local", "sports-board.local"));
  TEST_ASSERT_TRUE(webCmdOriginAllowed("http://Sports-Board.local", "sports-board.local"));
  TEST_ASSERT_TRUE(webCmdOriginAllowed("", "192.168.1.20"));   // curl
  TEST_ASSERT_TRUE(webCmdOriginAllowed(nullptr, "192.168.1.20"));
  TEST_ASSERT_FALSE(webCmdOriginAllowed("http://example.com", "192.168.1.20"));
  TEST_ASSERT_FALSE(webCmdOriginAllowed("https://192.168.1.20", "192.168.1.20"));
  TEST_ASSERT_FALSE(webCmdOriginAllowed("http://192.168.1.200", "192.168.1.20"));
  TEST_ASSERT_FALSE(webCmdOriginAllowed("http://192.168.1.2", "192.168.1.20"));
  TEST_ASSERT_FALSE(webCmdOriginAllowed("http://192.168.1.20:8080", "192.168.1.20"));
  TEST_ASSERT_FALSE(webCmdOriginAllowed("null", "192.168.1.20"));   // a sandboxed page
  TEST_ASSERT_FALSE(webCmdOriginAllowed("http://", ""));
  TEST_ASSERT_FALSE(webCmdOriginAllowed("http://example.com", nullptr));
}

static void test_webcmd_allows_single_keys() {
  const char *keys = "sSvrEdnptw+-cxh";
  for (const char *k = keys; *k; k++) {
    const char one[2] = {*k, 0};
    TEST_ASSERT_TRUE_MESSAGE(allowed(one), one);
  }
}

static void test_webcmd_allows_line_cmds() {
  const char *lines[] = {"m roc=live_away sabres=live", "m live", "m list", "a td", "u", "u!", "D list"};
  for (const char *l : lines) TEST_ASSERT_TRUE_MESSAGE(allowed(l), l);
}

static void test_webcmd_rejects_dangerous() {
  TEST_ASSERT_FALSE(allowed("W"));
  TEST_ASSERT_FALSE(allowed("P"));
  TEST_ASSERT_FALSE(allowed("H"));
}

static void test_webcmd_rejects_bad_input() {
  TEST_ASSERT_FALSE(allowed(""));
  TEST_ASSERT_FALSE(webCmdAllowed(nullptr, 0));
  char longLine[129];
  memset(longLine, 'x', 128);
  longLine[0] = 'm';
  longLine[1] = ' ';
  longLine[128] = 0;
  TEST_ASSERT_FALSE(allowed(longLine));
  longLine[127] = 0;   // 127 chars is the limit
  TEST_ASSERT_TRUE(allowed(longLine));
  TEST_ASSERT_FALSE(allowed("m live\n"));
  TEST_ASSERT_FALSE(allowed("m li\x01ve"));
  TEST_ASSERT_FALSE(webCmdAllowed("m\0W", 3));   // embedded NUL
  TEST_ASSERT_FALSE(allowed("q"));
  TEST_ASSERT_FALSE(allowed("ss"));   // several keys in one line
  TEST_ASSERT_FALSE(allowed("Wipe"));
}

// Panel self-heal: i, I <n>, k and the self-healing K fault from the page; the J fault (dark for up to 5 min) is USB only.
static void test_web_cmd_panel_restart() {
  TEST_ASSERT_TRUE(allowed("i"));
  TEST_ASSERT_TRUE(allowed("k"));
  TEST_ASSERT_TRUE(allowed("K"));
  TEST_ASSERT_TRUE(allowed("I"));
  TEST_ASSERT_TRUE(allowed("I 500"));
  TEST_ASSERT_FALSE(allowed("J"));
  TEST_ASSERT_FALSE(allowed("i 5"));
  TEST_ASSERT_FALSE(allowed("I500"));
}

// C prints the settings: read-only, so the page may send it.
static void test_web_cmd_print_settings() {
  TEST_ASSERT_TRUE(allowed("C"));
  TEST_ASSERT_FALSE(allowed("C 1"));
}

// A shows the sample weather alerts: nothing is saved, and they end by themselves.
static void test_web_cmd_alert_samples() {
  TEST_ASSERT_TRUE(allowed("A"));
  TEST_ASSERT_FALSE(allowed("A 1"));
}

// N plays a test sound (the settings page's buttons send it).
static void test_web_cmd_sounds() {
  for (const char *l : {"N", "N td", "N fg", "N goal", "N win", "N stop", "N on", "N vol 60"}) TEST_ASSERT_TRUE_MESSAGE(allowed(l), l);
  TEST_ASSERT_FALSE(allowed("Ntd"));
  TEST_ASSERT_FALSE(allowed("N td\n"));
}

// Y unlocks the Amerks: USB only.
static void test_web_cmd_amerks_unlock_is_usb_only() {
  TEST_ASSERT_FALSE(allowed("Y"));
  TEST_ASSERT_FALSE(allowed("Y 1"));
}

void runWebCmdTests() {
  RUN_TEST(test_web_cmd_amerks_unlock_is_usb_only);
  RUN_TEST(test_web_cmd_sounds);
  RUN_TEST(test_web_cmd_print_settings);
  RUN_TEST(test_web_cmd_alert_samples);
  RUN_TEST(test_web_cmd_panel_restart);
  RUN_TEST(test_web_cmd_origin);
  RUN_TEST(test_webcmd_allows_single_keys);
  RUN_TEST(test_webcmd_allows_line_cmds);
  RUN_TEST(test_webcmd_rejects_dangerous);
  RUN_TEST(test_webcmd_rejects_bad_input);
}
