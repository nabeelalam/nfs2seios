// SPDX-License-Identifier: MIT
#import "DiagnosticRecorder.h"
#include "ResidentMemory.h"
#import <QuartzCore/QuartzCore.h>
#include "DiagnosticSession.h"
#include "MainWaitTiming.h"
#include "EngineThreadMetrics.h"
#include "MainThreadBridge.h"
#include "FramePresentation.h"
#include "HdAtlas.h"
#include <SDL3/SDL.h>
#include <atomic>
#include <cstdio>
#include <fcntl.h>
#include <unistd.h>
#include <sys/resource.h>
extern "C" uint64_t nfs_monitor_foreground_pumps();

@interface NFSDiagnosticRecorder : NSObject {
    FILE *_file;
    std::atomic<unsigned> _pending;
    std::atomic<bool> _failed;
    nfs::DiagnosticSessionLimit _limit;
    nfs::SystemCpuLoadWindow _cores;
    nfs::TransformTrialInterval _transformTrial;
    uint64_t _start,_previous,_frameEpoch,_frameDrops,_foregroundPumps;
    NfsFrameContentTotals _frameContent;
    double _processCPU;
    nfs::DiagnosticDisplayWindow _display;
    int64_t _mainCPU;
    BOOL _powerKnown,_power;
}
@property(nonatomic) BOOL recording;
@property(nonatomic) BOOL finishing;
@property(nonatomic,weak) UIWindow *host;
@property(nonatomic,strong) NSURL *lastURL;
@property(nonatomic,strong) NSTimer *timer;
@property(nonatomic,strong) CADisplayLink *displayLink;
@property(nonatomic,strong) dispatch_queue_t writer;
@property(nonatomic) UIBackgroundTaskIdentifier backgroundTask;
- (void)start:(UIWindow *)host;
- (void)stop:(NSString *)reason notify:(BOOL)notify;
- (void)tick;
- (void)observeDisplay:(CADisplayLink *)link;
- (BOOL)append:(const std::string &)line;
- (void)share:(UIWindow *)host;
@end

