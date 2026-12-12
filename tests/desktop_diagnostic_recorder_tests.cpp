// SPDX-License-Identifier: MIT
// Focused recorder tests use mocked SDL clocks/frame/engine metrics, not a game baseline.
#include "DesktopDiagnosticRecorder.h"
#include "FramePresentation.h"
#include "MainThreadBridge.h"
#include "TransformTrial.h"
#include <SDL3/SDL.h>
#include <cassert>
#include <cstdio>
#include <fstream>
#include <deque>
#include <string>
#include <unistd.h>
static uint64_t now_ns=1000000000,latest=900,drops=17;static bool enabled=false,engine=false;static unsigned clocks=0;static std::deque<NfsFrameTiming> pending;
static bool renderer_enabled=false;
static nfs::RendererTiming renderer{};
void nfs::set_renderer_timing_capture(bool value){renderer_enabled=value;}
nfs::RendererTiming nfs::take_renderer_timing(){const auto sample=renderer;renderer={};return sample;}
extern "C" Uint64 SDL_GetTicksNS(){++clocks;return now_ns;}
extern "C" int SDL_GetNumLogicalCPUCores(){return 4;}
extern "C" void nfs_frame_timing_capture(int value){enabled=value;}
extern "C" NfsFrameContentTotals nfs_frame_content_totals(){return {};}
extern "C" unsigned nfs_frame_timing_drain_v2(NfsFrameTiming*out,unsigned cap){unsigned n=0;while(n<cap&&!pending.empty()){out[n++]=pending.front();pending.pop_front();}return n;}
extern "C" NfsFrameTimingSnapshot nfs_frame_timing_snapshot(){return {latest,now_ns,drops,3,0,0,enabled?1:0};}
extern "C" void nfs_set_engine_metrics_capture(int value){engine=value;}
extern "C" double nfs_engine_cpu_sample_timed(uint64_t*id,uint64_t*start,uint64_t*end){
 *id=42;*start=100;*end=200;return 12.5;
}
extern "C" int nfs_render_width(){return 1280;}
extern "C" int nfs_render_height(){return 720;}
extern "C" int nfs_frame_limit(){return 0;}
std::string read(const std::string&p){std::ifstream f(p);return {std::istreambuf_iterator<char>(f),{}};}
bool exists(const std::string&p){return ::access(p.c_str(),F_OK)==0;}
int main(){
 char folder[]="/tmp/nfs-desktop-recorder-XXXXXX";assert(mkdtemp(folder));std::string dir=folder;
 {char a[]="app",b[]="game";char*args[]={a,b,nullptr};int n=2;assert(nfs::desktop_recording_option(n,args).empty());assert(n==2&&clocks==0&&!engine&&!enabled);}
 {char a[]="app",b[]="--record-session",c[]="new.jsonl",d[]="game";char*args[]={a,b,c,d,nullptr};int n=4;assert(nfs::desktop_recording_option(n,args)=="new.jsonl");assert(n==2&&std::string(args[1])=="game"&&args[2]==nullptr);}
 {char a[]="app",b[]="--record-session",c[]="one.jsonl",d[]="--record-session",e[]="two.jsonl";char*args[]={a,b,c,d,e,nullptr};int n=5;bool refused=false;try{nfs::desktop_recording_option(n,args);}catch(...){refused=true;}assert(refused);}
 {char a[]="app",b[]="--record-session";char*args[]={a,b,nullptr};int n=2;bool refused=false;try{nfs::desktop_recording_option(n,args);}catch(...){refused=true;}assert(refused);}
 {char a[]="app",b[]="--record-session=bad.jsonl";char*args[]={a,b,nullptr};int n=2;bool refused=false;try{nfs::desktop_recording_option(n,args);}catch(...){refused=true;}assert(refused);}
 {std::ofstream(dir+"/exclusive.metadata.json")<<"keep";bool refused=false;try{nfs::DesktopDiagnosticRecorder r(dir+"/exclusive.jsonl");}catch(...){refused=true;}assert(refused);assert(read(dir+"/exclusive.metadata.json")=="keep");assert(!exists(dir+"/exclusive.jsonl")&&!exists(dir+"/exclusive.frames.csv"));assert(!engine&&!enabled);}
 {nfs::DesktopDiagnosticRecorder::Limits limits;limits.samples=2;pending.push_back({900,10,0,2});nfs::DesktopDiagnosticRecorder r(dir+"/samples.jsonl",limits);assert(pending.empty()&&engine&&enabled);pending.push_back({901,2000000000,0,3,4321});latest=901;now_ns+=1000000000;r.poll();now_ns+=1000000000;r.poll();now_ns+=1000000000;r.poll();assert(!engine&&!enabled);r.stop();}
 auto sample=read(dir+"/samples.jsonl"),meta=read(dir+"/samples.metadata.json"),csv=read(dir+"/samples.frames.csv");assert(sample.find("\"low_power_mode\":null")!=std::string::npos);assert(sample.find("\"presentation_fps\":null")!=std::string::npos);assert(sample.find("\"game_cpu_sample_id\":42")!=std::string::npos);assert(sample.find("\"game_cpu_sample_start_ns\":100")!=std::string::npos);assert(sample.find("\"game_cpu_sample_end_ns\":200")!=std::string::npos);assert(sample.find("\"game_cpu_ms_per_frame\":12.5000")!=std::string::npos);assert(meta.find("\"samples_written\":2")!=std::string::npos);assert(meta.find("\"start_frame_id\":900")!=std::string::npos);assert(meta.find("sample_limit")!=std::string::npos);assert(csv.find("900,")==std::string::npos&&csv.find("901,2000000000,0,3")!=std::string::npos);
 assert(read(dir+"/samples.frames.csv")=="frame_id,timestamp_ns,interval_ns,window_epoch,swap_call_ns\n901,2000000000,0,3,4321\n");
 {
  renderer={99,99000000,99000000};
  nfs::DesktopDiagnosticRecorder r(dir+"/pacing.jsonl");
  assert(renderer_enabled && renderer.calls==0);
  now_ns+=1000000000;r.poll();
  const auto sample_start=now_ns;
  pending.push_back({902,sample_start+5000000,16000000,3}); // Crosses sample start.
  pending.push_back({903,sample_start+25000000,20000000,3,3000000});
  now_ns+=30000000;r.poll();
  pending.push_back({904,sample_start+46000000,21000000,3,4000000});
  renderer={240,6000000,12000000,4000000,5000000};
  now_ns=sample_start+1000000000;r.poll();
  pending.push_back({905,now_ns+22000000,22000000,3});
  ++drops;now_ns+=1000000000;r.poll();
  r.stop();
  std::ifstream log(dir+"/pacing.jsonl");
  std::string row;
  std::getline(log,row); // Header.
  std::getline(log,row);assert(row.find("\"swap_intervals_count\":null")!=std::string::npos);
  std::getline(log,row);
  assert(row.find("\"swap_intervals_count\":2.0000")!=std::string::npos);
  assert(row.find("\"swap_intervals_over_18ms\":2.0000")!=std::string::npos);
  assert(row.find("\"swap_intervals_over_20ms\":1.0000")!=std::string::npos);
  assert(row.find("\"swap_call_total_ms\":7.0000")!=std::string::npos);
  assert(row.find("\"renderer_calls_interval\":240.0000")!=std::string::npos);
  assert(row.find("\"renderer_queue_ms_interval\":6.0000")!=std::string::npos);
  assert(row.find("\"renderer_queue_max_ms\":5.0000")!=std::string::npos);
  assert(row.find("\"renderer_execution_ms_interval\":12.0000")!=std::string::npos);
  assert(row.find("\"renderer_execution_max_ms\":4.0000")!=std::string::npos);
  assert(!renderer_enabled && renderer.calls==0);
  std::getline(log,row);assert(row.find("\"swap_intervals_count\":null")!=std::string::npos);
 }
 {nfs::DesktopDiagnosticRecorder::Limits limits;limits.frames=2;nfs::DesktopDiagnosticRecorder r(dir+"/frames.jsonl",limits);for(unsigned i=0;i<1024;++i)pending.push_back({902+i,now_ns+i,1,3});latest=1925;r.poll();r.stop();assert(pending.empty());}meta=read(dir+"/frames.metadata.json");assert(meta.find("\"frames_written\":2")!=std::string::npos);assert(meta.find("\"discarded_frames\":1022")!=std::string::npos);assert(meta.find("frame_limit")!=std::string::npos);
 {nfs::DesktopDiagnosticRecorder::Limits limits;limits.queue_bytes=1024;nfs::DesktopDiagnosticRecorder r(dir+"/backlog.jsonl",limits);for(unsigned i=0;i<1024;++i)pending.push_back({2000+i,now_ns+i,1,3});r.poll();r.stop();assert(pending.empty());}meta=read(dir+"/backlog.metadata.json");assert(meta.find("writer_backlog")!=std::string::npos);assert(meta.find("\"discarded_frames\":1024")!=std::string::npos);assert(!enabled&&!engine);
 assert(read(dir+"/backlog.jsonl").find("writer_backlog")!=std::string::npos);
 {nfs::DesktopDiagnosticRecorder r(dir+"/time.jsonl");now_ns+=3600000000000ull;r.poll();r.stop();}meta=read(dir+"/time.metadata.json");assert(meta.find("time_limit")!=std::string::npos);assert(read(dir+"/time.jsonl").find("time_limit")!=std::string::npos);
 {nfs::DesktopDiagnosticRecorder::Limits limits;limits.bytes=8192;nfs::DesktopDiagnosticRecorder r(dir+"/bytes.jsonl",limits);for(unsigned i=0;i<128;++i)pending.push_back({100000000000000ull+i,now_ns+i,1000000000,3});r.poll();r.stop();}meta=read(dir+"/bytes.metadata.json");assert(meta.find("byte_limit")!=std::string::npos);
 {
  auto &trial=nfs::transform_trial_control();trial.register_backend();
  nfs::DesktopDiagnosticRecorder r(dir+"/trial.jsonl");
  now_ns+=1000000000;r.poll();
  assert(trial.set_cached(true));now_ns+=1000000000;r.poll();
  now_ns+=1000000000;r.poll();
  assert(trial.set_cached(false));assert(trial.set_cached(true));now_ns+=1000000000;r.poll();
  r.stop();std::ifstream log(dir+"/trial.jsonl");std::string row;std::getline(log,row);
  std::getline(log,row);assert(row.find("\"transform_trial_requested\":\"baseline\"")!=std::string::npos);
  assert(row.find("\"transform_trial_interval_stable\":false")!=std::string::npos);
  std::getline(log,row);assert(row.find("\"transform_trial_requested\":\"cache\"")!=std::string::npos);
  assert(row.find("\"transform_trial_generation\":2")!=std::string::npos);
  assert(row.find("\"transform_trial_interval_stable\":false")!=std::string::npos);
  std::getline(log,row);assert(row.find("\"transform_trial_interval_stable\":true")!=std::string::npos);
  std::getline(log,row);assert(row.find("\"transform_trial_generation\":4")!=std::string::npos);
  assert(row.find("\"transform_trial_interval_stable\":false")!=std::string::npos);
 }
 std::printf("PASS: mocked-clock recorder limits, default-off, exclusivity, unsupported fields, IDs and backlog; artifacts %s\n",folder);
}
