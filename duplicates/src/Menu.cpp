#include <core/utils/Number.h>
#include <duplicates/Menu.h>
#include <format>
#include <ostream>
#include <istream>
#include <regex>

namespace tools::dups {

MenuEntry::MenuEntry(std::string_view title, Matcher matcher, Action action)
    : title_(title)
    , matcher_(std::move(matcher))
    , action_(std::move(action))
{
}

const std::string& MenuEntry::getTitle() const noexcept
{
    return title_;
}

const Matcher& MenuEntry::matcher() const noexcept
{
    return matcher_;
}

Action& MenuEntry::action() noexcept
{
    return action_;
}

Menu::Menu(std::string_view title, std::string text)
    : title_(title)
    , text_(std::move(text))
{
}

const std::string& Menu::getTitle() const noexcept
{
    return title_;
}

const std::string& Menu::getText() const noexcept
{
    return text_;
}

Menu::Children& Menu::children() noexcept
{
    return children_;
}

const Menu::Children& Menu::children() const noexcept
{
    return children_;
}

void Menu::add(std::string_view title, Matcher matcher, Action action)
{
    children_.push_back(
        std::make_unique<MenuEntry>(title, std::move(matcher), std::move(action)));
}


Navigation UserIO::run(Menu& m, bool isChild)
{
    while (true)
    {
        printOptions(m, isChild);
        prompt_ = prompt();

        if (prompt_.empty())
        {
            return Navigation::Quit;
        }

        if (isChild && (prompt_ == "b" || prompt_ == "B"))
        {
            return Navigation::Continue;
        }

        if (prompt_ == "q" || prompt_ == "Q")
        {
            return Navigation::Quit;
        }

        bool handled = false;
        for (auto& child : m.children())
        {
            Navigation result = Navigation::Continue;

            if (child->matcher()(prompt_))
            {
                result = child->action()(*this);
                handled = true;
            }

            if (result == Navigation::Quit || result == Navigation::Done)
            {
                return result;
            }

            if (result == Navigation::Back)
            {
                return Navigation::Continue;
            }
        }

        if (!handled)
        {
            invalidInput();
        }
    }

    return Navigation::Continue;
}

const std::string& UserIO::currentPrompt() const noexcept
{
    return prompt_;
}


StreamIO::StreamIO(std::ostream& out, std::istream& in, bool isTerminal)
    : out_(out)
    , in_(in)
    , isTerminal_(isTerminal)
{
}

std::ostream& StreamIO::out()
{
    return out_;
}

void StreamIO::printOptions(const Menu& m, bool isChild)
{
    std::string title = m.getTitle();
    std::string text = m.getText().empty() ? "\n" : "\n" + m.getText() + "\n";

    for (const auto& child : m.children())
    {
        // The numbers to choose from are explained by the text
        if (!child->getTitle().empty())
        {
            text += std::format("  {}\n", child->getTitle());
        }
    }

    if (isChild)
    {
        text += "  (b)  Back\n";
    }

    text += "  (q)  Quit\n";

    if (isTerminal_)
    {
        static const std::regex key(R"((\n *)(\(\w+\)))");
        static const std::regex details(R"(\n([^ \n].*))");

        title = std::format("\x1b[1m{}\x1b[0m", title);                 // bold
        text = std::regex_replace(text, key, "$1\x1b[36m$2\x1b[0m");    // cyan
        text = std::regex_replace(text, details, "\n\x1b[2m$1\x1b[0m"); // dim
        out_ << "\r\x1b[K"; // The cursor may be on an unfinished progress line
    }

    out_ << std::format("\n{}\n{}\n", title, text);
}

void StreamIO::invalidInput()
{
    out_ << "Invalid input.\n";
}

std::string StreamIO::prompt()
{
    std::string input;

    while (in_ && input.empty())
    {
        out_ << "Choice: ";
        std::getline(in_, input);
    }

    // Clear after the answer, not before the question. This way whatever is printed in
    // between, such as an error, stays visible above the next question.
    if (isTerminal_)
    {
        out_ << "\x1b[H\x1b[J";
    }

    return input;
}

Matcher Matchers::Range(int min, int max)
{
    return [min, max](const std::string& s) {
        // Otherwise "1i" is taken as 1
        if (s.find_first_not_of("0123456789") != std::string::npos)
        {
            return false;
        }

        int def {max + 1};
        auto val = core::num::s2num(s, def);
        return val >= min && val <= max;
    };
}

Matcher Matchers::Key(char c)
{
    return [c](const std::string& s) {
        return s.length() == 1 && std::tolower(s[0]) == std::tolower(c);
    };
}

} // namespace tools::dups
