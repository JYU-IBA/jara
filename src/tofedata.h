/*

    JaRA, a program for time-of-flight elastic recoil detection analysis
    Copyright (C) 2026 Jaakko Julin

    This program is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation; either version 2 of the License, or
    (at your option) any later version.

    See LICENSE.txt for the full license.

 */

#ifndef JARA_TOFEDATA_H
#define JARA_TOFEDATA_H

#include <limits>
#include <span>
#include <vector>

#include <QList>
#include <QPointF>
#include <QPolygonF>
#include <QString>

struct ToFEEvent {
    double tof; // Channels
    double energy; // Channels
    // Third column, the coincidence time difference in ticks, which follows the position in the detector, see
    // anglecalibration.h. NaN when the file has no third column.
    double timing = std::numeric_limits<double>::quiet_NaN();
};

// Reads an N-column ASCII event file. The first two columns are ToF and E in channels, the third is the timing when
// there is one, further columns are ignored.
// Empty lines and lines starting with '#' are skipped.
// With sha256, also the SHA-256 checksum of the file (hex) from the same read.
bool loadAscFile(const QString &fileName, std::vector<ToFEEvent> &events, QString &errorMessage,
                 QString *sha256 = nullptr);

// Calls f for every event inside the polygon, ToF and E in channels
template<typename F> void forEachEventIn(std::span<const ToFEEvent> events, const QList<QPointF> &points, F f) {
    const QPolygonF polygon(points);
    const QRectF bounds = polygon.boundingRect();
    for(const auto &event : events) {
        const QPointF point(event.tof, event.energy);
        if(bounds.contains(point) && polygon.containsPoint(point, Qt::OddEvenFill)) {
            f(event);
        }
    }
}

size_t countEventsIn(std::span<const ToFEEvent> events, const QList<QPointF> &polygon);

#endif // JARA_TOFEDATA_H
