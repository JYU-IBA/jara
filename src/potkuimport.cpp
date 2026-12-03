/*

    JaRA, a program for time-of-flight elastic recoil detection analysis
    Copyright (C) 2026 Jaakko Julin

    This program is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation; either version 2 of the License, or
    (at your option) any later version.

    See LICENSE.txt for the full license.

 */

#include "potkuimport.h"

#include <algorithm>
#include <cmath>
#include <optional>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMessageBox>
#include <QRegularExpression>
#include <QSettings>

#include "defaults.h"
#include "elements.h"
#include "project.h"
#include "units.h"

namespace {

// µg/cm² of 1 nm of 1 g/cm³, with the constants Potku makes the foil thickness of tof.in with
constexpr double PotkuMicrogramsPerNanometre = 6.0221409e+23 * 1.660548782e-27 * 100;
// Potku's angle calibration applies to all events, JaRA's to the ToF channels of its fit
constexpr double AllTofChannels = 1e6;

bool readJson(const QString &path, QJsonObject &object, QString &errorMessage) {
    QFile file(path);
    if(!file.open(QIODevice::ReadOnly)) {
        errorMessage = file.errorString();
        return false;
    }
    QJsonParseError error;
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &error);
    if(!document.isObject()) {
        errorMessage = error.error != QJsonParseError::NoError ? error.errorString() : QStringLiteral("Not a JSON object.");
        return false;
    }
    object = document.object();
    return true;
}

// dir/base + suffix when it exists, otherwise the first file with the suffix by name, empty when there is none
QString findFile(const QDir &dir, const QString &base, const QString &suffix) {
    if(!base.isEmpty() && QFileInfo(dir.filePath(base + suffix)).isFile()) {
        return dir.filePath(base + suffix);
    }
    const QStringList files = dir.entryList({"*" + suffix}, QDir::Files, QDir::Name);
    return files.isEmpty() ? QString() : dir.filePath(files.first());
}

// Subdirectories named PREFIX + number + "-" + name, by the number, as Potku orders them
QList<std::pair<QString, QString>> numberedDirectories(const QDir &dir, const QString &prefix) {
    const QRegularExpression pattern("^" + prefix + R"((\d+)-(.*)$)");
    QList<std::tuple<int, QString, QString>> found;
    for(const QString &entry : dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
        const QRegularExpressionMatch match = pattern.match(entry);
        if(match.hasMatch()) {
            found.append({match.captured(1).toInt(), entry, match.captured(2)});
        }
    }
    std::stable_sort(found.begin(), found.end(), [](const auto &a, const auto &b) { return std::get<0>(a) < std::get<0>(b); });
    QList<std::pair<QString, QString>> result; // Directory and name
    for(const auto &[number, entry, name] : found) {
        result.append({entry, name});
    }
    return result;
}

// Potku's element strings, "63Cu", "Cu" or with an amount, "12C 1.0"
bool parseNuclide(const QString &text, int &z, int &a) {
    const QString nuclide = text.trimmed().section(' ', 0, 0);
    return !nuclide.isEmpty() && Elements::parse(nuclide, z, a) && Elements::isKnown(z);
}

int mostAbundantIsotope(int z) {
    int best = 0;
    double abundance = -1;
    for(const Elements::Isotope &isotope : Elements::isotopes(z)) {
        if(isotope.abundance > abundance) {
            abundance = isotope.abundance;
            best = isotope.a;
        }
    }
    return best;
}

// The settings of a request's defaults or of a measurement with its own
struct PotkuSettings {
    std::optional<ExperimentalSettings> experimental;
    std::optional<DetectorSettings> detector;
    std::optional<DepthProfile> profile; // Its parameters, without selections
};

