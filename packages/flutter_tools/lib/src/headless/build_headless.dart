// Copyright 2014 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

/// Build for headless - uses Linux build (same output, we run flutter_headless).

import '../base/logger.dart';
import '../build_info.dart';
import '../project.dart';
import '../linux/build_linux.dart';

/// Builds the headless app - reuses Linux build since output structure is identical.
Future<void> buildHeadless(
  LinuxProject linuxProject,
  BuildInfo buildInfo, {
  String? target,
  required TargetPlatform targetPlatform,
  required Logger logger,
}) async {
  await buildLinux(
    linuxProject,
    buildInfo,
    target: target,
    targetPlatform: targetPlatform,
    logger: logger,
  );
}
