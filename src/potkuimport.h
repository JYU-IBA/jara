/*

    JaRA, a program for time-of-flight elastic recoil detection analysis
    Copyright (C) 2026 Jaakko Julin

    This program is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation; either version 2 of the License, or
    (at your option) any later version.

    See LICENSE.txt for the full license.

 */

#ifndef JARA_POTKUIMPORT_H
#define JARA_POTKUIMPORT_H

#include <memory>

#include <QString>
#include <QStringList>

class Project;
class QWidget;

// A Potku project (request), given by its .request file or its NAME.potku directory, as an unsaved JaRA project, see
// docs/potku-import.md. Samples and measurements keep their names. Measurements refer to the data files inside the
// Potku project and get its selections, the settings of Potku's tof.in (beam, angles, ToF calibration and length,
// timing detector foil, efficiencies, angle calibration) and a depth profile with its depth profile settings and the
// selections of Potku's latest depth profile, isotopes kept apart as in Potku. Equal
// settings are shared. What cannot be imported as it is, is listed in warnings. nullptr when the request cannot be
// read or has no measurements.
std::unique_ptr<Project> importPotkuRequest(const QString &path, QStringList &warnings, QString &errorMessage);

// The path is a Potku request: a .request file or a directory with one, as NAME.potku has NAME.request
bool isPotkuRequest(const QString &path);

// Tells that the import has warnings, listed in the details of a message box. Nothing when there are none.
void showPotkuImportWarnings(QWidget *parent, const QString &path, const QStringList &warnings);

#endif // JARA_POTKUIMPORT_H
