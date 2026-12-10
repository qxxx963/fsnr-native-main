// Resolve the actual iOS data sandbox, independent of the app bundle path.
#import <Foundation/Foundation.h>
#include <string.h>

// Returns a malloc-owned UTF-8 path; the C++ caller frees it.
char* fsnr_ios_documents_path(void) {
    @autoreleasepool {
        NSURL* url = [[[NSFileManager defaultManager]
            URLsForDirectory:NSDocumentDirectory inDomains:NSUserDomainMask] firstObject];
        const char* path = [[url path] fileSystemRepresentation];
        return path && path[0] ? strdup(path) : NULL;
    }
}
