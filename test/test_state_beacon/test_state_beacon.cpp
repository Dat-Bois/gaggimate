#include <StateBeacon.h>
#include <unity.h>

using namespace state_beacon;

void setUp() {}
void tearDown() {}

static State sample() {
    State s;
    s.seq = 41;
    s.mode = 1;
    s.brewing = true;
    s.tank = {10, 20, 30, 200, EFFECT_SOLID};
    s.barista = {255, 128, 0, 77, 3};
    return s;
}

void test_round_trip() {
    uint8_t buf[SIZE];
    const State in = sample();
    TEST_ASSERT_EQUAL(SIZE, encode(in, buf, sizeof(buf)));
    State out;
    TEST_ASSERT_TRUE(decode(buf, SIZE, out));
    TEST_ASSERT_EQUAL_UINT8(in.seq, out.seq);
    TEST_ASSERT_EQUAL_UINT8(in.mode, out.mode);
    TEST_ASSERT_EQUAL(in.brewing, out.brewing);
    TEST_ASSERT_TRUE(in.tank == out.tank);
    TEST_ASSERT_TRUE(in.barista == out.barista);
}

void test_wire_layout_is_stable() {
    uint8_t buf[SIZE];
    encode(sample(), buf, sizeof(buf));
    const uint8_t expected[SIZE] = {0xFF, 0xFF, 'G', 'M', 1, 41, 1, 1, 10, 20, 30, 200, 0, 255, 128, 0, 77, 3};
    TEST_ASSERT_EQUAL_UINT8_ARRAY(expected, buf, SIZE);
}

void test_fits_in_legacy_advertisement() {
    // 31 byte limit: 3 byte flags field + 2 byte manufacturer-data header + payload.
    TEST_ASSERT_LESS_OR_EQUAL(31, 3 + 2 + SIZE);
}

void test_encode_rejects_small_buffer() {
    uint8_t buf[SIZE - 1];
    TEST_ASSERT_EQUAL(0, encode(sample(), buf, sizeof(buf)));
    TEST_ASSERT_EQUAL(0, encode(sample(), nullptr, SIZE));
}

void test_decode_rejects_bad_input() {
    uint8_t buf[SIZE];
    encode(sample(), buf, sizeof(buf));
    State out;
    TEST_ASSERT_FALSE(decode(buf, SIZE - 1, out));
    TEST_ASSERT_FALSE(decode(nullptr, SIZE, out));

    uint8_t bad[SIZE];
    for (size_t i = 0; i <= 4; ++i) { // company id, magic and version bytes
        for (size_t j = 0; j < SIZE; ++j)
            bad[j] = buf[j];
        bad[i] ^= 0x01;
        TEST_ASSERT_FALSE_MESSAGE(decode(bad, SIZE, out), "corrupt header accepted");
    }
}

void test_decode_tolerates_appended_fields() {
    uint8_t buf[SIZE + 4] = {};
    encode(sample(), buf, sizeof(buf));
    State out;
    TEST_ASSERT_TRUE(decode(buf, sizeof(buf), out));
    TEST_ASSERT_EQUAL_UINT8(1, out.mode);
}

void test_same_content_ignores_seq() {
    State a = sample();
    State b = sample();
    b.seq = 99;
    TEST_ASSERT_TRUE(a.sameContent(b));
    b.barista.g = 1;
    TEST_ASSERT_FALSE(a.sameContent(b));
    b = sample();
    b.brewing = false;
    TEST_ASSERT_FALSE(a.sameContent(b));
}

void test_default_light_is_warm_incandescent_orange() {
    const Light l = defaultLight();
    TEST_ASSERT_EQUAL_UINT8(0xFF, l.r);
    TEST_ASSERT_EQUAL_UINT8(0x50, l.g);
    TEST_ASSERT_EQUAL_UINT8(0x00, l.b);
    TEST_ASSERT_EQUAL_UINT8(255, l.brightness);
    TEST_ASSERT_EQUAL_UINT8(EFFECT_SOLID, l.effect);
}

void test_preview_flag_round_trips_and_counts_as_change() {
    State in = sample();
    in.preview = true;
    uint8_t buf[SIZE];
    encode(in, buf, sizeof(buf));
    TEST_ASSERT_EQUAL_UINT8(FLAG_BREWING | FLAG_PREVIEW, buf[7]);
    State out;
    TEST_ASSERT_TRUE(decode(buf, SIZE, out));
    TEST_ASSERT_TRUE(out.preview);
    TEST_ASSERT_FALSE(in.sameContent(sample()));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_round_trip);
    RUN_TEST(test_wire_layout_is_stable);
    RUN_TEST(test_fits_in_legacy_advertisement);
    RUN_TEST(test_encode_rejects_small_buffer);
    RUN_TEST(test_decode_rejects_bad_input);
    RUN_TEST(test_decode_tolerates_appended_fields);
    RUN_TEST(test_same_content_ignores_seq);
    RUN_TEST(test_default_light_is_warm_incandescent_orange);
    RUN_TEST(test_preview_flag_round_trips_and_counts_as_change);
    return UNITY_END();
}
