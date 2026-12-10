#pragma once

#include <QString>

inline constexpr auto BackendPath = "paraelio-runtime/paraelio-backend";
inline constexpr auto LegacyBackendPath = "paraelio-runtime/muse-backend";

QString bundledBackendPath(const QString &binDirectory);
QString updateInstallationRoot();
bool isManagedExecutable(const QString &executable, const QString &root);
bool isManagedInstallation(const QString &root);
int lockUpdateInstallation(bool exclusive);

// Records a failed relaunch after an update or uninstall transaction so the
// next application start can explain how to recover. The code is a short
// machine-readable identifier; technical details belong in the log.
void recordLaunchFailure(const QString &code);
QString takeLaunchFailure();
