/*
 * BH1750 host test：只测纯逻辑 seam（raw → lux 换算）。
 * 不 mock I2C —— 那是系统边界，读时序的正确性交给 target 上电实测。
 */
#include "unity.h"
#include "bh1750.h"

TEST_CASE("BH1750 raw→lux 换算", "[bh1750]")
{
    /* 0 计数 → 0 lx（暗室/断电） */
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.0f, bh1750_raw_to_lux(0));

    /* 300 计数 → 250 lx（典型室内书桌照度，验证 /1.2 系数没写错） */
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 250.0f, bh1750_raw_to_lux(300));

    /* 满量程 65535 → 54612.5 lx（正午直射级别，验证上限不溢出） */
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 54612.5f, bh1750_raw_to_lux(65535));
}
