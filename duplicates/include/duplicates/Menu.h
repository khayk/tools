#pragma once

#include <cstdint>
#include <string>
#include <functional>
#include <vector>
#include <memory>
#include <iosfwd>

namespace tools::dups {

enum class Navigation : uint8_t
{
    Done,
    Continue,
    Back,
    Quit
};

class UserIO;

using Matcher = std::function<bool(const std::string&)>;
using Action = std::function<Navigation(UserIO&)>;

class MenuEntry
{
    std::string title_;
    Matcher matcher_;
    Action action_;

public:
    MenuEntry(std::string_view title, Matcher matcher, Action action);

    const std::string& getTitle() const noexcept;
    const Matcher& matcher() const noexcept;
    Action& action() noexcept;
};

using MenuPtr = std::unique_ptr<MenuEntry>;


class Menu
{
    using Children = std::vector<MenuPtr>;
    Children children_;
    std::string title_;
    std::string text_;

public:
    /// The text is displayed between the title and the options
    explicit Menu(std::string_view title, std::string text = {});

    const std::string& getTitle() const noexcept;
    const std::string& getText() const noexcept;
    Children& children() noexcept;
    const Children& children() const noexcept;

    void add(std::string_view title, Matcher matcher, Action action);
};


class UserIO
{
    std::string prompt_;

public:
    UserIO() = default;
    virtual ~UserIO() = default;

    virtual Navigation run(Menu& m, bool isChild = true);

    const std::string& currentPrompt() const noexcept;

private:
    virtual void printOptions(const Menu& m, bool isChild) = 0;
    virtual std::string prompt() = 0;
    virtual void invalidInput() = 0;
};


class StreamIO : public UserIO
{
    std::ostream& out_;
    std::istream& in_;
    bool isTerminal_;

public:
    /// A terminal gets colors
    StreamIO(std::ostream& out, std::istream& in, bool isTerminal = false);
    std::ostream& out();

    /**
     * @brief Prints the title inside a line, which separates it from the output above
     */
    void printTitle(std::string_view title);

protected:
    void printOptions(const Menu& m, bool isChild) override;
    void invalidInput() override;
    std::string prompt() override;
};


struct Matchers
{
    static Matcher Range(int min, int max);
    static Matcher Key(char c);
};

} // namespace tools::dups
