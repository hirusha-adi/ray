#pragma once

#include <QString>

// For local still PNG, JPEG, WebP or BMP files supported by the Qt codecs.
// Limit: 64 MiB, 16 million pixels, each dimension between 3 and 16,384.
// A single colour must dominate the opaque border. Matching edge-connected
// pixels are cleared, so similarly coloured foreground detail can be lost.
// Run in a helper process. Returns the new sibling PNG or an empty path on error.
QString removeBackground(const QString &source, QString *error);
