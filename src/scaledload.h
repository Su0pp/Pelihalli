// SPDX-FileCopyrightText: 2026 Kuva contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QImageReader>

// Whether QImageReader::setScaledSize() gives a good picture for this file. Qt's PNG
// reader scales images with a colour table (screenshots run through pngquant, 1-bit
// scans) by picking bytes, which turns 1-bit ones to noise: load those whole and scale after.
inline bool scalesWhileLoading(const QImageReader &reader)
{
    switch (reader.imageFormat()) {
    case QImage::Format_Mono:
    case QImage::Format_MonoLSB:
    case QImage::Format_Indexed8:
        return false;
    default:
        return true;
    }
}
