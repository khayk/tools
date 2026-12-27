#include <core/utils/Trash.h>

#import <Foundation/Foundation.h>

#include <stdexcept>
#include <string>

namespace core::file {

bool isTrashSupported() noexcept
{
    return true;
}

fs::path moveToTrash(const fs::path& file)
{
    std::string reason;

    @autoreleasepool
    {
        NSURL* url = [NSURL fileURLWithFileSystemRepresentation:file.c_str()
                                                    isDirectory:NO
                                                  relativeToURL:nil];
        NSURL* trashed = nil;
        NSError* error = nil;

        if (url == nil)
        {
            // Passing it on would raise an NSException, which isn't a std::exception
            reason = "Invalid path";
        }
        else if ([[NSFileManager defaultManager] trashItemAtURL:url
                                               resultingItemURL:&trashed
                                                          error:&error])
        {
            if (const char* path = trashed.fileSystemRepresentation)
            {
                return {path};
            }
            reason = "The file is in the trash, but its new location is unknown";
        }
        else
        {
            const char* description = error.localizedDescription.UTF8String;
            reason = description ? description : "Unknown error";
        }
    }

    // Not thrown inside, an exception would leave the pool without emptying it
    throw std::runtime_error(reason);
}

} // namespace core::file