ExperimentalSettings experimentalFrom(const QJsonObject &measurement, const QJsonObject &target, const QString &where,
                                      QStringList &warnings) {
    ExperimentalSettings settings;
    const QJsonObject beam = measurement["beam"].toObject();
    const QString ion = beam["ion"].toString();
    int z = 0;
    int a = 0;
    if(!parseNuclide(ion, z, a)) {
        warnings.append(QString("%1: the beam ion \"%2\" is not known, the beam is left without an ion.").arg(where, ion));
    } else {
        if(a == 0) {
            a = mostAbundantIsotope(z);
            warnings.append(QString("%1: the beam ion %2 has no mass number, %3 is used.").arg(where, ion, Elements::label(z, a)));
        }
        settings.beamZ = z;
        settings.beamA = a;
    }
    settings.beamEnergy = beam["energy"].toDouble() * Units::Megaelectronvolt;
    settings.incidentAngle = target["target_theta"].toDouble() * Units::Degree;
    return settings;
}

// Efficiency files of Potku's detector: "1H.eff", or "1H-comment.eff" as Potku strips what follows a dash. A file of
// an element is the curve of its most abundant isotope, which JaRA uses for selections of the element.
QList<EfficiencyCurve> efficienciesFrom(const QDir &dir, const QString &where, QStringList &warnings) {
    QList<EfficiencyCurve> curves;
    for(const QString &fileName : dir.entryList({"*.eff"}, QDir::Files, QDir::Name)) {
        const QString nuclide = fileName.section('-', 0, 0).section(".eff", 0, 0);
        EfficiencyCurve curve;
        if(!parseNuclide(nuclide, curve.z, curve.a)) {
            warnings.append(QString("%1: efficiency file %2 is left out, %3 is not an element or isotope.")
                                    .arg(where, fileName, nuclide));
            continue;
        }
        const bool element = curve.a == 0;
        if(element) {
            curve.a = mostAbundantIsotope(curve.z);
        }
        QFile file(dir.filePath(fileName));
        if(!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
            warnings.append(QString("%1: efficiency file %2 cannot be read: %3").arg(where, fileName, file.errorString()));
            continue;
        }
        while(!file.atEnd()) {
            const QStringList fields = QString::fromUtf8(file.readLine()).simplified().split(' ', Qt::SkipEmptyParts);
            bool energyOk = false;
            bool efficiencyOk = false;
            const double energy = fields.size() >= 2 ? fields[0].toDouble(&energyOk) : 0;
            const double value = fields.size() >= 2 ? fields[1].toDouble(&efficiencyOk) : 0;
            if(energyOk && efficiencyOk) {
                curve.points.append(QPointF(energy * Units::Megaelectronvolt, value));
            }
        }
        std::stable_sort(curve.points.begin(), curve.points.end(),
                         [](const QPointF &a, const QPointF &b) { return a.x() < b.x(); });
        if(curve.points.isEmpty()) {
            warnings.append(QString("%1: efficiency file %2 has no points, it is left out.").arg(where, fileName));
            continue;
        }
        const auto same = std::find_if(curves.begin(), curves.end(), [&curve](const EfficiencyCurve &other) {
            return other.z == curve.z && other.a == curve.a;
        });
        if(same != curves.end()) {
            // The export writes the element's curve also as that of its most abundant isotope
            if(same->points != curve.points) {
                warnings.append(QString("%1: efficiency file %2 is left out, %3 already has a curve.")
                                        .arg(where, fileName, Elements::label(curve.z, curve.a)));
            }
            continue;
        }
        curves.append(curve); // An isotope's own file comes first by name, "1H.eff" before "H.eff"

    }
    sortEfficiencies(curves);
    return curves;
}

