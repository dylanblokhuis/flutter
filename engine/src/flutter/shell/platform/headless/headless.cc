// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Headless Dart VM embedder - runs Flutter/Dart apps without any rendering.
// Keeps hot reload and debugging working via the VM service.
// All Flutter rendering is disabled - frames are discarded.

#include <chrono>
#include <iostream>
#include <memory>
#include <mutex>
#include <queue>
#include <string>
#include <thread>
#include <vector>

#if defined(__linux__)
#include <unistd.h>
#elif defined(__APPLE__)
#include <mach-o/dyld.h>
#endif

#include "flutter/shell/platform/embedder/embedder.h"
#include "flutter/shell/platform/common/engine_switches.h"

namespace {

struct PendingTask {
  FlutterTask task;
  int64_t target_time_micros;
};

class HeadlessTaskRunner {
 public:
  HeadlessTaskRunner(uint64_t identifier)
      : identifier_(identifier), running_(true) {}

  bool RunsTasksOnCurrentThread() { return true; }

  void PostTask(FlutterTask task, int64_t target_time_micros) {
    std::lock_guard<std::mutex> lock(mutex_);
    pending_tasks_.push({task, target_time_micros});
    cond_.notify_one();
  }

  void ProcessTasks(FlutterEngine engine) {
    std::vector<PendingTask> to_run;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      int64_t now = GetCurrentTimeMicros();
      while (!pending_tasks_.empty() &&
             pending_tasks_.top().target_time_micros <= now) {
        to_run.push_back(pending_tasks_.top());
        pending_tasks_.pop();
      }
    }
    for (const auto& t : to_run) {
      FlutterEngineRunTask(engine, &t.task);
    }
  }

  bool WaitForTask(int64_t* next_wake_micros) {
    std::unique_lock<std::mutex> lock(mutex_);
    if (pending_tasks_.empty()) {
      cond_.wait_for(lock, std::chrono::milliseconds(100));
      return false;
    }
    int64_t now = GetCurrentTimeMicros();
    if (pending_tasks_.top().target_time_micros <= now) {
      return true;
    }
    *next_wake_micros = pending_tasks_.top().target_time_micros;
    int64_t wait_ms =
        (*next_wake_micros - now) / 1000;
    if (wait_ms > 100) wait_ms = 100;
    cond_.wait_for(lock, std::chrono::milliseconds(wait_ms));
    return false;
  }

  void Stop() {
    std::lock_guard<std::mutex> lock(mutex_);
    running_ = false;
    cond_.notify_one();
  }

  uint64_t identifier() const { return identifier_; }

 private:
  static int64_t GetCurrentTimeMicros() {
    return std::chrono::duration_cast<std::chrono::microseconds>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
  }

  struct TaskCompare {
    bool operator()(const PendingTask& a, const PendingTask& b) {
      return a.target_time_micros > b.target_time_micros;
    }
  };

  uint64_t identifier_;
  bool running_;
  std::mutex mutex_;
  std::condition_variable cond_;
  std::priority_queue<PendingTask, std::vector<PendingTask>, TaskCompare>
      pending_tasks_;
};

}  // namespace

