#import <UIKit/UIKit.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#import <CoreFoundation/CoreFoundation.h>
#import <Foundation/Foundation.h>

#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>

static atomic_int gImportStatus = ATOMIC_VAR_INIT(0);
static __strong NSString *gImportDestination = nil;
static __strong NSString *gImportError = nil;

@class FSNRImportDelegate;
static __strong FSNRImportDelegate *gImportDelegate = nil;

static void FSNRSetImportError(NSString *message) {
    gImportError = [message copy] ?: @"Unknown import error";
    atomic_store_explicit(&gImportStatus, -2, memory_order_release);
}

static UIViewController *FSNRTopViewController(void) {
    UIWindow *keyWindow = nil;

    if (@available(iOS 13.0, *)) {
        for (UIScene *scene in UIApplication.sharedApplication.connectedScenes) {
            if (scene.activationState != UISceneActivationStateForegroundActive ||
                ![scene isKindOfClass:[UIWindowScene class]]) {
                continue;
            }
            UIWindowScene *windowScene = (UIWindowScene *)scene;
            for (UIWindow *window in windowScene.windows) {
                if (window.isKeyWindow) {
                    keyWindow = window;
                    break;
                }
            }
            if (keyWindow) break;
        }
    }

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
    if (!keyWindow) keyWindow = UIApplication.sharedApplication.keyWindow;
    if (!keyWindow) {
        for (UIWindow *window in UIApplication.sharedApplication.windows) {
            if (window.isKeyWindow) {
                keyWindow = window;
                break;
            }
        }
    }
#pragma clang diagnostic pop

    UIViewController *controller = keyWindow.rootViewController;
    while (controller.presentedViewController) {
        controller = controller.presentedViewController;
    }
    if ([controller isKindOfClass:[UINavigationController class]]) {
        controller = ((UINavigationController *)controller).visibleViewController;
    } else if ([controller isKindOfClass:[UITabBarController class]]) {
        controller = ((UITabBarController *)controller).selectedViewController;
    }
    return controller;
}

static BOOL FSNRIsDirectory(NSString *path) {
    BOOL isDirectory = NO;
    return [[NSFileManager defaultManager] fileExistsAtPath:path isDirectory:&isDirectory] && isDirectory;
}

static BOOL FSNRCopyOptionalItem(NSFileManager *manager,
                                NSString *sourceRoot,
                                NSString *relativePath,
                                NSString *stagingRoot,
                                NSError **error) {
    NSString *source = [sourceRoot stringByAppendingPathComponent:relativePath];
    if (![manager fileExistsAtPath:source]) return YES;

    NSString *destination = [stagingRoot stringByAppendingPathComponent:relativePath];
    NSString *parent = [destination stringByDeletingLastPathComponent];
    if (![manager createDirectoryAtPath:parent
            withIntermediateDirectories:YES attributes:nil error:error]) {
        return NO;
    }
    return [manager copyItemAtPath:source toPath:destination error:error];
}

static BOOL FSNRImportFolder(NSURL *folderURL, NSString *destination, NSString **message) {
    NSFileManager *manager = [NSFileManager defaultManager];
    NSString *sourceRoot = folderURL.path;
    if (!FSNRIsDirectory(sourceRoot)) {
        if (message) *message = @"请选择游戏数据文件夹，而不是单个文件。";
        return NO;
    }

    // The executable is read only as a local PE data file; it is never launched.
    NSArray<NSString *> *required = @[@"hollow-win64vc14-release.exe", @"boot.dat", @"smashboot.dat"];
    for (NSString *name in required) {
        BOOL isDirectory = NO;
        if (![manager fileExistsAtPath:[sourceRoot stringByAppendingPathComponent:name] isDirectory:&isDirectory] || isDirectory) {
            if (message) *message = [NSString stringWithFormat:@"缺少 %@。请选择 FHA REMASTERED Steam 游戏文件夹。", name];
            return NO;
        }
    }

    NSString *staging = [destination stringByAppendingString:@".importing"];
    NSString *backup = [destination stringByAppendingString:@".backup"];
    [manager removeItemAtPath:staging error:NULL];
    [manager removeItemAtPath:backup error:NULL];

    NSError *error = nil;
    if (![manager createDirectoryAtPath:staging
            withIntermediateDirectories:YES attributes:nil error:&error]) {
        if (message) *message = [NSString stringWithFormat:@"无法创建导入目录：%@", error.localizedDescription];
        return NO;
    }

    NSArray<NSString *> *rootFiles = @[
        @"hollow-win64vc14-release.exe", @"boot.dat", @"smashboot.dat", @"pldep.dat",
        @"pack00d.bin", @"pack00m.bin", @"pack01d.bin", @"pack10d.bin", @"pack11d.bin",
        @"pack12d.bin", @"pack13d.bin", @"mge00.bin", @"mge01.bin"
    ];
    for (NSString *relativePath in rootFiles) {
        error = nil;
        if (!FSNRCopyOptionalItem(manager, sourceRoot, relativePath, staging, &error)) {
            [manager removeItemAtPath:staging error:NULL];
            if (message) *message = [NSString stringWithFormat:@"复制 %@ 失败：%@", relativePath, error.localizedDescription];
            return NO;
        }
    }

    NSString *obbSource = [sourceRoot stringByAppendingPathComponent:@"obb"];
    if (FSNRIsDirectory(obbSource)) {
        error = nil;
        if (![manager copyItemAtPath:obbSource
                              toPath:[staging stringByAppendingPathComponent:@"obb"]
                               error:&error]) {
            [manager removeItemAtPath:staging error:NULL];
            if (message) *message = [NSString stringWithFormat:@"复制 obb 文件夹失败：%@", error.localizedDescription];
            return NO;
        }
    }

    // Validate required files before replacing any previously imported data.
    for (NSString *name in required) {
        if (![manager fileExistsAtPath:[staging stringByAppendingPathComponent:name]]) {
            [manager removeItemAtPath:staging error:NULL];
            if (message) *message = @"导入文件检查失败，原有数据没有被替换。";
            return NO;
        }
    }

    BOOL hadDestination = [manager fileExistsAtPath:destination];
    if (hadDestination && ![manager moveItemAtPath:destination toPath:backup error:&error]) {
        [manager removeItemAtPath:staging error:NULL];
        if (message) *message = [NSString stringWithFormat:@"无法备份旧游戏目录：%@", error.localizedDescription];
        return NO;
    }

    error = nil;
    if (![manager moveItemAtPath:staging toPath:destination error:&error]) {
        if (hadDestination) [manager moveItemAtPath:backup toPath:destination error:NULL];
        [manager removeItemAtPath:staging error:NULL];
        if (message) *message = [NSString stringWithFormat:@"无法完成导入：%@", error.localizedDescription];
        return NO;
    }

    if (hadDestination) [manager removeItemAtPath:backup error:NULL];
    return YES;
}

