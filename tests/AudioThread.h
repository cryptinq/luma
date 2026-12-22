#pragma once
// While one of these lives, every allocation, release or lock of this thread is counted.
struct AudioThreadScope
{
    AudioThreadScope();
    ~AudioThreadScope();
    static int violations(); // since the start of the program
};
