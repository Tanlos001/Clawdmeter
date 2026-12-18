// homelab_parse: the fork's Homelab page data (homelab.h).
//   pio test -d firmware -e native -f test_homelab
#include <unity.h>
#include <string.h>
#include "homelab.h"

void setUp(void) {}
void tearDown(void) {}

static void test_tells_homelab_writes_apart(void) {
    TEST_ASSERT_TRUE(homelab_is_payload("{\"hx\":1}"));
    TEST_ASSERT_FALSE(homelab_is_payload("{\"s\":45,\"ok\":true}"));
    TEST_ASSERT_FALSE(homelab_is_payload(nullptr));
}

static void test_rejects_malformed_or_unmarked(void) {
    HomelabData d = {};
    d.n_svc = 7;
    TEST_ASSERT_FALSE(homelab_parse("{\"hx\":", &d));
    TEST_ASSERT_FALSE(homelab_parse("{\"sv\":[]}", &d));
    TEST_ASSERT_EQUAL_UINT8(7, d.n_svc);   // untouched on failure
}

static void test_full_payload(void) {
    HomelabData d;
    const char* j =
        "{\"hx\":1,\"sv\":[[\"Jellyfin\",1],[\"Valheim\",0],[\"Kuma\",2],[\"NPM\",3]],"
        "\"st\":[[\"CPU\",\"12%\"],[\"GPU\",\"48C\"]],"
        "\"np\":[[\"The Bear S3E4\",\"Living room\",42]],"
        "\"nt\":[17,\"Valheim\",\"Server crashed\"]}";
    TEST_ASSERT_TRUE(homelab_parse(j, &d));
    TEST_ASSERT_EQUAL_UINT8(4, d.n_svc);
    TEST_ASSERT_EQUAL_STRING("Jellyfin", d.svc[0].name);
    TEST_ASSERT_EQUAL_UINT8(HL_UP, d.svc[0].state);
    TEST_ASSERT_EQUAL_UINT8(HL_DOWN, d.svc[1].state);
    TEST_ASSERT_EQUAL_UINT8(HL_PENDING, d.svc[2].state);
    TEST_ASSERT_EQUAL_UINT8(HL_MAINT, d.svc[3].state);
    TEST_ASSERT_EQUAL_UINT8(2, d.n_stat);
    TEST_ASSERT_EQUAL_STRING("GPU", d.stat[1].label);
    TEST_ASSERT_EQUAL_STRING("48C", d.stat[1].value);
    TEST_ASSERT_EQUAL_UINT8(1, d.n_np);
    TEST_ASSERT_EQUAL_STRING("The Bear S3E4", d.np[0].title);
    TEST_ASSERT_EQUAL_STRING("Living room", d.np[0].who);
    TEST_ASSERT_EQUAL_INT8(42, d.np[0].pct);
    TEST_ASSERT_TRUE(d.has_alert);
    TEST_ASSERT_EQUAL_UINT32(17, d.alert_id);
    char line[64];
    homelab_alert_line(&d, line, sizeof(line));
    TEST_ASSERT_EQUAL_STRING("Valheim: Server crashed", line);
}

static void test_limits_and_cleanup(void) {
    HomelabData d;
    const char* j =
        "{\"hx\":1,\"sv\":[[\"a\",1],[\"b\",1],[\"c\",1],[\"d\",1],[\"e\",1],[\"f\",1],[\"g\",1],[\"h\",1],[\"i\",1]],"
        "\"np\":[[\"caf\xc3\xa9\",\"x\",250],[\"t\",\"y\"],[\"z\",\"z\",1]],"
        "\"sv2\":0,\"nt\":[\"bad\",\"x\",\"y\"]}";
    TEST_ASSERT_TRUE(homelab_parse(j, &d));
    TEST_ASSERT_EQUAL_UINT8(HOMELAB_MAX_SVC, d.n_svc);
    TEST_ASSERT_EQUAL_UINT8(HOMELAB_MAX_NP, d.n_np);
    TEST_ASSERT_EQUAL_STRING("caf??", d.np[0].title);   // non-ASCII bytes read '?'
    TEST_ASSERT_EQUAL_INT8(100, d.np[0].pct);           // clamped
    TEST_ASSERT_EQUAL_INT8(-1, d.np[1].pct);            // absent
    TEST_ASSERT_FALSE(d.has_alert);                     // id isn't a number
    TEST_ASSERT_EQUAL_UINT8(0, d.n_stat);
}

static void test_long_names_are_cut(void) {
    HomelabData d;
    TEST_ASSERT_TRUE(homelab_parse("{\"hx\":1,\"sv\":[[\"A very long service name indeed\",9]]}", &d));
    TEST_ASSERT_EQUAL_UINT(sizeof(d.svc[0].name) - 1, strlen(d.svc[0].name));
    TEST_ASSERT_EQUAL_UINT8(HL_PENDING, d.svc[0].state);   // unknown state
}

static void test_cycle(void) {
    HomelabData d;
    TEST_ASSERT_TRUE(homelab_parse("{\"hx\":1}", &d));
    TEST_ASSERT_EQUAL_UINT16(0, d.cycle_s);                  // absent: off
    TEST_ASSERT_TRUE(homelab_parse("{\"hx\":1,\"cy\":20}", &d));
    TEST_ASSERT_EQUAL_UINT16(20, d.cycle_s);
    TEST_ASSERT_TRUE(homelab_parse("{\"hx\":1,\"cy\":2}", &d));
    TEST_ASSERT_EQUAL_UINT16(5, d.cycle_s);                  // at least 5 s
    TEST_ASSERT_TRUE(homelab_parse("{\"hx\":1,\"cy\":9999}", &d));
    TEST_ASSERT_EQUAL_UINT16(600, d.cycle_s);
    TEST_ASSERT_TRUE(homelab_parse("{\"hx\":1,\"cy\":-3}", &d));
    TEST_ASSERT_EQUAL_UINT16(0, d.cycle_s);
}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_tells_homelab_writes_apart);
    RUN_TEST(test_rejects_malformed_or_unmarked);
    RUN_TEST(test_full_payload);
    RUN_TEST(test_limits_and_cleanup);
    RUN_TEST(test_long_names_are_cut);
    RUN_TEST(test_cycle);
    return UNITY_END();
}