@interface FSNRImportDelegate : NSObject <UIDocumentPickerDelegate>
@end

@implementation FSNRImportDelegate

- (void)documentPicker:(UIDocumentPickerViewController *)controller
 didPickDocumentsAtURLs:(NSArray<NSURL *> *)urls {
    if (urls.count == 0) {
        atomic_store_explicit(&gImportStatus, -1, memory_order_release);
        return;
    }

    NSURL *sourceURL = urls.firstObject;
    BOOL hasSecurityScope = [sourceURL startAccessingSecurityScopedResource];

    // Copy large game folders off the UI thread. The C++ startup loop keeps
    // pumping the main run loop while the security-scoped copy is in progress.
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        NSString *message = nil;
        BOOL success = FSNRImportFolder(sourceURL, gImportDestination, &message);
        if (hasSecurityScope) [sourceURL stopAccessingSecurityScopedResource];

        dispatch_async(dispatch_get_main_queue(), ^{
            if (success) {
                atomic_store_explicit(&gImportStatus, 1, memory_order_release);
            } else {
                FSNRSetImportError(message ?: @"导入失败。");
            }
        });
    });
}

- (void)documentPickerWasCancelled:(UIDocumentPickerViewController *)controller {
    atomic_store_explicit(&gImportStatus, -1, memory_order_release);
}

@end

static void FSNRPresentFolderPicker(void) {
    UIViewController *presenter = FSNRTopViewController();
    if (!presenter) {
        FSNRSetImportError(@"无法找到应用窗口，请关闭应用后重新打开。");
        return;
    }

    UIDocumentPickerViewController *picker =
        [[UIDocumentPickerViewController alloc] initForOpeningContentTypes:@[UTTypeFolder]
                                                                     asCopy:NO];
    picker.delegate = gImportDelegate;
    picker.allowsMultipleSelection = NO;
    [presenter presentViewController:picker animated:YES completion:nil];
}

void fsnr_ios_begin_import(const char *destinationPath) {
    @autoreleasepool {
        gImportDestination = destinationPath
            ? [NSString stringWithUTF8String:destinationPath]
            : nil;
        gImportError = nil;
        atomic_store_explicit(&gImportStatus, 0, memory_order_release);
        gImportDelegate = [[FSNRImportDelegate alloc] init];

        dispatch_async(dispatch_get_main_queue(), ^{
            UIViewController *presenter = FSNRTopViewController();
            if (!presenter) {
                FSNRSetImportError(@"无法找到应用窗口，请关闭应用后重新打开。");
                return;
            }

            UIAlertController *alert =
                [UIAlertController alertControllerWithTitle:@"导入游戏数据"
                    message:@"请选择 FHA REMASTERED 文件夹，需包含 hollow-win64vc14-release.exe、boot.dat、smashboot.dat。将复制到 Documents/fha。此版本只验证资源，不运行剧情。"
                    preferredStyle:UIAlertControllerStyleAlert];

            [alert addAction:[UIAlertAction actionWithTitle:@"选择文件夹"
                style:UIAlertActionStyleDefault
                handler:^(__unused UIAlertAction *action) {
                    dispatch_async(dispatch_get_main_queue(), ^{
                        FSNRPresentFolderPicker();
                    });
                }]];

            [alert addAction:[UIAlertAction actionWithTitle:@"取消"
                style:UIAlertActionStyleCancel
                handler:^(__unused UIAlertAction *action) {
                    atomic_store_explicit(&gImportStatus, -1, memory_order_release);
                }]];

            [presenter presentViewController:alert animated:YES completion:nil];
        });
    }
}

int fsnr_ios_import_status(void) {
    return atomic_load_explicit(&gImportStatus, memory_order_acquire);
}

char *fsnr_ios_import_error(void) {
    const char *message = gImportError.UTF8String;
    return strdup(message ? message : "Unknown import error");
}

void fsnr_ios_pump_runloop(void) {
    @autoreleasepool {
        CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.02, true);
    }
}