DetectorSettings detectorFrom(const QJsonObject &json, const QDir &detectorDirectory, const QString &where,
                              QStringList &warnings) {
    DetectorSettings detector;
    // Not the defaults of new settings: what Potku does not give is left at zero
    detector.tofLength = 0;
    detector.detectorDistance = 0;
    detector.windowWidth = 0;
    detector.scatteringAngle = json["detector_theta"].toDouble() * Units::Degree;
    detector.tofSlope = json["tof_slope"].toDouble();
    detector.tofOffset = json["tof_offset"].toDouble();
    const QJsonArray foils = json["foils"].toArray();
    const QJsonArray tofFoils = json["tof_foils"].toArray();
    auto foil = [&foils](int index) { return index >= 0 && index < foils.size() ? foils[index].toObject() : QJsonObject(); };
    if(tofFoils.size() >= 2) {
        // As Potku makes tof.in: the distance between the last two ToF foils
        const QJsonObject start = foil(tofFoils[tofFoils.size() - 2].toInt(-1));
        const QJsonObject stop = foil(tofFoils[tofFoils.size() - 1].toInt(-1));
        detector.tofLength = (stop["distance"].toDouble() - start["distance"].toDouble()) * Units::Millimetre;
    } else {
        warnings.append(QString("%1: the detector has no two ToF foils, the ToF length is left at zero.").arg(where));
    }
    // tofe_list takes the first layer of the first ToF foil as carbon, of the areal density given by its thickness and
    // density
    const QJsonArray layers = foil(tofFoils.isEmpty() ? -1 : tofFoils[0].toInt(-1))["layers"].toArray();
    if(layers.isEmpty()) {
        warnings.append(QString("%1: the ToF start foil has no layers, the timing detector foil is left out.").arg(where));
        detector.foilThickness = 0;
    } else {
        const QJsonObject layer = layers[0].toObject();
        detector.foilThickness = layer["thickness"].toDouble() * layer["density"].toDouble() * PotkuMicrogramsPerNanometre
                                 * Units::MicrogramPerSquareCentimetre;
        QStringList elements;
        for(const QJsonValue &element : layer["elements"].toArray()) {
            elements.append(element.toString());
        }
        int z = 0;
        int a = 0;
        if(layers.size() > 1 || elements.size() != 1 || !parseNuclide(elements.first(), z, a) || z != 6) {
            warnings.append(QString("%1: the ToF start foil is %2, it is taken as carbon of the same areal density, as "
                                    "Potku's tofe_list does.")
                                    .arg(where, elements.join(", ")));
        }
    }
    detector.foilMaterial = carbon();

    // Potku's angle of an event is slope * timing + offset from the detector angle. JaRA's is
    // atan(position * (width / 2) / distance), position = (timing - centre) / half width, from the window of the energy
    // detector, the foil farthest from the sample. The same angle at the edges of the window gives the half width.
    const double slope = json["angle_slope"].toDouble();
    const double offset = json["angle_offset"].toDouble();
    if(slope != 0) {
        QJsonObject window;
        for(const QJsonValue &value : foils) {
            if(window.isEmpty() || value.toObject()["distance"].toDouble() > window["distance"].toDouble()) {
                window = value.toObject();
            }
        }
        const double distance = window["distance"].toDouble() * Units::Millimetre;
        const double width = (window["type"].toString() == "rectangular" ? window["size"].toArray()[0].toDouble()
                                                                         : window["diameter"].toDouble())
                             * Units::Millimetre;
        if(distance > 0 && width > 0) {
            detector.detectorDistance = distance;
            detector.windowWidth = width;
            AngleCalibration &calibration = detector.angleCalibration;
            calibration.valid = true;
            calibration.halfWidth = std::atan(width / 2 / distance) / std::abs(slope);
            calibration.reversed = slope < 0;
            calibration.referenceTof = 0;
            calibration.centre = {-offset / slope, 0, 0, 0};
            calibration.centreOrder = 0;
            calibration.tofMin = 0;
            calibration.tofMax = AllTofChannels;
        } else {
            warnings.append(QString("%1: the angle calibration is left out, the energy detector foil has no distance or "
                                    "size.")
                                    .arg(where));
        }
    }
    detector.efficiencies = efficienciesFrom(QDir(detectorDirectory.filePath("Efficiency_files")), where, warnings);
    return detector;
}

