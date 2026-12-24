#pragma once
#include <atomic>
// While one of these lives, every allocation, release or lock of this thread is counted.
struct AudioThreadScope
{
    AudioThreadScope();
    ~AudioThreadScope();
    static int violations(); // since the start of the program
    static void onPurpose (int n); // a test that made some to see them counted takes them back
    static std::atomic<int>& madeLate(); // among them, what was made on first use: seen once per program, so the end of the tests looks at it (Linux)
};
