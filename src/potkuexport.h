/*

    JaRA, a program for time-of-flight elastic recoil detection analysis
    Copyright (C) 2026 Jaakko Julin

    This program is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation; either version 2 of the License, or
    (at your option) any later version.

    See LICENSE.txt for the full license.

 */

#ifndef JARA_POTKUEXPORT_H
#define JARA_POTKUEXPORT_H

#include <QString>
#include <QStringList>

class Project;

// Writes the project as a Potku project (a request, NAME.potku/NAME.request) into a .tar.gz or .zip archive, see
// archive.h, or as a directory when the file name ends with .potku (isPotkuDirectoryName()), see docs/potku-export.md.
// An existing directory is not overwritten. In an archive, NAME is that of the project file. Samples and measurements
// keep their order, each measurement gets a copy of its data file and its selections as polygons. Potku makes the cut files when the selections are saved in it. The
// settings of the first measurement are the request's defaults, measurements with other settings have their own.
//
// What Potku cannot represent is left out or simplified, and listed in warnings, e.g. reference selections and an
// angle calibration whose centre depends on the ToF. Measurements whose data file cannot be read are left out.
bool exportPotkuProject(Project &project, const QString &fileName, QStringList &warnings, QString &errorMessage);

// The export is a directory, NAME.potku, instead of an archive
bool isPotkuDirectoryName(const QString &fileName);

#endif // JARA_POTKUEXPORT_H