DepthProfile profileFrom(const QJsonObject &json) {
    const QJsonObject depth = json["depth_profiles"].toObject();
    DepthProfile profile;
    profile.name = QStringLiteral("Depth profile");
    profile.density = depth["reference_density"].toDouble(profile.density / 1000) * 1000; // g/cm³ to kg/m³
    profile.stoppingBinWidth = depth["depth_step_for_stopping"].toDouble() * Units::ThinFilmUnit;
    profile.binWidth = depth["depth_step_for_output"].toDouble() * Units::ThinFilmUnit;
    profile.maxDepth = depth["number_of_depth_steps"].toDouble() * profile.stoppingBinWidth;
    profile.autoMaxDepth = false;
    profile.autoNormalization = false;
    profile.normalizationMin = depth["depth_for_concentration_from"].toDouble() * Units::ThinFilmUnit;
    profile.normalizationMax = depth["depth_for_concentration_to"].toDouble() * Units::ThinFilmUnit;
    if(profile.stoppingBinWidth <= 0 || profile.binWidth <= 0 || profile.maxDepth <= 0) {
        const DepthProfile defaults;
        profile.stoppingBinWidth = defaults.stoppingBinWidth;
        profile.binWidth = defaults.binWidth;
        profile.maxDepth = defaults.maxDepth;
        profile.autoMaxDepth = true;
    }
    return profile;
}

// The settings files in a directory: Default with its own names, a measurement with any names. Missing files are left
// out.
PotkuSettings settingsFrom(const QDir &dir, const QString &base, const QString &where, QStringList &warnings) {
    PotkuSettings settings;
    QString errorMessage;
    QJsonObject measurement;
    QJsonObject target;
    const QString measurementFile = findFile(dir, base, ".measurement");
    const QString targetFile = findFile(dir, base, ".target");
    if(!measurementFile.isEmpty() && !targetFile.isEmpty()) {
        if(readJson(measurementFile, measurement, errorMessage) && readJson(targetFile, target, errorMessage)) {
            settings.experimental = experimentalFrom(measurement, target, where, warnings);
        } else {
            warnings.append(QString("%1: the beam or target settings cannot be read: %2").arg(where, errorMessage));
        }
    }
    const QDir detectorDirectory(dir.filePath("Detector"));
    const QString detectorFile = findFile(detectorDirectory, base, ".detector");
    QJsonObject detector;
    if(!detectorFile.isEmpty()) {
        if(readJson(detectorFile, detector, errorMessage)) {
            settings.detector = detectorFrom(detector, detectorDirectory, where, warnings);
        } else {
            warnings.append(QString("%1: the detector settings cannot be read: %2").arg(where, errorMessage));
        }
    }
    // Default_element.profile is of the simulation, Default.profile comes first by name
    const QString profileFile = findFile(dir, base, ".profile");
    QJsonObject profile;
    if(!profileFile.isEmpty() && readJson(profileFile, profile, errorMessage) && profile.contains("depth_profiles")) {
        settings.profile = profileFrom(profile);
    }
    return settings;
}

// Settings equal to these but for the name, already in the project, or these added with a unique name
ExperimentalSettings *sharedSettings(Project &project, ExperimentalSettings settings) {
    auto unnamed = [](const ExperimentalSettings &s) {
        QJsonObject json = settingsToJson(s);
        json.remove("name");
        return json;
    };
    for(size_t i = 0; i < project.settingsCount(); i++) {
        if(unnamed(*project.settings(i)) == unnamed(settings)) {
            return project.settings(i);
        }
    }
    settings.name = project.uniqueSettingsName(settings.name);
    return project.addSettings(settings);
}

DetectorSettings *sharedDetector(Project &project, DetectorSettings detector) {
    auto unnamed = [](const DetectorSettings &d) {
        QJsonObject json = detectorToJson(d);
        json.remove("name");
        return json;
    };
    for(size_t i = 0; i < project.detectorCount(); i++) {
        if(unnamed(*project.detector(i)) == unnamed(detector)) {
            return project.detector(i);
        }
    }
    detector.name = project.uniqueDetectorName(detector.name);
    return project.addDetector(detector);
}

