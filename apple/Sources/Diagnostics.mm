#import "Diagnostics.h"

#import <mach/mach.h>
#import <os/proc.h>
#include <sys/utsname.h>

#include <atomic>

#include "engine/game/app/app_name.h"
#include "engine/render/run_log.h"

using namespace rage;

namespace {

NSString* const kOverlay = @"ShowMeasurements";
runlog::Previous previous_;
dispatch_source_t timer_;
dispatch_queue_t sampler_;

void onException(NSException* e) {
    static std::atomic<bool> told{false};
    if (told.exchange(true)) return;
    std::vector<uintptr_t> calls;
    for (NSNumber* a in e.callStackReturnAddresses) calls.push_back(uintptr_t(a.unsignedLongLongValue));
    runlog::exception(e.name.UTF8String ?: "NSException", e.reason.UTF8String ?: "", calls);
}

// The C++ runtime is asked before the handler above is, and may be all that the system leaves time for.
bool nameException() {
    @try {
        throw;
    } @catch (NSException* e) {
        onException(e);
        return true;
    } @catch (...) {
        return false;
    }
}

NSString* deviceModel() {
    if (NSString* simulated = NSProcessInfo.processInfo.environment[@"SIMULATOR_MODEL_IDENTIFIER"])
        return [simulated stringByAppendingString:@" (simulator)"];
    utsname u;
    return uname(&u) == 0 ? @(u.machine) : @"unknown device";  // such as "iPhone13,2"
}

}  // namespace

@implementation Diagnostics

+ (NSURL*)logFile {
    NSURL* documents = [NSFileManager.defaultManager URLsForDirectory:NSDocumentDirectory inDomains:NSUserDomainMask].firstObject;
    return [documents URLByAppendingPathComponent:@"Rage log.txt"];
}

+ (NSString*)version {
    NSDictionary* info = NSBundle.mainBundle.infoDictionary;
    return [NSString stringWithFormat:@"Version %@ (%@), %@", info[@"CFBundleShortVersionString"], info[@"CFBundleVersion"], info[@"RageBuilt"]];
}

+ (NSString*)about {
    NSProcessInfo* process = NSProcessInfo.processInfo;
    return [NSString stringWithFormat:@"%@, %@, iOS %@, %llu MB of memory", self.version, deviceModel(), process.operatingSystemVersionString,
                                      process.physicalMemory >> 20];
}

+ (void)start {
    NSFileManager* files = NSFileManager.defaultManager;
    NSURL* support = [files URLsForDirectory:NSApplicationSupportDirectory inDomains:NSUserDomainMask].firstObject;
    [files createDirectoryAtURL:support withIntermediateDirectories:YES attributes:nil error:nil];
    [files createDirectoryAtURL:self.logFile.URLByDeletingLastPathComponent withIntermediateDirectories:YES attributes:nil error:nil];
    runlog::Options o;
    o.logFile = self.logFile.fileSystemRepresentation;
    o.stateFile = [support URLByAppendingPathComponent:@"run.state"].fileSystemRepresentation;
    o.about = self.about.UTF8String;
    o.hide = NSHomeDirectory().UTF8String;
    o.other = nameException;
    runlog::open(o, previous_);
    NSSetUncaughtExceptionHandler(onException);

    // On a queue of its own, so that it goes on while the main thread is busy.
    sampler_ = dispatch_queue_create("diagnostics", dispatch_queue_attr_make_with_qos_class(nil, QOS_CLASS_USER_INITIATED, 0));
    timer_ = dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER, 0, 0, sampler_);
    dispatch_source_set_timer(timer_, DISPATCH_TIME_NOW, 100 * NSEC_PER_MSEC, 20 * NSEC_PER_MSEC);
    __block int count = 0;
    __block bool told = false;
    dispatch_source_set_event_handler(timer_, ^{
        const double stuck = runlog::sample([Diagnostics bytesInUse], [Diagnostics bytesFree]);
        if (stuck > 3 && !told) runlog::line("The main thread has not answered for %.0f seconds", stuck);
        if (stuck < 1 && told) runlog::line("The main thread answers again");
        told = stuck > 3 || (told && stuck >= 1);
        if (count++ % 5 == 0) dispatch_async(dispatch_get_main_queue(), ^{ runlog::beat(); });
    });
    dispatch_resume(timer_);
}

+ (NSString*)lastEnd {
    return previous_.end == runlog::End::FirstRun ? nil : [NSString stringWithUTF8String:previous_.text.c_str()] ?: @"It ended in a way that cannot be read.";
}
+ (BOOL)endedBadly {
    return previous_.bad();
}

+ (std::vector<std::string>)doingsThen {
    return previous_.bad() ? previous_.doings : std::vector<std::string>();
}

+ (NSString*)log {
    NSData* all = [NSData dataWithContentsOfURL:self.logFile];
    // Its older half may have been cut off in the middle of a letter.
    return all ? [NSString stringWithUTF8String:std::string(static_cast<const char*>(all.bytes), all.length).c_str()] ?: [[NSString alloc] initWithData:all encoding:NSISOLatin1StringEncoding] : nil;
}

+ (void)share:(NSString*)text from:(UIViewController*)controller source:(UIView*)source {
    NSURL* file = [[NSURL fileURLWithPath:NSTemporaryDirectory()] URLByAppendingPathComponent:[@(app::kAppName) stringByAppendingString:@" feedback.txt"]];
    if (![text writeToURL:file atomically:YES encoding:NSUTF8StringEncoding error:nil]) file = self.logFile;
    UIActivityViewController* share = [[UIActivityViewController alloc] initWithActivityItems:@[ file ] applicationActivities:nil];
    share.popoverPresentationController.sourceView = source;  // iPad
    share.popoverPresentationController.sourceRect = source.bounds;
    [controller presentViewController:share animated:YES completion:nil];
}

+ (size_t)bytesInUse {
    task_vm_info_data_t info;
    mach_msg_type_number_t count = TASK_VM_INFO_COUNT;
    if (task_info(mach_task_self(), TASK_VM_INFO, reinterpret_cast<task_info_t>(&info), &count) != KERN_SUCCESS) return 0;
    return size_t(info.phys_footprint);
}
+ (size_t)bytesFree {
    return size_t(os_proc_available_memory());
}

+ (BOOL)overlay {
    return [NSUserDefaults.standardUserDefaults boolForKey:kOverlay];
}
+ (void)setOverlay:(BOOL)on {
    [NSUserDefaults.standardUserDefaults setBool:on forKey:kOverlay];
}

+ (void)crashForTesting:(NSString*)how {
    if ([how isEqualToString:@"exception"]) [NSException raise:@"TestException" format:@"asked for by a test"];
    static volatile uintptr_t nowhere = 16;
    *reinterpret_cast<volatile int*>(nowhere) = 1;
}

@end
