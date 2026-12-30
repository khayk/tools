#include <duplicates/PathList.h>

#include <algorithm>
#include <iterator>

namespace tools::dups {

PathsImpl::PathsImpl(const PathsVec& paths)
{
    add(paths);
}

PathsImpl::PathsImpl(PathsSet paths) noexcept
    : paths_(std::move(paths))
{
}

bool PathsImpl::contains(const fs::path& path) const
{
    return paths_.contains(path);
}

bool PathsImpl::empty() const noexcept
{
    return paths_.empty();
}

size_t PathsImpl::size() const noexcept
{
    return paths_.size();
}

const PathsSet& PathsImpl::paths() const
{
    return paths_;
}

void PathsImpl::add(const fs::path& path)
{
    add(PathsVec {path});
}

void PathsImpl::add(const PathsVec& paths)
{
    std::ranges::copy(paths, std::inserter(paths_, paths_.end()));
    onChange_(paths, true);
}

void PathsImpl::remove(const fs::path& path)
{
    paths_.erase(path);
    onChange_({path}, false);
}

void PathsImpl::onChange(ChangeCb cb)
{
    onChange_ = std::move(cb);
}

} // namespace tools::dups
