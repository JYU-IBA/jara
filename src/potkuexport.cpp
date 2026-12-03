/*

    JaRA, a program for time-of-flight elastic recoil detection analysis
    Copyright (C) 2026 Jaakko Julin

    This program is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation; either version 2 of the License, or
    (at your option) any later version.

    See LICENSE.txt for the full license.

 */

#include "potkuexport.h"

#include <algorithm>
#include <cmath>
#include <optional>
#include <utility>

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QTemporaryDir>

#include "anglecalibration.h"
#include "archive.h"
#include "defaults.h"
#include "depthprofile.h"
#include "elements.h"
#include "eventstore.h"
#include "project.h"
#include "tofedata.h"
#include "units.h"

namespace {

// Potku's default detector foils, in mm: a thin foil, the ToF start foil, the ToF stop foil and the energy detector.
// JaRA knows only the ToF length and the distance of the energy detector.
constexpr double FirstFoilDistance = 256;
constexpr double StartFoilDistance = 356;
constexpr double StopToEnergyDetector = 63; // From the ToF stop foil, 979 → 1042 mm in Potku's defaults
constexpr double EnergyDetectorSize = 14; // Of the rectangle
// The first size of a rectangular foil is its width in the scattering plane, the second its height: MCERD spans
// size[0] along (cos θ, 0, −sin θ) of the detector angle θ in the x-z plane, size[1] along y (init_detector.c).
constexpr double FoilDensity = 2.25; // g/cm³, of carbon, converts the areal density of the start foil to nm
// µg/cm² of 1 nm of 1 g/cm³, with the constants Potku converts the thickness back with
constexpr double PotkuMicrogramsPerNanometre = 6.0221409e+23 * 1.660548782e-27 * 100;

// Potku's defaults of what JaRA has no settings for, and of missing settings
const QString DefaultIon = QStringLiteral("35Cl");
constexpr double DefaultEnergy = 10; // MeV
constexpr double DefaultTargetAngle = 20.5; // Degrees
constexpr double DefaultDetectorAngle = 41; // Degrees
constexpr double DefaultSpectrumChannelWidth = 0.025; // MeV

// Not allowed in file names on some systems. Dots separate the parts of Potku's cut file names, so they are replaced
// too.
QString safeName(QString name, const QString &fallback) {
    static const QRegularExpression unsafe(QStringLiteral(R"([/\\:*?"<>|.\x00-\x1f])"));
    name.replace(unsafe, QStringLiteral("_"));
    name = name.trimmed();
    return name.isEmpty() ? fallback : name;
}

// To 12 significant digits, so that converted units are not shown as 14.999999999999998
double tidy(double value) {
    return QString::number(value, 'g', 12).toDouble();
}

QByteArray toJson(const QJsonObject &object) {
    return QJsonDocument(object).toJson(QJsonDocument::Indented);
}

// Name, description and modification times, as Potku has them in its settings files
void addGeneral(QJsonObject &object, const QString &name, const QString &description, const QDateTime &time) {
    object["name"] = name;
    object["description"] = description;
    object["modification_time"] = time.toString(Qt::ISODate);
    object["modification_time_unix"] = static_cast<double>(time.toMSecsSinceEpoch()) / 1000;
}

QJsonObject circularFoil(const QString &name, double diameter, double distance, const QJsonArray &layers) {
    return {{"name", name}, {"type", "circular"}, {"distance", distance}, {"layers", layers}, {"transmission", 1.0},
            {"diameter", diameter}};
}

QJsonObject layer(const QString &name, const QJsonArray &elements, double thickness, double density) {
    return {{"name", name}, {"elements", elements}, {"thickness", thickness}, {"density", density}, {"start_depth", 0.0}};
}

// Contents of Potku's settings files, without names, descriptions and times so that they can be compared
struct PotkuSettings {
    QJsonObject measurement; // "run" and "beam" of the .measurement file
    QJsonObject target;
    QJsonObject profile; // Without "general"
    QJsonObject detector;
    QList<std::pair<QString, QByteArray>> efficiencies; // File name and contents
    bool operator==(const PotkuSettings &) const = default;
};

// Depths of a depth profile that JaRA may find automatically, in atoms/m²
struct ProfileDepths {
    double maxDepth = 0;
    double normalizationMin = 0;
    double normalizationMax = 0;
};

// The depths as the profile was calculated: an automatic maximum depth and normalization interval are found by
// iterating the profile as its tab does. The stored values when they are set by the user or the profile cannot be
// calculated.
ProfileDepths profileDepths(const Measurement &measurement, const DepthProfile &profile, const std::vector<ToFEEvent> &events,
                            const QString &where, QStringList &warnings) {
    ProfileDepths depths{profile.maxDepth, profile.normalizationMin, profile.normalizationMax};
    if(!profile.autoMaxDepth && !profile.autoNormalization) {
        return depths;
    }
    DepthProfileCalculation calculation(events, depthProfileInputs(measurement, profile));
    if(calculation.isValid()) {
        const DepthProfilePreferences preferences = Defaults::depthProfilePreferences();
        for(int i = 0; i < preferences.maxIterations; i++) {
            calculation.iterate();
            if(calculation.lastChange() < preferences.tolerance) {
                break;
            }
        }
    }
    const DepthProfileResult result = calculation.isValid() ? binDepthProfile(calculation, profile) : DepthProfileResult{};
    if(!calculation.isValid() || !result.errorMessage.isEmpty()) {
        warnings.append(QString("%1: depth profile %2 could not be calculated (%3), its stored maximum depth and "
                                "normalization interval are exported instead of the automatic ones.")
                                .arg(where, profile.name,
                                     calculation.isValid() ? result.errorMessage : calculation.errorMessage()));
        return depths;
    }
    if(profile.autoMaxDepth) {
        depths.maxDepth = calculation.maxDepth();
    }
    if(profile.autoNormalization) {
        depths.normalizationMin = result.normalizationMin;
        depths.normalizationMax = result.normalizationMax;
    }
    return depths;
}

// Warnings about shared settings name the settings, not the measurement, and are given once
PotkuSettings potkuSettings(const Measurement &measurement, const std::vector<ToFEEvent> &events, const QString &where,
                            QStringList &warnings) {
    PotkuSettings result;
    const ExperimentalSettings *settings = measurement.settings;
    const DetectorSettings *detector = measurement.detector;
    if(!settings) {
        warnings.append(QString("%1 has no experimental settings, Potku's defaults are used.").arg(where));
    }
    if(!detector) {
        warnings.append(QString("%1 has no detector settings, Potku's defaults are used.").arg(where));
    }

    // Potku's default run, JaRA does not know the fluence or the charge state
    const QJsonObject beam{{"ion", settings ? Elements::label(settings->beamZ, settings->beamA) : DefaultIon},
                           {"energy", settings ? tidy(settings->beamEnergy / Units::Megaelectronvolt) : DefaultEnergy},
                           {"charge", 4},
                           {"energy_distribution", 0.0},
                           {"spot_size", QJsonArray{3.0, 5.0}},
                           {"divergence", 0.0},
                           {"profile", "uniform"}};
    result.measurement = {
            {"run", QJsonObject{{"fluence", 5e11}, {"current", 1.07}, {"charge", 0.641}, {"time", 600.0}}},
            {"beam", beam}};

    result.target = {{"target_type", "AFM"},
                     {"scattering_element", "4He 3.0"},
                     {"image_size", QJsonArray{1024, 1024}},
                     {"image_file", ""},
                     {"layers", QJsonArray()},
                     {"target_theta", settings ? tidy(settings->incidentAngle / Units::Degree) : DefaultTargetAngle},
                     {"manual_reference_density", 0.0},
                     {"use_manual_reference_density", false}};

    // Parameters of the first depth profile, or JaRA's defaults of new ones
    const DepthProfile defaultProfile;
    const DepthProfile &profile = measurement.depthProfiles.empty() ? defaultProfile : *measurement.depthProfiles.front();
    if(measurement.depthProfiles.size() > 1) {
        warnings.append(QString("%1 has %2 depth profiles, the parameters of the first one, %3, are exported.")
                                .arg(where)
                                .arg(measurement.depthProfiles.size())
                                .arg(profile.name));
    }
    const double stoppingStep = std::max(1.0, std::round(profile.stoppingBinWidth / Units::ThinFilmUnit));
    const double outputStep = std::max(1.0, std::round(profile.binWidth / Units::ThinFilmUnit));
    // Without a depth profile, JaRA's defaults of new ones as they are, there is no calculation to take them from
    const ProfileDepths depths = measurement.depthProfiles.empty()
                                         ? ProfileDepths{profile.maxDepth, profile.normalizationMin, profile.normalizationMax}
                                         : profileDepths(measurement, profile, events, where, warnings);
    const double depthSteps = std::max(1.0, std::ceil(depths.maxDepth / Units::ThinFilmUnit / stoppingStep));
    const double channelWidth = measurement.spectra.empty()
                                        ? DefaultSpectrumChannelWidth
                                        : tidy(measurement.spectra.front()->binWidth / Units::Megaelectronvolt);
    const int splits = measurement.splitAnalyses.empty() ? DefaultSplitParts : measurement.splitAnalyses.front()->parts;
    result.profile = {
            {"depth_profiles", QJsonObject{{"reference_density", tidy(profile.density / 1000)}, // kg/m³ to g/cm³
                                           {"number_of_depth_steps", static_cast<int>(depthSteps)},
                                           {"depth_step_for_stopping", static_cast<int>(stoppingStep)},
                                           {"depth_step_for_output", static_cast<int>(outputStep)},
                                           {"depth_for_concentration_from", tidy(depths.normalizationMin / Units::ThinFilmUnit)},
                                           {"depth_for_concentration_to", tidy(depths.normalizationMax / Units::ThinFilmUnit)}}},
            {"energy_spectra", QJsonObject{{"channel_width", channelWidth}}},
            {"composition_changes", QJsonObject{{"reference_cut", ""}, {"number_of_splits", splits}, {"normalization", "First"}}}};

    // The ToF start foil has the material and areal density of JaRA's timing detector foil, the stop foil is one ToF
    // length after it. The energy detector is at its distance when it is set.
    const DetectorSettings defaults;
    const DetectorSettings &d = detector ? *detector : defaults;
    const double tofLength = detector ? d.tofLength / Units::Millimetre : 623.0; // Potku's default foils otherwise
    const double stopDistance = tidy(StartFoilDistance + tofLength);
    const double energyDistance = d.detectorDistance > 0 ? tidy(d.detectorDistance / Units::Millimetre)
                                                         : stopDistance + StopToEnergyDetector;
    const double energySize = d.windowWidth > 0 ? tidy(d.windowWidth / Units::Millimetre) : EnergyDetectorSize;
    QJsonArray startElements;
    for(const MaterialElement &element : d.foilMaterial.elements) {
        startElements.append(QString("%1 %2").arg(Elements::symbol(element.z)).arg(element.fraction));
    }
    const double startThickness =
            tidy(d.foilThickness / Units::MicrogramPerSquareCentimetre / (PotkuMicrogramsPerNanometre * FoilDensity));
    const QJsonArray carbon12{"12C 1.0"};
    const QJsonArray foils{
            circularFoil("Foil1", 7.0, FirstFoilDistance, {layer("Layer_12C", carbon12, 0.1, 2.25)}),
            circularFoil("Foil2", 10.0, StartFoilDistance, {layer("Layer_start", startElements, startThickness, FoilDensity)}),
            circularFoil("Foil3", 18.0, stopDistance, {layer("Layer_12C", carbon12, 44.4, 2.25)}),
            QJsonObject{{"name", "Foil4"},
                        {"type", "rectangular"},
                        {"distance", energyDistance},
                        {"layers", QJsonArray{layer("Layer_28Si", {"14N 0.57", "28Si 0.43"}, 100.0, 3.44)}},
                        {"transmission", 1.0},
                        {"size", QJsonArray{energySize, EnergyDetectorSize}}}};

    // Potku's angle of an event is the timing times the slope plus the offset, added to the detector angle. JaRA's
    // calibration is linearized at its centre at the reference ToF, the angle at the edges of the window is kept.
    double angleSlope = 0;
    double angleOffset = 0;
    const bool kinematicCorrection = measurement.depthProfiles.empty() || profile.kinematicCorrection;
    if(detector && d.hasAngleCalibration() && kinematicCorrection) {
        const AngleCalibration &calibration = d.angleCalibration;
        angleSlope = windowHalfAngle(d) / calibration.halfWidth * (calibration.reversed ? -1 : 1);
        angleOffset = -angleSlope * calibration.centre[0];
        if(std::any_of(calibration.centre.begin() + 1, calibration.centre.end(), [](double c) { return c != 0; })) {
            warnings.append(QString("Detector settings %1: Potku's angle calibration is linear in the timing, the centre "
                                    "at the reference ToF channel %2 is used for all events.")
                                    .arg(d.name)
                                    .arg(calibration.referenceTof));
        }
    }

    result.detector = {{"detector_type", "TOF"},
                       {"detector_theta", detector ? tidy(d.scatteringAngle / Units::Degree) : DefaultDetectorAngle},
                       {"energyres", 25.0},
                       {"timeres", 500.0},
                       {"virtual_size", QJsonArray{7.0, 7.0}},
                       {"tof_slope", detector ? d.tofSlope : 5.8e-11},
                       {"tof_offset", detector ? d.tofOffset : -1.0e-9},
                       {"angle_slope", angleSlope},
                       {"angle_offset", angleOffset},
                       {"foils", foils},
                       {"tof_foils", QJsonArray{1, 2}}};

    // Energy in MeV and efficiency, one point per line. tofe_list reads the file named after the selection's element or
    // isotope ("Si.eff", "28Si.eff"). A selection of an element has the curve of its most abundant isotope in JaRA,
    // so that curve is also written under the element's name.
    auto efficiencyData = [](const EfficiencyCurve &curve) {
        QByteArray data;
        for(const QPointF &point : curve.points) {
            data += QByteArray::number(point.x() / Units::Megaelectronvolt, 'g', 10) + ' '
                    + QByteArray::number(point.y(), 'g', 10) + '\n';
        }
        return data;
    };
    for(const EfficiencyCurve &curve : d.efficiencies) {
        result.efficiencies.append({Elements::label(curve.z, curve.a) + ".eff", efficiencyData(curve)});
        if(d.efficiency(curve.z, 0) == &curve) {
            result.efficiencies.append({Elements::symbol(curve.z) + ".eff", efficiencyData(curve)});
        }
    }

    // What tofe_list and erd_depth cannot do as JaRA does
    if(detector && d.foilMaterial != carbon()) {
        warnings.append(QString("Detector settings %1: the timing detector foil is %2, tofe_list takes the foil as carbon "
                                "of the same areal density.")
                                .arg(d.name, materialText(d.foilMaterial)));
    }
    if(measurement.physics) {
        PhysicsSettings unnamed = *measurement.physics;
        unnamed.name.clear();
        if(!(unnamed == PhysicsSettings{})) {
            warnings.append(QString("Physics settings %1 are not exported, erd_depth uses JIBAL's stopping and the cross "
                                    "section set in Potku's global settings.")
                                    .arg(measurement.physics->name));
        }
    }
    if(!measurement.depthProfiles.empty()
       && (profile.rangeMin != 0 || profile.rangeMax != 1 || !profile.cutRanges.isEmpty())) {
        warnings.append(QString("%1: depth profile %2 uses only a part of the measurement, erd_depth uses all of it.")
                                .arg(where, profile.name));
    }
    return result;
}

// Where the project is written: an archive (see archive.h), or a directory. Paths start with the request's directory,
// NAME.potku/.
class Output {
public:
    virtual ~Output() = default;
    virtual bool open() = 0;
    virtual bool addData(const QString &path, const QByteArray &data, const QDateTime &modified) = 0;
    virtual bool addDirectory(const QString &path, const QDateTime &modified) = 0;
    virtual bool close() = 0; // The output exists only after this succeeds
    virtual QString errorString() const = 0;
};

class ArchiveOutput : public Output {
public:
    explicit ArchiveOutput(const QString &fileName) : m_writer(fileName, ArchiveWriter::formatOf(fileName)) {}
    bool open() override { return m_writer.open(); }
    bool addData(const QString &path, const QByteArray &data, const QDateTime &modified) override {
        return m_writer.addData(path, data, modified);
    }
    bool addDirectory(const QString &path, const QDateTime &modified) override { return m_writer.addDirectory(path, modified); }
    bool close() override { return m_writer.close(); }
    QString errorString() const override { return m_writer.errorString(); }

private:
    ArchiveWriter m_writer;
};

// The request's directory is the target directory, which must not exist. It is written as a temporary directory next
// to it and renamed when closed, so that a failed export leaves nothing behind.
class DirectoryOutput : public Output {
public:
    DirectoryOutput(const QString &target, const QString &root) : m_target(QFileInfo(target).absoluteFilePath()), m_root(root) {}
    bool open() override {
        if(QFileInfo::exists(m_target)) {
            return fail(QString("%1 already exists.").arg(QDir::toNativeSeparators(m_target)));
        }
        const QFileInfo target(m_target);
        if(!QDir().mkpath(target.absolutePath())) {
            return fail(QString("Could not make the directory %1.").arg(QDir::toNativeSeparators(target.absolutePath())));
        }
        m_temporary = std::make_unique<QTemporaryDir>(target.absoluteDir().filePath("." + target.fileName() + "-XXXXXX"));
        if(!m_temporary->isValid()) {
            return fail(QString("Could not write in %1:\n%2")
                                .arg(QDir::toNativeSeparators(target.absolutePath()), m_temporary->errorString()));
        }
        return true;
    }
    bool addData(const QString &path, const QByteArray &data, const QDateTime &) override {
        const QString fileName = local(path);
        if(!QDir().mkpath(QFileInfo(fileName).absolutePath())) {
            return fail(QString("Could not make the directory for %1.").arg(QDir::toNativeSeparators(fileName)));
        }
        QFile file(fileName);
        if(!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.flush()) {
            return fail(QString("Could not write %1:\n%2").arg(QDir::toNativeSeparators(fileName), file.errorString()));
        }
        return true;
    }
    bool addDirectory(const QString &path, const QDateTime &) override {
        if(!QDir().mkpath(local(path))) {
            return fail(QString("Could not make the directory %1.").arg(QDir::toNativeSeparators(local(path))));
        }
        return true;
    }
    bool close() override {
        if(QFileInfo::exists(m_target)) {
            return fail(QString("%1 already exists.").arg(QDir::toNativeSeparators(m_target)));
        }
        if(!QDir().rename(m_temporary->path(), m_target)) {
            return fail(QString("Could not rename %1 to %2.")
                                .arg(QDir::toNativeSeparators(m_temporary->path()), QDir::toNativeSeparators(m_target)));
        }
        m_temporary->setAutoRemove(false); // It is the target now
        return true;
    }
    QString errorString() const override { return m_errorString; }

private:
    QString local(const QString &path) const {
        return m_temporary->filePath(path.startsWith(m_root) ? path.mid(m_root.size()) : path);
    }
    bool fail(const QString &message) {
        m_errorString = message;
        return false;
    }

