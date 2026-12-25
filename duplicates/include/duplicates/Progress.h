#pragma once

#include <core/utils/StopWatch.h>

#include <functional>
#include <ostream>
#include <string_view>

namespace tools::dups {

class Progress
{
    /// ANSI escape code, removes what is left of a longer previous line
    static constexpr std::string_view ERASE_TO_LINE_END = "\x1b[K";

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
                cb(*os_);
                *os_ << ERASE_TO_LINE_END << '\r';
                os_->flush();
            }
            sw_.restart();
        }
    }

    /// Erases the status line, so that it doesn't mix with what is printed next.
    void clear()
    {
        if (os_)
        {
            *os_ << ERASE_TO_LINE_END;
            os_->flush();
        }
    }

private:
    StopWatch sw_;
    std::ostream* os_ {nullptr};
    std::chrono::milliseconds freq_ {};
};

} // namespace tools::dups
