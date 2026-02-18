// Copyright 2014 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

/// Headless Dart VM embedder - runs Flutter/Dart apps without rendering.
/// Hot reload and debugging work via the VM service.
/// All frames are discarded - no display output.

import 'package:process/process.dart';

import '../application_package.dart';
import '../artifacts.dart';
import '../base/file_system.dart';
import '../base/logger.dart';
import '../base/os.dart';
import '../base/platform.dart';
import '../build_info.dart';
import '../desktop_device.dart';
import '../device.dart';
import '../project.dart';
import 'build_headless.dart';
import '../globals.dart' as globals;

/// A device that runs the headless Dart VM embedder - no rendering, hot reload works.
class HeadlessDevice extends DesktopDevice {
  HeadlessDevice({
    required ProcessManager processManager,
    required Logger logger,
    required FileSystem fileSystem,
    required OperatingSystemUtils operatingSystemUtils,
    required Artifacts artifacts,
  }) : _artifacts = artifacts,
       _operatingSystemUtils = operatingSystemUtils,
       _logger = logger,
       super(
         'headless',
         platformType: PlatformType.linux,
         ephemeral: false,
         logger: logger,
         processManager: processManager,
         fileSystem: fileSystem,
         operatingSystemUtils: operatingSystemUtils,
       );

  final Artifacts _artifacts;
  final OperatingSystemUtils _operatingSystemUtils;
  final Logger _logger;

  @override
  Future<bool> isSupported() async => true;

  @override
  String get name => 'Headless (Dart VM only)';

  @override
  late final Future<TargetPlatform> targetPlatform = () async {
    if (_operatingSystemUtils.hostPlatform == HostPlatform.linux_x64) {
      return TargetPlatform.linux_x64;
    } else if (_operatingSystemUtils.hostPlatform == HostPlatform.linux_riscv64) {
      return TargetPlatform.linux_riscv64;
    }
    return TargetPlatform.linux_arm64;
  }();

  @override
  bool isSupportedForProject(FlutterProject flutterProject) {
    return flutterProject.linux.existsSync();
  }

  @override
  Future<void> buildForDevice({
    String? mainPath,
    required BuildInfo buildInfo,
    bool usingCISystem = false,
  }) async {
    await buildHeadless(
      FlutterProject.current().linux,
      buildInfo,
      target: mainPath,
      targetPlatform: await targetPlatform,
      logger: _logger,
    );
  }

  @override
  String? executablePathForDevice(ApplicationPackage package, BuildInfo buildInfo) {
    return _artifacts.getArtifactPath(Artifact.flutterHeadless);
  }

  @override
  List<String> buildLaunchCommand(
    ApplicationPackage package,
    BuildInfo buildInfo,
    List<String> dartEntrypointArgs,
  ) {
    // Headless uses LinuxApp (same build) but runs flutter_headless with assets path
    final String flutterHeadlessPath = _artifacts.getArtifactPath(Artifact.flutterHeadless);
    final String assetsPath = globals.fs.path.join(
      getLinuxBuildDirectory(),
      buildInfo.mode.cliName,
      'bundle',
      'data',
      'flutter_assets',
    );
    return [flutterHeadlessPath, assetsPath, ...dartEntrypointArgs];
  }
}

class HeadlessDevices extends PollingDeviceDiscovery {
  HeadlessDevices({
    required Platform platform,
    required FeatureFlags featureFlags,
    required OperatingSystemUtils operatingSystemUtils,
    required FileSystem fileSystem,
    required ProcessManager processManager,
    required Logger logger,
    required Artifacts artifacts,
  }) : _platform = platform,
       _featureFlags = featureFlags,
       _artifacts = artifacts,
       _fileSystem = fileSystem,
       _logger = logger,
       _processManager = processManager,
       _operatingSystemUtils = operatingSystemUtils,
       super('headless devices');

  final Platform _platform;
  final FeatureFlags _featureFlags;
  final Artifacts _artifacts;
  final FileSystem _fileSystem;
  final Logger _logger;
  final ProcessManager _processManager;
  final OperatingSystemUtils _operatingSystemUtils;

  @override
  bool get supportsPlatform => _platform.isLinux || _platform.isMacOS;

  @override
  bool get canListAnything => _featureFlags.isLinuxEnabled || _featureFlags.isMacOSEnabled;

  @override
  Future<List<Device>> pollingGetDevices({
    Duration? timeout,
    bool forWirelessDiscovery = false,
  }) async {
    if (!canListAnything) {
      return const <Device>[];
    }
    // Only show headless when using local engine (flutter_headless is built)
    if (_artifacts.usesLocalArtifacts != true) {
      return const <Device>[];
    }
    try {
      _artifacts.getArtifactPath(Artifact.flutterHeadless);
    } on ToolExit {
      return const <Device>[];
    }
    return <Device>[
      HeadlessDevice(
        logger: _logger,
        processManager: _processManager,
        fileSystem: _fileSystem,
        operatingSystemUtils: _operatingSystemUtils,
        artifacts: _artifacts,
      ),
    ];
  }

  @override
  Future<List<String>> getDiagnostics() async => const <String>[];

  @override
  List<String> get wellKnownIds => const <String>['headless'];
}