    QString m_target;
    QString m_root;
    std::unique_ptr<QTemporaryDir> m_temporary; // Removed with what was written unless renamed to the target
    QString m_errorString;
};

// Writes the settings files into a directory, named after name: Default for the request's defaults, otherwise the
// measurement
bool addSettings(Output &writer, const QString &directory, const QString &name, const PotkuSettings &settings,
                 const QDateTime &time) {
    QJsonObject general;
    addGeneral(general, name, QString(), time);
    QJsonObject measurement = settings.measurement;
    measurement["general"] = general;
    QJsonObject profile = settings.profile;
    profile["general"] = general;
    QJsonObject target = settings.target;
    addGeneral(target, name, QString(), time);
    QJsonObject detector = settings.detector;
    addGeneral(detector, name, QString(), time);
    bool ok = writer.addData(directory + name + ".measurement", toJson(measurement), time)
              && writer.addData(directory + name + ".profile", toJson(profile), time)
              && writer.addData(directory + name + ".target", toJson(target), time)
              && writer.addData(directory + "Detector/" + name + ".detector", toJson(detector), time)
              && writer.addDirectory(directory + "Detector/Efficiency_files", time);
    for(const auto &[fileName, data] : settings.efficiencies) {
        ok = ok && writer.addData(directory + "Detector/Efficiency_files/" + fileName, data, time);
    }
    return ok;
}

// "x1,x2,...;y1,y2,..." in whole channels
QString polygonText(const QList<QPointF> &polygon) {
    QStringList x;
    QStringList y;
    for(const QPointF &point : polygon) {
        x.append(QString::number(std::lround(point.x())));
        y.append(QString::number(std::lround(point.y())));
    }
    return x.join(',') + ';' + y.join(',');
}

// Lines of Potku's .selections file: type, element, mass number, weight factor, scattering element, color and points,
// separated by four spaces. For RBS, the element is the incident ion and the scattering element the target atom.
QByteArray selectionsText(const Measurement &measurement, const QString &where, QStringList &warnings) {
    const QString separator = QStringLiteral("    ");
    QStringList lines;
    int references = 0;
    for(const Cut &cut : measurement.cuts) {
        if(cut.type == CutType::Reference) {
            references++;
            continue;
        }
        QString element = Elements::symbol(cut.z);
        QString isotope = cut.a > 0 ? QString::number(cut.a) : QString();
        QString scatter;
        if(cut.type == CutType::Scattered) {
            if(!measurement.settings) {
                warnings.append(QString("%1: the scattered %2 selection is left out, the incident ion is not known "
                                        "without experimental settings.")
                                        .arg(where, cutLabel(cut, false)));
                continue;
            }
            element = Elements::symbol(measurement.settings->beamZ);
            isotope = QString::number(measurement.settings->beamA);
            scatter = Elements::label(cut.z, cut.a);
        }
        // An isotope standing for its element keeps its mass number, its events weighted by 1 / natural abundance
        const double weight = cut.weight * abundanceCorrection(cut);
        lines.append(QStringList{cut.type == CutType::Scattered ? QStringLiteral("RBS") : QStringLiteral("ERD"), element,
                                 isotope, QString::number(weight, 'g', 10), scatter, cut.color.name(),
                                 polygonText(cut.polygon)}
                             .join(separator));
    }
    if(references > 0) {
        warnings.append(QString("%1: %2 reference selection(s) left out, Potku has no reference selections.")
                                .arg(where)
                                .arg(references));
    }
    return lines.isEmpty() ? QByteArray() : (lines.join('\n') + '\n').toUtf8();
}

// The events as Potku reads them: whole numbers, ToF, E and the timing when there is one, without comments
QByteArray eventsText(const std::vector<ToFEEvent> &events, bool &rounded) {
    QByteArray data;
    data.reserve(static_cast<qsizetype>(events.size()) * 16);
    rounded = false;
    auto append = [&](double value) {
        const double whole = std::round(value);
        rounded = rounded || whole != value;
        data += QByteArray::number(static_cast<qlonglong>(whole));
    };
    for(const ToFEEvent &event : events) {
        append(event.tof);
        data += ' ';
        append(event.energy);
        if(std::isfinite(event.timing)) {
            data += ' ';
            append(event.timing);
        }
        data += '\n';
    }
    return data;
}

} // namespace

