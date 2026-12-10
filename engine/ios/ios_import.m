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
    gImportError = [message copy] ?: @"未知导入错误";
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
                    message:@"请选择《Fate/hollow ataraxia REMASTERED》Steam 游戏文件夹，需包含 hollow-win64vc14-release.exe、boot.dat、smashboot.dat。资源将复制到本应用的 fha 文件夹。此版本仅检测资源，暂不能运行剧情。"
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
    return strdup(message ? message : "未知导入错误");
}

void fsnr_ios_pump_runloop(void) {
    @autoreleasepool {
        CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.02, true);
    }
}


// v0.4: share a single ZIP containing only the two generated diagnostics.
// The C++ caller pumps SDL / CFRunLoop until the activity controller completes.
static atomic_int gReportShareStatus = ATOMIC_VAR_INIT(0);
static __strong NSString *gReportShareError = nil;

static void FHAReportShareFail(NSString *message) {
    gReportShareError = [message copy] ?: @"无法分享检测报告";
    atomic_store_explicit(&gReportShareStatus, -2, memory_order_release);
}

static void FHAReportSharePresent(NSURL *url, int attempt) {
    UIViewController *presenter = FSNRTopViewController();
    // SDL's previous alert may still be animating out. Retry briefly on the
    // main queue instead of presenting over a disappearing controller.
    if (!presenter || !presenter.viewIfLoaded.window ||
        presenter.isBeingDismissed || presenter.isBeingPresented ||
        [presenter isKindOfClass:[UIAlertController class]]) {
        if (attempt >= 20) { FHAReportShareFail(@"无法找到可用的应用窗口"); return; }
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(0.15*NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
            FHAReportSharePresent(url, attempt+1);
        });
        return;
    }
    UIActivityViewController *activity = [[UIActivityViewController alloc]
        initWithActivityItems:@[url] applicationActivities:nil];
    UIPopoverPresentationController *popover = activity.popoverPresentationController;
    if (popover) {
        popover.sourceView = presenter.view;
        CGRect bounds = presenter.view.bounds;
        popover.sourceRect = CGRectMake(CGRectGetMidX(bounds), CGRectGetMidY(bounds), 1, 1);
        popover.permittedArrowDirections = 0;
    }
    activity.completionWithItemsHandler = ^(UIActivityType type, BOOL completed, NSArray *items, NSError *error) {
        // Let the system sheet dismiss before the caller presents its SDL alert again.
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(0.4*NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
            if (error) FHAReportShareFail(error.localizedDescription);
            else atomic_store_explicit(&gReportShareStatus, completed ? 1 : -1, memory_order_release);
        });
    };
    [presenter presentViewController:activity animated:YES completion:nil];
}

void fha_ios_begin_report_share(const char *path) {
    @autoreleasepool {
        NSString *filePath = path ? [NSString stringWithUTF8String:path] : nil;
        gReportShareError = nil;
        atomic_store_explicit(&gReportShareStatus, 0, memory_order_release);
        if (!filePath.length || ![[NSFileManager defaultManager] isReadableFileAtPath:filePath]) {
            FHAReportShareFail(@"找不到可导出的报告压缩包");
            return;
        }
        NSURL *url = [NSURL fileURLWithPath:filePath isDirectory:NO];
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(0.35*NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
            FHAReportSharePresent(url, 0);
        });
    }
}
int fha_ios_report_share_status(void) {
    return atomic_load_explicit(&gReportShareStatus, memory_order_acquire);
}
char *fha_ios_report_share_error(void) {
    const char *message = gReportShareError.UTF8String;
    return strdup(message ? message : "未知分享错误");
}
