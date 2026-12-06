// Tests for ProgressCalculator / SmoothValue, ported from yt_dlp/utils/progress.py
// semantics (no Python-side unit test exists; these pin the Python behaviour).
#include "test_common.hpp"
#include "../src/progress.hpp"
#include <chrono>
#include <thread>
using namespace ytdlp;

int main() {
    // SmoothValue: exact smoothing math
    {
        SmoothValue s(0.0, 0.7);
        CHECK(s.value().value() == 0.0);
        s.set(10.0);
        CHECK_NEAR(*s.value(), 10.0, 1e-12);
        CHECK_NEAR(*s.smooth(), 0.3*10.0 + 0.7*0.0, 1e-12); // (1-0.7)*10 + 0.7*0
        s.set(20.0);
        CHECK_NEAR(*s.smooth(), 0.3*20.0 + 0.7*3.0, 1e-12);
        s.reset();
        CHECK(*s.value() == 0.0 && *s.smooth() == 0.0);
    }
    {
        // None initial: first set seeds smooth
        SmoothValue s(std::nullopt, 0.9);
        CHECK(!s.value().has_value());
        s.set(5.0);
        CHECK_NEAR(*s.smooth(), 5.0, 1e-12);
        s.set(15.0);
        CHECK_NEAR(*s.smooth(), 0.1*15.0 + 0.9*5.0, 1e-12);
        s.reset();
        CHECK(!s.value().has_value() && !s.smooth().has_value());
    }
    // ProgressCalculator basics
    {
        ProgressCalculator p(100);
        CHECK_EQ(p.downloaded(), 100);
        CHECK_EQ(*p.total(), 0); // Python: _total starts 0
        p.set_total(50); // clamps to downloaded
        CHECK_EQ(*p.total(), 100);
        p.set_total(1000);
        CHECK_EQ(*p.total(), 1000);
        p.set_total(std::nullopt);
        CHECK(!p.total().has_value());
        p.update(std::nullopt); CHECK_EQ(p.downloaded(), 100);
        p.update(0); CHECK_EQ(p.downloaded(), 100);
        p.update(10); CHECK_EQ(p.downloaded(), 110); // first update for this thread: delta 10-0
        p.update(25); CHECK_EQ(p.downloaded(), 125); // delta 25-10=15
        p.thread_reset();
        p.update(5); CHECK_EQ(p.downloaded(), 130); // after reset delta is 5-0
        CHECK(p.elapsed() >= 0.0);
    }
    // Per-thread deltas are independent
    {
        ProgressCalculator p(0);
        p.update(10);
        std::thread t([&]{ p.update(7); });
        t.join();
        CHECK_EQ(p.downloaded(), 17);
    }
    // Speed / ETA become positive after sampling window passes
    {
        ProgressCalculator p(0);
        p.set_total(100000);
        p.update(1000);
        std::this_thread::sleep_for(std::chrono::milliseconds(80));
        p.update(11000); // delta 10000 in ~80ms
        // need elapsed > GRACE_PERIOD (1s) for ETA; speed should be set already
        CHECK(p.speed().value().has_value());
        if (p.speed().value()) CHECK(*p.speed().value() > 0);
        std::this_thread::sleep_for(std::chrono::milliseconds(1100));
        p.update(21000);
        CHECK(p.speed().value().has_value() && *p.speed().value() > 0);
        // ETA is a smoothed value; after grace period it should be set (not None)
        CHECK(p.eta().value().has_value());
        if (p.eta().value()) CHECK(*p.eta().value() >= 0);
    }
    return test_finish("progress");
}