bool isPotkuDirectoryName(const QString &fileName) {
    return fileName.endsWith(QStringLiteral(".potku"), Qt::CaseInsensitive);
}

bool exportPotkuProject(Project &project, const QString &fileName, QStringList &warnings, QString &errorMessage) {
    warnings.clear();
    const QDateTime time = QDateTime::currentDateTime();
    // Potku names the request file after its directory
    const bool directory = isPotkuDirectoryName(fileName);
    const QString base = directory ? QFileInfo(fileName).completeBaseName()
                                   : safeName(project.fileName().isEmpty() ? project.displayName()
                                                                           : QFileInfo(project.fileName()).completeBaseName(),
                                              QStringLiteral("project"));
    if(base.isEmpty()) {
        errorMessage = QString("%1 has no name before .potku.").arg(fileName);
        return false;
    }
    const QString root = base + ".potku/";

    std::unique_ptr<Output> output = directory ? std::unique_ptr<Output>(std::make_unique<DirectoryOutput>(fileName, root))
                                               : std::make_unique<ArchiveOutput>(fileName);
    Output &writer = *output;
    auto failed = [&]() {
        errorMessage = writer.errorString();
        return false;
    };
    if(!writer.open()) {
        return failed();
    }
    // An INI file read by Python's configparser, where % starts an interpolation
    QString requestName = project.displayName();
    requestName.replace('%', QStringLiteral("%%")).replace('\n', ' ');
    const QByteArray request = QString("[meta]\nrequest_name = %1\ncreated = %2\nmaster = \nnonslave = \n\n"
                                       "[open_measurements]\n\n")
                                       .arg(requestName, time.toString(Qt::ISODate))
                                       .toUtf8();
    if(!writer.addData(root + base + ".request", request, time)) {
        return failed();
    }

    std::optional<PotkuSettings> defaults; // Of the first measurement exported
    // Uses the events of one measurement at a time, which are freed after unless they are used elsewhere
    QObject eventUser;
    struct UsedEvents {
        EventStore &store;
        Measurement *measurement;
        QObject *user;
        ~UsedEvents() { store.release(measurement, user); }
    };
    for(size_t s = 0; s < project.sampleCount(); s++) {
        const Sample *sample = project.sample(s);
        const QString sampleDirectory =
                root + QString("Sample_%1-%2/").arg(s + 1, 2, 10, QChar('0')).arg(safeName(sample->name, QString()));
        if(!writer.addDirectory(sampleDirectory, time)) {
            return failed();
        }
        int serial = 0;
        for(const auto &measurement : sample->measurements) {
            const QString where = QString("%1 / %2").arg(sample->name, measurement->name);
            const UsedEvents used{project.events(), measurement.get(), &eventUser};
            const MeasurementEvents &data = used.store.events(measurement.get(), &eventUser);
            if(!data.isLoaded()) {
                warnings.append(QString("%1 is left out: %2").arg(where, data.errorMessage));
                continue;
            }
            const std::vector<ToFEEvent> &events = data.list;
            serial++;
            const QString name = safeName(measurement->name, QStringLiteral("measurement"));
            const QString directory = sampleDirectory + QString("Measurement_%1-%2/").arg(serial, 2, 10, QChar('0')).arg(name);
            const PotkuSettings settings = potkuSettings(*measurement, events, where, warnings);
            if(!defaults) {
                defaults = settings;
                QJsonObject info;
                addGeneral(info, QStringLiteral("Default"), QStringLiteral("This is a default measurement."), time);
                info["use_request_settings"] = false;
                if(!writer.addData(root + "Default/Default.info", toJson(info), time)
                   || !addSettings(writer, root + "Default/", QStringLiteral("Default"), settings, time)) {
                    return failed();
                }
            }
            const bool ownSettings = !(settings == *defaults);
            if(ownSettings && !addSettings(writer, directory, name, settings, time)) {
                return failed();
            }
            QJsonObject info;
            addGeneral(info, name, measurement->description, time);
            info["use_request_settings"] = !ownSettings;
            bool rounded = false;
            const QByteArray selections = selectionsText(*measurement, where, warnings);
            bool ok = writer.addData(directory + name + ".info", toJson(info), time)
                      && writer.addData(directory + "Data/" + name + ".asc", eventsText(events, rounded), time)
                      && (selections.isEmpty() || writer.addData(directory + "Data/" + name + ".selections", selections, time));
            // The directories Potku makes for a new measurement
            for(const char *subdirectory : {"Data/Cuts", "Composition_changes/Changes", "Depth_profiles", "Energy_spectra", "tof_in"}) {
                ok = ok && writer.addDirectory(directory + subdirectory, time);
            }
            if(!ok) {
                return failed();
            }
            if(rounded) {
                warnings.append(QString("%1: the data file has values that are not whole numbers, they are rounded for "
                                        "Potku.")
                                        .arg(where));
            }
        }
    }
    if(!defaults) {
        errorMessage = QStringLiteral("The project has no measurements whose data files can be read.");
        return false;
    }
    if(!writer.close()) {
        return failed();
    }
    warnings.removeDuplicates(); // Of settings shared by measurements
    return true;
}