static UIViewController *recording_presenter(UIWindow *host){
    UIViewController *presenter=host.rootViewController;
    while(presenter.presentedViewController)presenter=presenter.presentedViewController;
    return presenter;
}
static NSURL *recording_folder(){
    NSURL *documents=[NSFileManager.defaultManager URLsForDirectory:NSDocumentDirectory inDomains:NSUserDomainMask].firstObject;
    return documents?[documents URLByAppendingPathComponent:@"Diagnostics" isDirectory:YES]:nil;
}
@implementation NFSDiagnosticRecorder
- (instancetype)init {
    self=[super init];if(self){
        _pending.store(0);_failed.store(false);_mainCPU=-1;_processCPU=-1;
        self.writer=dispatch_queue_create("game.diagnostic-writer",dispatch_queue_attr_make_with_qos_class(DISPATCH_QUEUE_SERIAL,QOS_CLASS_UTILITY,0));
        self.backgroundTask=UIBackgroundTaskInvalid;
        [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(background:) name:UIApplicationDidEnterBackgroundNotification object:nil];
        NSString *name=[NSUserDefaults.standardUserDefaults stringForKey:@"NFSLastDiagnosticLog"];
        if([name hasPrefix:@"NFSIISE-session-"] && [name.pathExtension isEqualToString:@"jsonl"] && [name isEqualToString:name.lastPathComponent] && name.length<128)
            self.lastURL=[recording_folder() URLByAppendingPathComponent:name];
    }return self;
}
- (void)message:(NSString *)title body:(NSString *)body share:(BOOL)share {
    UIViewController *presenter=recording_presenter(self.host);
    if(!presenter || [presenter isKindOfClass:UIAlertController.class])return;
    UIAlertController *alert=[UIAlertController alertControllerWithTitle:title message:body preferredStyle:UIAlertControllerStyleAlert];
    [alert addAction:[UIAlertAction actionWithTitle:@"OK" style:UIAlertActionStyleCancel handler:nil]];
    __weak UIAlertController *weakAlert=alert;
    if(share)[alert addAction:[UIAlertAction actionWithTitle:@"Share log" style:UIAlertActionStyleDefault handler:^(UIAlertAction *){
        [weakAlert dismissViewControllerAnimated:YES completion:^{[self share:self.host];}];
    }]];
    [presenter presentViewController:alert animated:YES completion:nil];
}
- (BOOL)append:(const std::string &)line {
    if(!_file || line.size()>8192 || _pending.load()>=8 || _failed.load())return NO;
    NSData *data=[NSData dataWithBytes:line.data() length:line.size()];FILE *file=_file;
    _pending.fetch_add(1);
    dispatch_async(self.writer,^{
        if(!self->_failed.load() && (std::fwrite(data.bytes,1,data.length,file)!=data.length || std::fflush(file)!=0))self->_failed.store(true);
        self->_pending.fetch_sub(1);
    });return YES;
}
- (void)start:(UIWindow *)host {
    if(self.recording || self.finishing)return;self.host=host;
    NSURL *folder=recording_folder();
    if(!folder || ![NSFileManager.defaultManager createDirectoryAtURL:folder withIntermediateDirectories:YES attributes:nil error:nil]){
        [self message:@"Recording unavailable" body:@"Could not create the Diagnostics folder. Check available storage." share:NO];return;
    }
    NSDateFormatter *format=[[NSDateFormatter alloc] init];format.locale=[[NSLocale alloc] initWithLocaleIdentifier:@"en_US_POSIX"];
    format.timeZone=[NSTimeZone timeZoneForSecondsFromGMT:0];format.dateFormat=@"yyyyMMdd-HHmmss";
    NSString *name=[NSString stringWithFormat:@"NFSIISE-session-%@-%@.jsonl",[format stringFromDate:NSDate.date],[NSUUID.UUID.UUIDString substringToIndex:8]];
    NSURL *url=[folder URLByAppendingPathComponent:name];
    const int fd=open(url.fileSystemRepresentation,O_WRONLY|O_CREAT|O_EXCL,0600);
    if(fd<0){[self message:@"Recording unavailable" body:@"Could not open a new log. Check available storage." share:NO];return;}
    _file=fdopen(fd,"w");if(!_file){close(fd);[self message:@"Recording unavailable" body:@"Could not open a new log." share:NO];return;}
    _failed.store(false);_pending.store(0);_limit=nfs::DiagnosticSessionLimit{};_cores.reset();_powerKnown=NO;_transformTrial={};
    _start=SDL_GetTicksNS();_previous=0;_mainCPU=-1;_processCPU=-1;
    self.lastURL=url;[NSUserDefaults.standardUserDefaults setObject:name forKey:@"NFSLastDiagnosticLog"];
    nfs::take_renderer_timing();
    nfs::set_renderer_timing_capture(true);
    nfs::set_main_wait_capture(true);
    nfs_frame_timing_capture(1);
    const auto frame=nfs_frame_timing_snapshot();
    _frameEpoch=frame.window_epoch;_frameDrops=frame.dropped_total;
    _frameContent=nfs_frame_content_totals();
    self.recording=YES;nfs_sync_diagnostic_capture();nfs_reset_engine_metrics();
    const unsigned build=[[NSBundle.mainBundle objectForInfoDictionaryKey:@"CFBundleVersion"] intValue];
#ifdef NFS_DIAGNOSTIC_SOURCE
    const auto header=nfs::diagnostic_header(build,NFS_DIAGNOSTIC_SOURCE,_start);
#else
    const auto header=nfs::diagnostic_header(build,{},_start);
#endif
    if(![self append:header]){[self stop:@"write_error" notify:YES];return;}
    _display={};
    self.displayLink=[CADisplayLink displayLinkWithTarget:self selector:@selector(observeDisplay:)];
    [self.displayLink addToRunLoop:NSRunLoop.mainRunLoop forMode:NSRunLoopCommonModes];
    self.timer=[NSTimer timerWithTimeInterval:1 repeats:YES block:^(NSTimer *){[self tick];}];
    self.timer.tolerance=0.1;[NSRunLoop.mainRunLoop addTimer:self.timer forMode:NSRunLoopCommonModes];
    [self tick];
}
- (void)observeDisplay:(CADisplayLink *)link {
    _display.observe(link.timestamp,link.targetTimestamp,CACurrentMediaTime());
}
- (void)tick {
    if(!self.recording)return;
    if(_failed.load()){[self stop:@"write_error" notify:YES];return;}
    const uint64_t now=SDL_GetTicksNS();const double elapsed=now>=_start?double(now-_start)/1e9:-1;
    if(_limit.expired(elapsed)){[self stop:@"time_limit" notify:YES];return;}
    if(!_limit.accept(elapsed))return;
    nfs::DiagnosticSample sample;sample.elapsed=elapsed;
    if(_previous && now>_previous)sample.interval=double(now-_previous)/1e9;
    sample.low_power=NSProcessInfo.processInfo.lowPowerModeEnabled;
    const bool powerChanged=_powerKnown && _power!=sample.low_power;
    if(powerChanged){_cores.reset();nfs_reset_engine_metrics();}
    if(self.displayLink && sample.interval>0 && !powerChanged){
        sample.display_link_callbacks=_display.callbacks;
        if(_display.callbacks){
            sample.display_link_target_ms=1000*_display.target_seconds/_display.callbacks;
            sample.display_link_late_callbacks=_display.late_callbacks;
            sample.display_link_max_late_ms=_display.max_late_ms;
            sample.display_link_targets_over_20ms=_display.target_over_20ms;
        }
    }
    _display={};
    const auto pumps=nfs_monitor_foreground_pumps();
    if(sample.interval>0 && !powerChanged && pumps>=_foregroundPumps)
        sample.foreground_event_pumps=double(pumps-_foregroundPumps);
    _foregroundPumps=pumps;
    const auto waits=nfs::take_main_wait_timing();
    if(sample.interval>0 && !powerChanged){sample.main_wait_valid=true;sample.main_wait=waits;}
    const auto render=nfs::take_renderer_timing();
    if(sample.interval>0 && !powerChanged){
        sample.race_swap_async_callbacks=double(render.race_swap_async_callbacks);
        sample.renderer_calls=double(render.calls);
        sample.renderer_queue_ms=double(render.queue_ns)/1e6;
        sample.renderer_execution_ms=double(render.execution_ns)/1e6;
        sample.renderer_execution_max_ms=double(render.execution_max_ns)/1e6;
        sample.renderer_queue_max_ms=double(render.queue_max_ns)/1e6;
        if(render.race_texture_slots>=0){
            sample.race_texture_slots=render.race_texture_slots;
            sample.race_texture_batches=double(render.race_texture_batches);
        }
    }
    _powerKnown=YES;_power=sample.low_power;
    const auto frame=nfs_frame_timing_snapshot();
    nfs::record_fps_snapshot(sample,frame,now);
    nfs::record_frame_content(sample,nfs_frame_content_totals(),_frameContent,sample.interval>0 && !powerChanged);
    nfs::DiagnosticSwapIntervals intervals;
    NfsFrameTiming chunk[128];
    for(unsigned batch=0;batch<8;++batch){
        const unsigned count=nfs_frame_timing_drain_v2(chunk,128);
        for(unsigned i=0;i<count;++i)intervals.observe(chunk[i],_previous,now,frame.window_epoch);
        if(count<128)break;
    }
    if(sample.interval>0 && !powerChanged && frame.window_epoch==_frameEpoch && frame.dropped_total==_frameDrops){
        sample.swap_intervals=intervals.count;
        sample.swap_over_18ms=intervals.over_18ms;
        sample.swap_over_60fps_budget=intervals.over_60fps_budget;
        sample.swap_over_20ms=intervals.over_20ms;
        if(intervals.count)sample.swap_max_ms=double(intervals.longest_ns)/1e6;
        if(intervals.swap_calls){
            sample.swap_calls=intervals.swap_calls;
            sample.swap_call_total_ms=double(intervals.swap_total_ns)/1e6;
            sample.swap_call_max_ms=double(intervals.swap_longest_ns)/1e6;
        }
    }
    _frameEpoch=frame.window_epoch;_frameDrops=frame.dropped_total;
    sample.game_cpu_ms=nfs_engine_cpu_sample_timed(&sample.game_cpu_id,&sample.game_cpu_start_ns,&sample.game_cpu_end_ns);
    sample.logical_cores=unsigned(SDL_max(1,SDL_GetNumLogicalCPUCores()));
    struct rusage usage{};double process=-1;
    if(getrusage(RUSAGE_SELF,&usage)==0)process=usage.ru_utime.tv_sec+usage.ru_stime.tv_sec+(usage.ru_utime.tv_usec+usage.ru_stime.tv_usec)/1e6;
    const int64_t main=nfs::current_thread_cpu_ns();
    if(sample.interval>0 && !powerChanged){
        if(process>=0 && _processCPU>=0 && process>=_processCPU){sample.process_ms=(process-_processCPU)*1000;sample.app_cpu_percent=sample.process_ms/(sample.interval*10*sample.logical_cores);}
        if(main>=0 && _mainCPU>=0 && main>=_mainCPU)sample.main_ms=double(main-_mainCPU)/1e6;
    }
    _processCPU=process;_mainCPU=main;_previous=now;
    const double resident = nfs::resident_memory_mib();
    if (resident >= 0) sample.ram_mb = resident;
    UIDevice *device=UIDevice.currentDevice;const float battery=device.batteryLevel;
    sample.battery_percent=battery>=0 && battery<=1?battery*100:-1;
    sample.battery_state=int(device.batteryState);sample.brightness=self.host?self.host.screen.brightness:-1;
    sample.thermal=int(NSProcessInfo.processInfo.thermalState);sample.app_state=int(UIApplication.sharedApplication.applicationState);
    sample.width=nfs_render_width();sample.height=nfs_render_height();sample.frame_limit=nfs_frame_limit();
    sample.hd_timing=nfs_glide_hd_timing_mode();
    nfs::record_transform_trial(sample,nfs::transform_trial_control().snapshot(),_transformTrial);
    nfs::CpuLoadSnapshot ticks;if(nfs::read_system_cpu_ticks(ticks))sample.cores=_cores.observe(ticks);else _cores.reset();
    if(![self append:nfs::diagnostic_sample_json(sample)])[self stop:_failed.load()?@"write_error":@"writer_backlog" notify:YES];
}
- (void)background:(NSNotification *)notification {
    (void)notification;if(!self.recording)return;
    self.backgroundTask=[UIApplication.sharedApplication beginBackgroundTaskWithExpirationHandler:^{
        if(self.backgroundTask!=UIBackgroundTaskInvalid){[UIApplication.sharedApplication endBackgroundTask:self.backgroundTask];self.backgroundTask=UIBackgroundTaskInvalid;}
    }];[self stop:@"background" notify:NO];
}
- (void)stop:(NSString *)reason notify:(BOOL)notify {
    if(!self.recording)return;
    nfs_frame_timing_capture(0);
    nfs::set_renderer_timing_capture(false);
    nfs::set_main_wait_capture(false);
    self.recording=NO;self.finishing=YES;[self.timer invalidate];self.timer=nil;
    [self.displayLink invalidate];self.displayLink=nil;nfs_sync_diagnostic_capture();
    NSArray *reasons=@[@"manual",@"background",@"window_changed",@"time_limit",@"write_error",@"writer_backlog"];
    if(![reasons containsObject:reason])reason=@"stopped";
    const auto now=SDL_GetTicksNS();const double elapsed=now>=_start?double(now-_start)/1e9:0;
    const auto end=nfs::diagnostic_footer(reason.UTF8String,elapsed,_limit.count());
    NSData *data=[NSData dataWithBytes:end.data() length:end.size()];FILE *file=_file;_file=nullptr;
    dispatch_async(self.writer,^{
        bool failed=self->_failed.load();
        // A failed sample write can leave an unterminated JSON row. Keep it
        // at EOF so the reader can recover all earlier complete samples.
        if(!failed && (std::fwrite(data.bytes,1,data.length,file)!=data.length || std::fflush(file)!=0))failed=true;
        if(std::fclose(file)!=0)failed=true;
        dispatch_async(dispatch_get_main_queue(),^{
            self.finishing=NO;
            if(self.backgroundTask!=UIBackgroundTaskInvalid){[UIApplication.sharedApplication endBackgroundTask:self.backgroundTask];self.backgroundTask=UIBackgroundTaskInvalid;}
            if(notify)[self message:failed?@"Recording saved partially":@"Recording saved"
                body:[NSString stringWithFormat:@"%@\n\nFiles → On My iPad → NFS II SE → Diagnostics. Share this file and tell me the track, cars and game mode.%@",self.lastURL.lastPathComponent,failed?@" Some rows may be missing.":@""] share:YES];
        });
    });
}
- (void)share:(UIWindow *)host {
    self.host=host;if(self.finishing)return;
    if(!self.lastURL || ![NSFileManager.defaultManager fileExistsAtPath:self.lastURL.path]){
        [self message:@"No recording yet" body:@"Start and stop a session first." share:NO];return;
    }
    UIViewController *presenter=recording_presenter(host);if(!presenter || [presenter isKindOfClass:UIAlertController.class])return;
    UIActivityViewController *share=[[UIActivityViewController alloc] initWithActivityItems:@[self.lastURL] applicationActivities:nil];
    share.popoverPresentationController.sourceView=presenter.view;
    share.popoverPresentationController.sourceRect=CGRectMake(presenter.view.bounds.size.width/2,presenter.view.bounds.size.height/2,1,1);
    [presenter presentViewController:share animated:YES completion:nil];
}
@end
static NFSDiagnosticRecorder *recorder(){static NFSDiagnosticRecorder *instance=nil;if(!instance)instance=[[NFSDiagnosticRecorder alloc] init];return instance;}
extern "C" bool nfs_recording_active(){return recorder().recording;}
extern "C" bool nfs_recording_finishing(){return recorder().finishing;}
extern "C" void nfs_recording_start(UIWindow *host){[recorder() start:host];}
extern "C" void nfs_recording_stop(NSString *reason,bool notify){[recorder() stop:reason notify:notify];}
extern "C" void nfs_recording_share(UIWindow *host){[recorder() share:host];}
