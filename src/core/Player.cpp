#include "Player.h"

namespace yosegi
{
void Player::render (float* L, float* R, int n, Engine::Input in)
{
    const float step = (float) (1 / (0.004 * engine.sr)), lv = level; const bool live = monitoring; bounds.get (now); const auto b = now;
    for (int at = 0; at < n;)
    {
        const bool leaving = target >= 0 || ! wantPlay;
        if (rolling && leaving && fade <= 0) { rolling = false; pos = position.load(); }
        if (! rolling)
        {
            if (const auto t = target.exchange (-1); t >= 0) pos = t;
            if (wantPlay) { if (! live) engine.reset(); rolling = true; fade = 0; }
        }
        const int64 here = pos; const bool looping = b.loop && rolling && here < b.loopEnd; int m = std::min (n - at, kBlock); if (looping) m = (int) std::min<int64> (m, b.loopEnd - here); const int64 stopAt = b.until >= 0 ? b.until + engine.latency() : -1; if (rolling && stopAt > here) m = (int) std::min<int64> (m, stopAt - here);
        const float* shifted[64]; auto part = in; part.channels = shifted; part.count = std::min (in.count, 64); part.midiBase += at; part.looping = b.loop != 0; part.loopStart = b.loopStart; part.loopEnd = b.loopEnd; for (int c = 0; c < part.count; ++c) shifted[c] = in.channels[c] + at;
        if (rolling || live) engine.process (here, m, L + at, R + at, rolling, part); else { engine.rest(); std::fill_n (L + at, m, 0.f); std::fill_n (R + at, m, 0.f); }
        const float goal = rolling ? (leaving ? 0.f : 1.f) : live ? 1.f : 0.f;
        for (int i = at; i < at + m; ++i) { fade = goal > fade ? std::min (goal, fade + step) : std::max (goal, fade - step); L[i] *= fade * lv; R[i] *= fade * lv; }
        if (rolling)
        {
            const int64 from = b.loopStart, to = b.loopEnd, next = looping && here + m >= to ? from : here + m; pos = next; int64 now = next - engine.latency();
            // Just after wrapping, what is heard still comes from the end of the loop.
            if (b.loop && now < from && position >= from && next >= from) now += to - from;
            if (target < 0) position = std::max<int64> (0, now);
            // Somebody who jumps in this very moment is not taken back.
            if (int64 none = -1; stopAt >= 0 && next >= stopAt && wantPlay && target.compare_exchange_strong (none, std::max<int64> (0, b.back))) { wantPlay = false; position = std::max<int64> (0, b.back); }
        }
        at += m;
    }
}
} // namespace yosegi
