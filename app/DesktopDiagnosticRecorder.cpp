// SPDX-License-Identifier: MIT
#include "DesktopDiagnosticRecorder.h"
#include "MainThreadBridge.h"
#include "DiagnosticSession.h"
#include "EngineThreadMetrics.h"
#include "FramePresentation.h"
#include <SDL3/SDL.h>
#include <atomic>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <deque>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <utility>
#include <cerrno>
#include <fcntl.h>
#if defined(_WIN32)
#include <io.h>
#include <sys/stat.h>
#else
#include <unistd.h>
#include <time.h>
#endif
extern "C" int nfs_render_width();
namespace nfs {
std::string desktop_recording_option(int &argc,char **argv){
 std::string path;int out=1;
 for(int i=1;i<argc;++i){
  const std::string value=argv[i];
  if(value=="--record-session"){
   if(!path.empty() || i+1>=argc || !argv[i+1] || !argv[i+1][0] || std::strncmp(argv[i+1],"--",2)==0)throw std::invalid_argument("Invalid or duplicate recording option");
   path=argv[++i];
   if(path.size()<7 || path.substr(path.size()-6)!=".jsonl")throw std::invalid_argument("Recording output must be a new .jsonl file");
  }else if(value.compare(0,17,"--record-session=")==0)throw std::invalid_argument("Use --record-session followed by a new .jsonl file");
  else argv[out++]=argv[i];
 }
 argc=out;argv[out]=nullptr;return path;
}
namespace {
FILE *exclusive(const std::string&p){
#if defined(_WIN32)
 int fd=_open(p.c_str(),_O_WRONLY|_O_CREAT|_O_EXCL|_O_BINARY,_S_IREAD|_S_IWRITE);
 if(fd<0)return nullptr;FILE*f=_fdopen(fd,"wb");if(!f){_close(fd);std::remove(p.c_str());}
#else
 int fd=::open(p.c_str(),O_WRONLY|O_CREAT|O_EXCL,0600);
 if(fd<0)return nullptr;FILE*f=fdopen(fd,"wb");if(!f){::close(fd);std::remove(p.c_str());}
#endif
 return f;
}
double cpu_ns(bool main){
#if !defined(_WIN32) && defined(CLOCK_PROCESS_CPUTIME_ID) && defined(CLOCK_THREAD_CPUTIME_ID)
 timespec ts{};if(clock_gettime(main?CLOCK_THREAD_CPUTIME_ID:CLOCK_PROCESS_CPUTIME_ID,&ts)==0)return double(ts.tv_sec)*1e9+ts.tv_nsec;
#else
 (void)main;
#endif
 return -1;
}
const char *safe_reason(const char*p){
 for(const char*value:{"session_end","session_error","time_limit","sample_limit","frame_limit","byte_limit","writer_backlog","write_error"})if(p&&std::strcmp(p,value)==0)return value;
 return "session_end";
}
}
struct DesktopDiagnosticRecorder::Impl {
 struct Work {bool frames;std::string text;unsigned count;};
 Limits limits;FILE *samples=nullptr,*frames=nullptr,*meta=nullptr;
 std::thread writer;std::mutex mutex;std::condition_variable changed;std::deque<Work>queue;
 uint64_t queued_bytes=0,accepted_bytes=0,frame_rows=0,origin=0,last=0,next=0,start_drop=0,start_id=0,end_drop=0,end_id=0,start_epoch=0,end_epoch=0;
 unsigned sample_rows=0;std::atomic<unsigned long long>written_frames{0},written_samples{0};uint64_t discarded_frames=0;bool frames_closed=false;std::atomic<bool>write_error{false};
 bool closing=false,stopped=false;std::string reason="session_end";double process=-1,main=-1;uint64_t elapsed_end=0;
 explicit Impl(const std::string &path,Limits lim):limits(lim){
  if(path.size()<7||path.substr(path.size()-6)!=".jsonl"||!limits.samples||limits.samples>3600||!limits.frames||limits.frames>1000000||limits.bytes<8192||limits.bytes>128ull*1024*1024||limits.queue_bytes<1024||limits.queue_bytes>4ull*1024*1024)throw std::invalid_argument("Invalid diagnostic recording limits");
  const auto stem=path.substr(0,path.size()-6);const std::string paths[]={path,stem+".frames.csv",stem+".metadata.json"};FILE **handles[]={&samples,&frames,&meta};unsigned opened=0;
  try{for(;opened<3;++opened){*handles[opened]=exclusive(paths[opened]);if(!*handles[opened])throw std::runtime_error("Diagnostic output already exists or cannot be created");}
   // Old rows and cumulative counters belong to a previous capture, not this session.
   nfs_frame_timing_capture(0);NfsFrameTiming old[128];for(unsigned i=0;i<8&&nfs_frame_timing_drain_v2(old,128);++i){}
   const auto baseline=nfs_frame_timing_snapshot();start_drop=baseline.dropped_total;start_id=baseline.latest_frame_id;
   origin=SDL_GetTicksNS();last=origin;next=origin+1000000000ull;process=cpu_ns(false);main=cpu_ns(true);
   const auto header=diagnostic_header(0,{},origin);
   const std::string frame_header="frame_id,timestamp_ns,interval_ns,window_epoch,swap_call_ns\n";
   if(std::fwrite(header.data(),1,header.size(),samples)!=header.size() ||
      std::fwrite(frame_header.data(),1,frame_header.size(),frames)!=frame_header.size())
       throw std::runtime_error("Could not write diagnostic recording headers");
   accepted_bytes=header.size()+frame_header.size();
   writer=std::thread([this]{write_loop();});
   nfs_set_engine_metrics_capture(1);nfs_frame_timing_capture(1);
   take_renderer_timing();
   set_renderer_timing_capture(true);
   const auto captured=nfs_frame_timing_snapshot();
   start_epoch=swap_epoch=captured.window_epoch;
   swap_drops=captured.dropped_total;
  }catch(...){if(writer.joinable()){{std::lock_guard<std::mutex>lock(mutex);closing=true;}changed.notify_one();writer.join();}for(unsigned i=0;i<opened;++i){if(*handles[i])std::fclose(*handles[i]);std::remove(paths[i].c_str());}throw;}
 }
 bool put(bool is_frames,std::string text,unsigned count){
  std::lock_guard<std::mutex>lock(mutex);
  if(write_error.load())return false;
  if(text.size()>limits.bytes-4096-accepted_bytes){reason="byte_limit";return false;}
  if(text.size()>limits.queue_bytes-queued_bytes){reason="writer_backlog";return false;}
  accepted_bytes+=text.size();queued_bytes+=text.size();queue.push_back({is_frames,std::move(text),count});changed.notify_one();return true;
 }
 void write_loop() noexcept {
  try {
  for(;;){Work work;{std::unique_lock<std::mutex>lock(mutex);changed.wait(lock,[this]{return closing||!queue.empty();});if(queue.empty()&&closing)break;work=std::move(queue.front());queue.pop_front();queued_bytes-=work.text.size();}
   if(!write_error.load()){FILE*f=work.frames?frames:samples;if(std::fwrite(work.text.data(),1,work.text.size(),f)!=work.text.size())write_error.store(true);else if(work.frames)written_frames.fetch_add(work.count);else written_samples.fetch_add(work.count);}
  }
  // The footer uses the reserved file budget after the bounded queue
  // drains. It cannot be rejected by the backlog it reports.
  if(!write_error.load()){
   const auto footer=diagnostic_footer(reason,double(elapsed_end)/1e9,sample_rows);
   if(std::fwrite(footer.data(),1,footer.size(),samples)!=footer.size())write_error.store(true);
  }
  const int sample_flush=std::fflush(samples);
  const int frame_flush=std::fflush(frames);
  if(sample_flush||frame_flush)write_error.store(true);
  const auto dropped=end_drop>=start_drop?end_drop-start_drop:0;
  const std::string summary="{\"schema\":\"nfsiise-desktop-recording-v1\",\"clock\":\"SDL_GetTicksNS\",\"clock_origin_ns\":"+std::to_string(origin)+",\"frame_scope\":\"swap submissions, no display or GPU timestamps\",\"swap_call_scope\":\"host elapsed nanoseconds inside SDL_GL_SwapWindow, zero if unavailable\",\"fps_scope\":\"latest stamped rate window;null after2.5s\",\"game_cpu_scope\":\"original engine-thread 60-submission windows;sample_id identifies repeats;not presented-frame CPU\",\"unsupported_fields\":[\"ram_mb\",\"battery_percent\",\"battery_state\",\"brightness\",\"thermal_state\",\"low_power_mode\",\"app_state\",\"system_core_percent\"],\"end_reason\":\""+(write_error.load()?std::string("write_error"):reason)+"\",\"elapsed_ns\":"+std::to_string(elapsed_end)+",\"samples_enqueued\":"+std::to_string(sample_rows)+",\"samples_written\":"+std::to_string(written_samples.load())+",\"discarded_frames\":"+std::to_string(discarded_frames)+",\"frames_enqueued\":"+std::to_string(frame_rows)+",\"frames_written\":"+std::to_string(written_frames.load())+",\"start_window_epoch\":"+std::to_string(start_epoch)+",\"end_window_epoch\":"+std::to_string(end_epoch)+",\"start_frame_id\":"+std::to_string(start_id)+",\"end_frame_id\":"+std::to_string(end_id)+",\"capture_dropped\":"+std::to_string(dropped)+",\"writer_failed\":"+(write_error.load()?"true":"false")+"}\n";
  if(std::fwrite(summary.data(),1,summary.size(),meta)!=summary.size()||std::fflush(meta))write_error.store(true);
  }catch(...){write_error.store(true);}
 }
 NfsFrameContentTotals frame_content{};
 DiagnosticSwapIntervals swap_intervals;
 TransformTrialInterval transform_trial;
 uint64_t swap_epoch=0,swap_drops=0;
 bool drain(uint64_t through,bool final=false){NfsFrameTiming rows[128];for(unsigned batch=0;batch<8;++batch){const auto count=nfs_frame_timing_drain_v2(rows,128);if(!count)break;
   if(frames_closed){discarded_frames+=count;if(!final)return false;continue;}
   std::string text;unsigned accepted=0;
   for(unsigned i=0;i<count;++i){if(frame_rows+accepted>=limits.frames){discarded_frames+=count-i;reason="frame_limit";frames_closed=true;break;}const auto&r=rows[i];if(!final)swap_intervals.observe(r,last,through,swap_epoch);text+=std::to_string(r.frame_id)+","+std::to_string(r.timestamp_ns)+","+std::to_string(r.interval_ns)+","+std::to_string(r.window_epoch)+","+std::to_string(r.swap_call_ns)+"\n";++accepted;}
   if(accepted&&!put(true,std::move(text),accepted)){discarded_frames+=accepted;frames_closed=true;}else frame_rows+=accepted;
   if(frames_closed&&!final)return false;
  }return !frames_closed;}
 void poll(){if(stopped)return;const auto now=SDL_GetTicksNS();if(write_error.load()){stop("write_error");return;}if(!drain(now)){stop(reason.c_str());return;}if(now<origin||now-origin>=3600000000000ull){stop("time_limit");return;}if(now<next)return;if(sample_rows>=limits.samples){stop("sample_limit");return;}
  DiagnosticSample s;s.elapsed=double(now-origin)/1e9;s.interval=double(now-last)/1e9;const auto snapshot=nfs_frame_timing_snapshot();
  record_fps_snapshot(s,snapshot,now);
  record_transform_trial(s,transform_trial_control().snapshot(),transform_trial);
  if(sample_rows && snapshot.window_epoch==swap_epoch && snapshot.dropped_total==swap_drops){
   s.swap_intervals=swap_intervals.count;
   s.swap_over_18ms=swap_intervals.over_18ms;
   s.swap_over_60fps_budget=swap_intervals.over_60fps_budget;
   s.swap_over_20ms=swap_intervals.over_20ms;
   if(swap_intervals.count)s.swap_max_ms=double(swap_intervals.longest_ns)/1e6;
   if(swap_intervals.swap_calls){
    s.swap_calls=swap_intervals.swap_calls;
    s.swap_call_total_ms=double(swap_intervals.swap_total_ns)/1e6;
    s.swap_call_max_ms=double(swap_intervals.swap_longest_ns)/1e6;
   }
  }
  swap_intervals={};
  swap_epoch=snapshot.window_epoch;
  swap_drops=snapshot.dropped_total;
  s.game_cpu_ms=nfs_engine_cpu_sample_timed(&s.game_cpu_id,&s.game_cpu_start_ns,&s.game_cpu_end_ns);const int cores=SDL_GetNumLogicalCPUCores();s.logical_cores=cores>0?unsigned(cores):0;s.width=nfs_render_width();s.height=nfs_render_height();s.frame_limit=nfs_frame_limit();const double pc=cpu_ns(false),mc=cpu_ns(true);
  if(pc>=process&&process>=0)s.process_ms=(pc-process)/1e6;if(mc>=main&&main>=0)s.main_ms=(mc-main)/1e6;
  if(s.process_ms>=0&&s.interval>0&&s.logical_cores)s.app_cpu_percent=s.process_ms/(s.interval*10*s.logical_cores);
  process=pc;main=mc;last=now;next=now+1000000000ull;
  const auto renderer=take_renderer_timing();
  if(s.interval>0 && sample_rows>0)s.race_swap_async_callbacks=double(renderer.race_swap_async_callbacks);
  if(renderer.calls){
   s.renderer_calls=double(renderer.calls);
   s.renderer_queue_ms=double(renderer.queue_ns)/1e6;
   s.renderer_execution_ms=double(renderer.execution_ns)/1e6;
   s.renderer_execution_max_ms=double(renderer.execution_max_ns)/1e6;
   s.renderer_queue_max_ms=double(renderer.queue_max_ns)/1e6;
   if(renderer.race_texture_slots>=0){
       s.race_texture_slots=renderer.race_texture_slots;
       s.race_texture_batches=double(renderer.race_texture_batches);
   }
  }
  record_frame_content(s,nfs_frame_content_totals(),frame_content,s.interval>0 && sample_rows>0);
  std::string row=diagnostic_sample_json(s);
  for(const auto &field: {std::make_pair(std::string("\"low_power_mode\":false"),std::string("\"low_power_mode\":null")),{"\"thermal_state\":-1","\"thermal_state\":null"},{"\"battery_state\":0","\"battery_state\":null"},{"\"app_state\":0","\"app_state\":null"},{"\"system_core_percent\":[]","\"system_core_percent\":null"}}){const auto at=row.find(field.first);if(at!=std::string::npos)row.replace(at,field.first.size(),field.second);}
  if(!put(false,std::move(row),1)){stop(reason.c_str());return;}++sample_rows;
 }
 void stop(const char *why) noexcept {
  if(stopped)return;stopped=true;reason=safe_reason(why);if(reason=="writer_backlog"||reason=="byte_limit"||reason=="write_error")frames_closed=true;nfs_frame_timing_capture(0);nfs_set_engine_metrics_capture(0);
  set_renderer_timing_capture(false);take_renderer_timing();
  try{drain(0,true);const auto final=nfs_frame_timing_snapshot();end_drop=final.dropped_total;end_id=final.latest_frame_id;end_epoch=final.window_epoch;const auto now=SDL_GetTicksNS();elapsed_end=now>=origin?now-origin:0;}catch(...){write_error.store(true);}
  {std::lock_guard<std::mutex>lock(mutex);closing=true;}changed.notify_one();if(writer.joinable())writer.join();
 }
 ~Impl(){stop("session_end");for(FILE*f:{samples,frames,meta})if(f)std::fclose(f);}
};
DesktopDiagnosticRecorder::DesktopDiagnosticRecorder(const std::string&p):DesktopDiagnosticRecorder(p,Limits{}){}
DesktopDiagnosticRecorder::DesktopDiagnosticRecorder(const std::string&p,Limits l):impl(new Impl(p,l)){}
DesktopDiagnosticRecorder::~DesktopDiagnosticRecorder()=default;
void DesktopDiagnosticRecorder::poll(){impl->poll();}
void DesktopDiagnosticRecorder::stop(const char*r)noexcept{impl->stop(r);}
bool DesktopDiagnosticRecorder::failed()const noexcept{return impl->write_error.load()||impl->reason=="writer_backlog";}
}
