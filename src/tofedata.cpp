/*

    JaRA, a program for time-of-flight elastic recoil detection analysis
    Copyright (C) 2026 Jaakko Julin

    This program is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation; either version 2 of the License, or
    (at your option) any later version.

    See LICENSE.txt for the full license.

 */

#include "tofedata.h"

#include <algorithm>
#include <charconv>

#include <QCryptographicHash>
#include <QFile>

namespace {
const char *skipWhitespace(const char *p, const char *end) {
    while(p < end && (*p == ' ' || *p == '\t' || *p == ',')) {
        p++;
    }
    return p;
}

// std::from_chars is locale independent, unlike strtod
const char *parseNumber(const char *p, const char *end, double &value) {
    p = skipWhitespace(p, end);
    if(p < end && *p == '+') {
        p++;
    }
    const auto result = std::from_chars(p, end, value);
    return result.ec == std::errc() ? result.ptr : nullptr;
}
}

bool loadAscFile(const QString &fileName, std::vector<ToFEEvent> &events, QString &errorMessage, QString *sha256) {
    QFile file(fileName);
    if(!file.open(QIODevice::ReadOnly)) {
        errorMessage = file.errorString();
        return false;
    }
    events.clear();
    const QByteArray data = file.readAll();
    if(sha256) {
        *sha256 = QString::fromLatin1(QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex());
    }
    const char *p = data.constData();
    const char *dataEnd = p + data.size();
    int lineNumber = 0;
    while(p < dataEnd) {
        lineNumber++;
        const char *lineEnd = std::find(p, dataEnd, '\n');
        const char *start = skipWhitespace(p, lineEnd);
        if(start < lineEnd && *start != '\r' && *start != '#') {
            ToFEEvent event{};
            const char *next = parseNumber(start, lineEnd, event.tof);
            if(next) {
                next = parseNumber(next, lineEnd, event.energy);
            }
            if(!next) {
                errorMessage = QString("Line %1: expected ToF and E channels in the first two columns.").arg(lineNumber);
                return false;
            }
            double timing;
            if(parseNumber(next, lineEnd, timing)) {
                event.timing = timing;
            }
            events.push_back(event);
        }
        p = lineEnd + 1;
    }
    return true;
}

size_t countEventsIn(std::span<const ToFEEvent> events, const QList<QPointF> &polygon) {
    size_t count = 0;
    forEachEventIn(events, polygon, [&count](const ToFEEvent &) { count++; });
    return count;
}