int main(int argc, char* argv[]) {
  // Determine assets path - from arg or relative to executable
  std::string assets_path;
  std::string icu_data_path;
  std::string aot_library_path;

  if (argc >= 2) {
    assets_path = argv[1];
  } else {
    // Default: look relative to executable (build/bundle/data/flutter_assets)
    std::string exe_dir;
#if defined(__linux__)
    char exe_path[1024];
    ssize_t len = readlink("/proc/self/exe", exe_path, sizeof(exe_path) - 1);
    if (len > 0) {
      exe_path[len] = '\0';
      exe_dir = exe_path;
    }
#elif defined(__APPLE__)
    char exe_path[1024];
    uint32_t size = sizeof(exe_path);
    if (_NSGetExecutablePath(exe_path, &size) == 0) {
      exe_dir = exe_path;
    }
#else
    // Windows or other - require explicit path
    std::cerr << "Please provide assets path as first argument" << std::endl;
    return 1;
#endif
    if (!exe_dir.empty()) {
      size_t last_slash = exe_dir.find_last_of('/');
      if (last_slash != std::string::npos) {
        exe_dir = exe_dir.substr(0, last_slash);
      }
      assets_path = exe_dir + "/data/flutter_assets";
      icu_data_path = exe_dir + "/data/icudtl.dat";
      aot_library_path = exe_dir + "/lib/libapp.so";
    }
  }

  if (assets_path.empty()) {
    std::cerr << "Usage: " << argv[0] << " [assets_path]" << std::endl;
    std::cerr << "  assets_path defaults to ../data/flutter_assets relative to "
                 "executable"
              << std::endl;
    return 1;
  }

  if (icu_data_path.empty()) {
    size_t last_slash = assets_path.find_last_of('/');
    if (last_slash != std::string::npos) {
      std::string data_dir = assets_path.substr(0, last_slash);
      icu_data_path = data_dir + "/icudtl.dat";
      aot_library_path = data_dir + "/../lib/libapp.so";
    }
  }

  // Software renderer - no-op present callback (discard all frames)
  FlutterRendererConfig renderer_config = {};
  renderer_config.type = kSoftware;
  renderer_config.software.struct_size = sizeof(FlutterSoftwareRendererConfig);
  renderer_config.software.surface_present_callback =
      [](void* user_data, const void* allocation, size_t row_bytes,
         size_t height) {
        // Discard frame - no rendering
        return true;
      };

  // Task runner for engine
  HeadlessTaskRunner platform_runner(0);
  FlutterTaskRunnerDescription platform_task_runner = {};
  platform_task_runner.struct_size = sizeof(FlutterTaskRunnerDescription);
  platform_task_runner.user_data = &platform_runner;
  platform_task_runner.runs_task_on_current_thread_callback =
      [](void* user_data) -> bool {
    return static_cast<HeadlessTaskRunner*>(user_data)->RunsTasksOnCurrentThread();
  };
  platform_task_runner.post_task_callback = [](FlutterTask task,
                                                uint64_t target_time_micros,
                                                void* user_data) {
    static_cast<HeadlessTaskRunner*>(user_data)->PostTask(
        task, static_cast<int64_t>(target_time_micros));
  };
  platform_task_runner.identifier = platform_runner.identifier();

  FlutterCustomTaskRunners custom_task_runners = {};
  custom_task_runners.struct_size = sizeof(FlutterCustomTaskRunners);
  custom_task_runners.platform_task_runner = &platform_task_runner;
  custom_task_runners.ui_task_runner = &platform_task_runner;
  custom_task_runners.raster_task_runner = &platform_task_runner;

  // Command line args from environment (for VM service, etc.)
  std::vector<std::string> env_switches =
      flutter::GetSwitchesFromEnvironment();
  std::vector<const char*> command_line;
  command_line.push_back("flutter_headless");
  for (const auto& s : env_switches) {
    command_line.push_back(s.c_str());
  }

  // Dart entrypoint args
  std::vector<const char*> dart_args;
  for (int i = 2; i < argc; i++) {
    dart_args.push_back(argv[i]);
  }

  FlutterProjectArgs project_args = {};
  project_args.struct_size = sizeof(FlutterProjectArgs);
  project_args.assets_path = assets_path.c_str();
  project_args.icu_data_path =
      icu_data_path.empty() ? nullptr : icu_data_path.c_str();
  project_args.command_line_argc = command_line.size();
  project_args.command_line_argv = command_line.data();
  project_args.dart_entrypoint_argc = dart_args.size();
  project_args.dart_entrypoint_argv =
      dart_args.empty() ? nullptr : dart_args.data();
  project_args.shutdown_dart_vm_when_done = true;

  // Log VM service URL for flutter_tools to discover
  project_args.log_message_callback = [](const char* tag, const char* message,
                                         void* user_data) {
    std::cout << "[" << (tag ? tag : "") << "] " << message << std::endl;
  };

  FlutterEngine engine = nullptr;
  FlutterEngineResult result = FlutterEngineRun(
      FLUTTER_ENGINE_VERSION, &renderer_config, &project_args, nullptr,
      &engine);

  if (result != kSuccess || !engine) {
    std::cerr << "Failed to start Flutter engine: " << result << std::endl;
    return 1;
  }

  // Send minimal window metrics to trigger first frame (1x1 pixel - we discard)
  FlutterWindowMetricsEvent metrics = {};
  metrics.struct_size = sizeof(FlutterWindowMetricsEvent);
  metrics.width = 1;
  metrics.height = 1;
  metrics.pixel_ratio = 1.0;
  metrics.physical_view_inset_top = 0;
  metrics.physical_view_inset_bottom = 0;
  metrics.physical_view_inset_left = 0;
  metrics.physical_view_inset_right = 0;

  if (FlutterEngineSendWindowMetricsEvent(engine, &metrics) != kSuccess) {
    std::cerr << "Failed to send window metrics" << std::endl;
    FlutterEngineShutdown(engine);
    return 1;
  }

  // Run message loop - process engine tasks (runs until process is killed)
  while (true) {
    platform_runner.ProcessTasks(engine);
    int64_t next_wake;
    if (!platform_runner.WaitForTask(&next_wake)) {
      // Brief sleep to avoid busy loop
      std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    // Engine keeps running - Dart app controls lifecycle
    // In practice, process exits when app calls SystemNavigator.pop or similar
  }

  FlutterEngineShutdown(engine);
  return 0;
}
