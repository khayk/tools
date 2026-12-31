#pragma once

#include <duplicates/Ansi.h>
#include <core/utils/StopWatch.h>

#include <functional>
#include <ostream>

namespace tools::dups {

class Progress
{
public:
    using DisplayCb = std::function<void(std::ostream&)>;

    explicit Progress(std::ostream* os,
                      std::chrono::milliseconds freq = std::chrono::milliseconds(100))
        : sw_(true)
        , os_(os)
        , freq_ {freq}
    {
    }

    void setFrequency(std::chrono::milliseconds freq)
    {
        freq_ = freq;
    }

    void setStream(std::ostream* os)
    {
        os_ = os;
    }

    void update(const DisplayCb& cb)
    {
        if (sw_.elapsed() >= freq_)
        {
            if (os_)
            {
                // A line wider than the terminal is cut instead of wrapped, because
                // only a single line can be rewritten
                *os_ << ansi::WRAP_OFF;
                cb(*os_);
                // Erase what is left of a longer previous line
                *os_ << ansi::WRAP_ON << ansi::ERASE_TO_LINE_END << '\r';
                os_->flush();
            }
            sw_.restart();
        }
    }

    /// Displays the final state regardless of the frequency and leaves it on the
    /// screen, whatever is printed next starts on a new line.
    void finish(const DisplayCb& cb)
    {
        if (os_)
        {
            cb(*os_);
            *os_ << ansi::ERASE_TO_LINE_END << '\n';
            os_->flush();
        }
        sw_.restart();
    }

private:
    StopWatch sw_;
    std::ostream* os_ {nullptr};
    std::chrono::milliseconds freq_ {};
};

} // namespace tools::dups