// Consecutive equal points and points repeating the first one at the end are left out, Potku may close its polygons
// with them
QList<QPointF> cleanPolygon(const QList<QPointF> &points) {
    QList<QPointF> polygon;
    for(const QPointF &point : points) {
        if(polygon.isEmpty() || polygon.last() != point) {
            polygon.append(point);
        }
    }
    while(polygon.size() > 1 && polygon.last() == polygon.first()) {
        polygon.removeLast();
    }
    return polygon;
}

// Lines of Potku's .selections file, see potkuexport.cpp
QList<Cut> cutsFrom(const QString &fileName, const QString &where, QStringList &warnings) {
    QList<Cut> cuts;
    QFile file(fileName);
    if(!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return cuts;
    }
    int lineNumber = 0;
    while(!file.atEnd()) {
        lineNumber++;
        const QString line = QString::fromUtf8(file.readLine()).trimmed();
        if(line.isEmpty()) {
            continue;
        }
        const QStringList fields = line.split(QStringLiteral("    "));
        auto skip = [&](const QString &reason) {
            warnings.append(QString("%1: selection on line %2 of %3 is left out, %4.")
                                    .arg(where)
                                    .arg(lineNumber)
                                    .arg(QFileInfo(fileName).fileName(), reason));
        };
        if(fields.size() < 7) {
            skip(QStringLiteral("it cannot be read"));
            continue;
        }
        Cut cut;
        const QString type = fields[0].trimmed();
        if(type == "RBS") {
            // The element is the incident ion, the scattering element the target atom
            cut.type = CutType::Scattered;
            if(!parseNuclide(fields[4], cut.z, cut.a)) {
                skip(QString("the scattering element \"%1\" is not known").arg(fields[4]));
                continue;
            }
        } else if(type == "ERD") {
            if(!parseNuclide(fields[2].trimmed() + fields[1].trimmed(), cut.z, cut.a)) {
                skip(QString("the element \"%1%2\" is not known").arg(fields[2].trimmed(), fields[1].trimmed()));
                continue;
            }
        } else {
            skip(QString("its type \"%1\" is not ERD or RBS").arg(type));
            continue;
        }
        if(cut.a != 0 && !Elements::hasIsotope(cut.z, cut.a)) {
            skip(QString("%1 is not a known isotope").arg(Elements::label(cut.z, cut.a)));
            continue;
        }
        bool weightOk = false;
        const double weight = fields[3].toDouble(&weightOk);
        cut.weight = weightOk ? weight : 1;
        // The weight of an isotope standing for its element, as the export writes it. Not of the only isotope of an
        // element, whose weight is 1 anyway.
        if(cut.a != 0 && canRepresentElement(cut.z, cut.a)) {
            const double abundance = Elements::abundance(cut.z, cut.a);
            if(abundance > 0 && abundance < 1 - 1e-6 && std::abs(cut.weight * abundance - 1) < 1e-6) {
                cut.representsElement = true;
                cut.weight = 1;
            }
        }
        if(cut.weight < MinCutWeight || cut.weight > MaxCutWeight) {
            warnings.append(QString("%1: the weight factor %2 of %3 is limited to %4–%5.")
                                    .arg(where)
                                    .arg(cut.weight)
                                    .arg(cutLabel(cut, false))
                                    .arg(MinCutWeight)
                                    .arg(MaxCutWeight));
            cut.weight = std::clamp(cut.weight, MinCutWeight, MaxCutWeight);
        }
        const QColor color(fields[5].trimmed());
        cut.color = color.isValid() ? color : Defaults::elementColor(cut.z);
        const QStringList coordinates = fields[6].trimmed().split(';');
        const QStringList x = coordinates.value(0).split(',', Qt::SkipEmptyParts);
        const QStringList y = coordinates.value(1).split(',', Qt::SkipEmptyParts);
        QList<QPointF> points;
        for(qsizetype i = 0; i < std::min(x.size(), y.size()); i++) {
            points.append(QPointF(x[i].trimmed().toDouble(), y[i].trimmed().toDouble()));
        }
        cut.polygon = cleanPolygon(points);
        if(coordinates.size() != 2 || x.size() != y.size() || cut.polygon.size() < 3) {
            skip(QStringLiteral("its points cannot be read"));
            continue;
        }
        cuts.append(cut);
    }
    return cuts;
}

