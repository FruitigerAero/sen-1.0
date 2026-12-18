#pragma once

#include <QString>

namespace Sen::Core::Platform {

// Per-user directory for private temporary images. Uses XDG_RUNTIME_DIR when it
// is a real 0700 directory owned by this user, otherwise a private temp dir.
QString privateTempDir();
QString privateTempFilePath(const QString& prefix, const QString& suffix);
bool isPrivateTempPath(const QString& path);

}
