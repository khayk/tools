#pragma once

#include <unordered_set>
#include <filesystem>
#include <functional>
#include <vector>

namespace fs = std::filesystem;

namespace tools::dups {

using PathsVec = std::vector<fs::path>;
using PathsSet = std::unordered_set<fs::path>;

class PathsImpl
{
public:
    using ChangeCb = std::function<void(const PathsVec& paths, bool added)>;

private:
    PathsSet paths_;
    ChangeCb onChange_ = [](const PathsVec&, bool) {};

public:
    PathsImpl() = default;
    PathsImpl(const PathsVec& paths);
    PathsImpl(PathsSet paths) noexcept;

    const PathsSet& paths() const;

    bool contains(const fs::path& path) const;

    bool empty() const noexcept;

    size_t size() const noexcept;

    void add(const fs::path& path);

    void add(const PathsVec& paths);

    void remove(const fs::path& path);

    /**
     * @brief Set the callback which gets the paths added or removed
     */
    void onChange(ChangeCb cb);
};


template <auto EnumPurpose>
class Paths : public PathsImpl
{
    static_assert(std::is_enum_v<decltype(EnumPurpose)>,
                  "StrongType must be instantiated with scoped enum (enum class)");

public:
    Paths() = default;
    Paths(const PathsVec& paths)
        : PathsImpl(paths)
    {
    }
    Paths(const PathsSet& paths)
        : PathsImpl(paths)
    {
    }
};

} // namespace tools::dups