// Selections of Potku's latest depth profile of the measurement, from the cut files listed on the third line of
// Depth_profiles/widget_depth_profile.save ("Data/Cuts/NAME.10B.ERD.0.cut", tab separated): their element or isotope
// and type, "ERD" or "RBS_" + the target atom. Empty when there is no such file.
QList<std::pair<QString, QString>> profileSelections(const QDir &measurementDir) {
    QList<std::pair<QString, QString>> selections;
    QFile file(measurementDir.filePath("Depth_profiles/widget_depth_profile.save"));
    if(!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return selections;
    }
    const QStringList lines = QString::fromUtf8(file.readAll()).split('\n');
    for(const QString &cutFile : lines.value(2).split('\t', Qt::SkipEmptyParts)) {
        const QStringList parts = QFileInfo(cutFile.trimmed()).fileName().split('.');
        if(parts.size() >= 5) {
            selections.append({parts[parts.size() - 4], parts[parts.size() - 3]});
        }
    }
    return selections;
}

// The cut as named in Potku's cut files, see profileSelections()
bool isProfileSelection(const Cut &cut, int beamZ, int beamA, const QList<std::pair<QString, QString>> &selections) {
    for(const auto &[nuclide, type] : selections) {
        if(cut.type == CutType::Scattered) {
            if(nuclide == Elements::label(beamZ, beamA) && type == "RBS_" + Elements::label(cut.z, cut.a)) {
                return true;
            }
        } else if(nuclide == Elements::label(cut.z, cut.a) && type == "ERD") {
            return true;
        }
    }
    return false;
}

QString requestFile(const QString &path) {
    const QFileInfo info(path);
    if(info.isFile()) {
        return info.suffix() == "request" ? info.absoluteFilePath() : QString();
    }
    if(info.isDir()) {
        const QDir dir(info.absoluteFilePath());
        const QString named = info.completeBaseName() + ".request";
        if(QFileInfo(dir.filePath(named)).isFile()) {
            return dir.filePath(named);
        }
        const QStringList files = dir.entryList({"*.request"}, QDir::Files, QDir::Name);
        return files.isEmpty() ? QString() : dir.filePath(files.first());
    }
    return QString();
}

} // namespace

void showPotkuImportWarnings(QWidget *parent, const QString &path, const QStringList &warnings) {
    if(warnings.isEmpty()) {
        return;
    }
    QMessageBox box(QMessageBox::Information, "Potku Project",
                    QString("Some things in %1 could not be imported as they are.").arg(QDir::toNativeSeparators(path)),
                    QMessageBox::Ok, parent);
    box.setDetailedText(warnings.join('\n'));
    box.exec();
}

bool isPotkuRequest(const QString &path) {
    return !requestFile(path).isEmpty();
}

std::unique_ptr<Project> importPotkuRequest(const QString &path, QStringList &warnings, QString &errorMessage) {
    warnings.clear();
    const QString request = requestFile(path);
    if(request.isEmpty()) {
        errorMessage = QString("%1 is not a Potku request (a .request file or a directory with one).").arg(path);
        return nullptr;
    }
    const QDir root = QFileInfo(request).absoluteDir();
    auto project = std::make_unique<Project>();
    // The name of the request, or of its file
    const QSettings ini(request, QSettings::IniFormat);
    const QString requestName = ini.value("meta/request_name").toString().replace(QStringLiteral("%%"), QStringLiteral("%"));
    project->setName(requestName.isEmpty() ? QFileInfo(request).completeBaseName() : requestName);

    const PotkuSettings defaults = settingsFrom(QDir(root.filePath("Default")), QStringLiteral("Default"),
                                                QStringLiteral("Default settings"), warnings);
    int measurements = 0;
    for(const auto &[sampleDirectory, sampleName] : numberedDirectories(root, QStringLiteral("Sample_"))) {
        const QDir sampleDir(root.filePath(sampleDirectory));
        // Unnamed samples, "Sample_01-", by their numbers
        Sample *sample = project->addSample(sampleName.isEmpty() ? sampleDirectory.chopped(1) : sampleName);
        for(const auto &[measurementDirectory, directoryName] : numberedDirectories(sampleDir, QStringLiteral("Measurement_"))) {
            const QDir dir(sampleDir.filePath(measurementDirectory));
            const QString infoFile = findFile(dir, directoryName, ".info");
            QJsonObject info;
            if(!infoFile.isEmpty()) {
                QString infoError;
                if(!readJson(infoFile, info, infoError)) {
                    warnings.append(QString("%1 / %2: %3 cannot be read: %4")
                                            .arg(sample->name, directoryName, QFileInfo(infoFile).fileName(), infoError));
                }
            }
            auto measurement = std::make_unique<Measurement>();
            measurement->name = info["name"].toString(directoryName);
            measurement->description = info["description"].toString();
            const QString where = QString("%1 / %2").arg(sample->name, measurement->name);
            const QDir dataDir(dir.filePath("Data"));
            const QString data = findFile(dataDir, measurement->name, ".asc");
            if(data.isEmpty()) {
                warnings.append(QString("%1 is left out, it has no data file (Data/*.asc).").arg(where));
                continue;
            }
            measurement->path = QFileInfo(data).absoluteFilePath();

            // Settings of its own when it does not use the request's, the request's for any that are missing
            PotkuSettings settings = defaults;
            const QString settingsName = info["use_request_settings"].toBool(true) ? QStringLiteral("Default") : measurement->name;
            if(!info["use_request_settings"].toBool(true)) {
                const PotkuSettings own = settingsFrom(dir, QString(), where, warnings);
                settings.experimental = own.experimental ? own.experimental : defaults.experimental;
                settings.detector = own.detector ? own.detector : defaults.detector;
                settings.profile = own.profile ? own.profile : defaults.profile;
            }
            if(settings.experimental) {
                settings.experimental->name = settingsName;
                measurement->settings = sharedSettings(*project, *settings.experimental);
            } else {
                warnings.append(QString("%1 has no beam or target settings.").arg(where));
            }
            if(settings.detector) {
                settings.detector->name = settingsName;
                measurement->detector = sharedDetector(*project, *settings.detector);
            } else {
                warnings.append(QString("%1 has no detector settings.").arg(where));
            }

            measurement->cuts = cutsFrom(dataDir.filePath(measurement->name + ".selections"), where, warnings);
            measurement->assignCutIds();
            measurement->sortCuts();
            if(!measurement->cuts.isEmpty()) {
                auto profile = std::make_unique<DepthProfile>(settings.profile ? *settings.profile : DepthProfile{});
                if(!settings.profile) {
                    profile->name = QStringLiteral("Depth profile");
                }
                // Potku keeps isotopes of an element apart in its depth profiles
                profile->separateIsotopes = true;
                // The selections of Potku's latest depth profile, or all
                const auto selections = profileSelections(dir);
                const int beamZ = measurement->settings ? measurement->settings->beamZ : 0;
                const int beamA = measurement->settings ? measurement->settings->beamA : 0;
                for(const Cut &cut : measurement->cuts) {
                    if(selections.isEmpty() || isProfileSelection(cut, beamZ, beamA, selections)) {
                        profile->cutIds.append(cut.id);
                    }
                }
                if(profile->cutIds.isEmpty()) {
                    for(const Cut &cut : measurement->cuts) {
                        profile->cutIds.append(cut.id);
                    }
                }
                measurement->depthProfiles.push_back(std::move(profile));
            }
            sample->measurements.push_back(std::move(measurement));
            measurements++;
        }
    }
    if(measurements == 0) {
        errorMessage = QString("%1 has no measurements with data files.").arg(QDir::toNativeSeparators(root.path()));
        return nullptr;
    }
    project->sortByName();
    project->setModified(true);
    return project;
}
