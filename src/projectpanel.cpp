/*

    JaRA, a program for time-of-flight elastic recoil detection analysis
    Copyright (C) 2026 Jaakko Julin

    This program is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation; either version 2 of the License, or
    (at your option) any later version.

    See LICENSE.txt for the full license.

 */

#include "projectpanel.h"
#include "cutlist.h"
#include "coincidencedialog.h"
#include "defaults.h"
#include "elements.h"
#include "imageview.h"
#include "potkuimport.h"
#include "projectimportdialog.h"
#include "project.h"

#include <algorithm>
#include <functional>

#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QDialogButtonBox>
#include <QDrag>
#include <QDropEvent>
#include <QComboBox>
#include <QDesktopServices>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QHash>
#include <QHeaderView>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QKeyEvent>
#include <QMenu>
#include <QMouseEvent>
#include <QMessageBox>
#include <QMimeData>
#include <QPlainTextEdit>
#include <QSaveFile>
#include <QStyle>
#include <QTableWidget>
#include <QTimer>
#include <QTreeWidget>
#include <QUrl>
#include <QVBoxLayout>

namespace {
// The project information is the first top-level node. Experimental settings come next, then detector settings,
// physics settings, samples, reports and last the files of the project. Under a sample node, measurements come first,
// followed by attached files. Energy spectra, depth profiles and then split analyses are
// under their measurement.
enum NodeType { SampleNode, MeasurementNode, FileNode, SettingsNode, DetectorNode, SpectrumNode, DepthProfileNode, PhysicsNode,
                SplitNode, ReportNode, ProjectNode, HistogramNode, SelectionsNode };
// Under a measurement, the ToF-E histogram and the selections come first, then the spectra, depth profiles and split
// analyses
constexpr int FirstAnalysisChild = 2;
constexpr int FirstSettingsRow = 1; // After the project information
constexpr int TypeRole = Qt::UserRole;
constexpr int IndexRole = Qt::UserRole + 1; // Index in the sample's measurements or files, or the measurement's spectra,
                                            // depth profiles or split analyses
constexpr int ObjectRole = Qt::UserRole + 2; // The sample, measurement, spectrum, depth profile or split analysis, for
                                             // finding it again after sorting

QString displayName(const QString &name) {
    return name.isEmpty() ? QStringLiteral("(unnamed)") : name;
}

NodeType nodeType(const QTreeWidgetItem *item) {
    return static_cast<NodeType>(item->data(0, TypeRole).toInt());
}

int nodeIndex(const QTreeWidgetItem *item) {
    return item->data(0, IndexRole).toInt();
}

QTreeWidgetItem *topLevelOf(QTreeWidgetItem *item) {
    while(item->parent()) {
        item = item->parent();
    }
    return item;
}

// Named items can be renamed in place
QTreeWidgetItem *renamable(QTreeWidgetItem *item) {
    item->setFlags(item->flags() | Qt::ItemIsEditable);
    return item;
}

QTreeWidgetItem *createItem(const QString &text, NodeType type, int index, const QString &path, QStyle::StandardPixmap icon) {
    auto *item = new QTreeWidgetItem({text});
    if(type != MeasurementNode && type != FileNode) {
        item->setFlags(item->flags() & ~Qt::ItemIsDragEnabled); // Only measurements, depth profiles and files can be dragged
    }
    item->setData(0, TypeRole, type);
    item->setData(0, IndexRole, index);
    item->setIcon(0, QApplication::style()->standardIcon(icon));
    item->setToolTip(0, path);
    if(!QFileInfo::exists(path)) {
        item->setForeground(0, Qt::red);
        item->setToolTip(0, path + " (missing)");
    }
    return item;
}

const void *objectOf(const QTreeWidgetItem *item) {
    return reinterpret_cast<const void *>(item->data(0, ObjectRole).value<quintptr>());
}

// The object of the item, which belongs to the project, as its type
template<typename T> T *objectOf(const QTreeWidgetItem *item) {
    return const_cast<T *>(static_cast<const T *>(objectOf(item)));
}

QTreeWidgetItem *createSpectrumItem(const EnergySpectrum &spectrum, int index) {
    auto *item = new QTreeWidgetItem({displayName(spectrum.name)});
    item->setFlags(item->flags() & ~Qt::ItemIsDragEnabled);
    item->setData(0, TypeRole, SpectrumNode);
    item->setData(0, IndexRole, index);
    item->setData(0, ObjectRole, QVariant::fromValue(reinterpret_cast<quintptr>(&spectrum)));
    item->setIcon(0, QApplication::style()->standardIcon(QStyle::SP_FileDialogDetailedView));
    return renamable(item);
}

QTreeWidgetItem *createDepthProfileItem(const DepthProfile &profile, int index) {
    auto *item = new QTreeWidgetItem({displayName(profile.name)}); // Can be dragged, a copy is dropped
    item->setData(0, TypeRole, DepthProfileNode);
    item->setData(0, IndexRole, index);
    item->setData(0, ObjectRole, QVariant::fromValue(reinterpret_cast<quintptr>(&profile)));
    item->setIcon(0, QApplication::style()->standardIcon(QStyle::SP_FileDialogListView));
    return renamable(item);
}

QTreeWidgetItem *createSplitItem(const SplitAnalysis &split, int index) {
    auto *item = new QTreeWidgetItem({displayName(split.name)});
    item->setFlags(item->flags() & ~Qt::ItemIsDragEnabled);
    item->setData(0, TypeRole, SplitNode);
    item->setData(0, IndexRole, index);
    item->setData(0, ObjectRole, QVariant::fromValue(reinterpret_cast<quintptr>(&split)));
    item->setIcon(0, QApplication::style()->standardIcon(QStyle::SP_FileDialogInfoView));
    return renamable(item);
}

QTreeWidgetItem *createProjectItem(const Project &project) {
    auto *item = new QTreeWidgetItem({project.displayName()});
    item->setFlags(item->flags() & ~Qt::ItemIsDragEnabled);
    item->setData(0, TypeRole, ProjectNode);
    item->setIcon(0, QApplication::style()->standardIcon(QStyle::SP_FileDialogInfoView));
    item->setToolTip(0, "Project information");
    return renamable(item);
}

QTreeWidgetItem *createReportItem(const Report &report, int index) {
    auto *item = new QTreeWidgetItem({displayName(report.name)});
    item->setFlags(item->flags() & ~Qt::ItemIsDragEnabled);
    item->setData(0, TypeRole, ReportNode);
    item->setData(0, IndexRole, index);
    item->setData(0, ObjectRole, QVariant::fromValue(reinterpret_cast<quintptr>(&report)));
    item->setIcon(0, QApplication::style()->standardIcon(QStyle::SP_FileDialogContentsView));
    return renamable(item);
}

// The ToF-E histogram, spectra, depth profiles and split analyses of a measurement
bool isAnalysisNode(const QTreeWidgetItem *item) {
    return nodeType(item) == HistogramNode || nodeType(item) == SelectionsNode || nodeType(item) == SpectrumNode
           || nodeType(item) == DepthProfileNode || nodeType(item) == SplitNode;
}

// The second child of a measurement, there is always one. Can be dragged: the selections are copied.
QTreeWidgetItem *createSelectionsItem() {
    auto *item = new QTreeWidgetItem({QStringLiteral("Selections")});
    item->setData(0, TypeRole, SelectionsNode);
    item->setIcon(0, QApplication::style()->standardIcon(QStyle::SP_FileDialogListView));
    return item;
}

// The first child of a measurement, there is always one
QTreeWidgetItem *createHistogramItem() {
    auto *item = new QTreeWidgetItem({QStringLiteral("ToF-E histogram")});
    item->setFlags(item->flags() & ~Qt::ItemIsDragEnabled);
    item->setData(0, TypeRole, HistogramNode);
    item->setIcon(0, QApplication::style()->standardIcon(QStyle::SP_DesktopIcon));
    return item;
}

QTreeWidgetItem *createMeasurementItem(const Measurement &measurement, int index) {
    auto *item = createItem(measurement.name, MeasurementNode, index, measurement.path, QStyle::SP_FileDialogContentsView);
    item->setData(0, ObjectRole, QVariant::fromValue(reinterpret_cast<quintptr>(&measurement)));
    item->addChild(createHistogramItem());
    item->addChild(createSelectionsItem());
    for(size_t i = 0; i < measurement.spectra.size(); i++) {
        item->addChild(createSpectrumItem(*measurement.spectra.at(i), static_cast<int>(i)));
    }
    for(size_t i = 0; i < measurement.depthProfiles.size(); i++) {
        item->addChild(createDepthProfileItem(*measurement.depthProfiles.at(i), static_cast<int>(i)));
    }
    for(size_t i = 0; i < measurement.splitAnalyses.size(); i++) {
        item->addChild(createSplitItem(*measurement.splitAnalyses.at(i), static_cast<int>(i)));
    }
    return renamable(item);
}

// Images are shown in JaRA, see ImageView
QTreeWidgetItem *createFileItem(const AttachedFile &file, int index) {
    return createItem(QFileInfo(file.path).fileName(), FileNode, index, file.path,
                      isImageFile(file.path) ? QStyle::SP_DesktopIcon : QStyle::SP_FileIcon);
}

// Renumbers the nodes of one type after one of them has been removed
void renumberChildren(QTreeWidgetItem *parent, NodeType type) {
    int index = 0;
    for(int i = 0; i < parent->childCount(); i++) {
        if(nodeType(parent->child(i)) == type) {
            parent->child(i)->setData(0, IndexRole, index++);
        }
    }
}

// A dragged measurement, depth profile or attached file is identified by the process and its address. The process is
// checked so that a drag from another JaRA is never taken for one of this project's objects.
const QString MeasurementMimeType = QStringLiteral("application/x-jara-measurement");
const QString DepthProfileMimeType = QStringLiteral("application/x-jara-depth-profile");
const QString FileMimeType = QStringLiteral("application/x-jara-attached-file");
// Dragged samples and measurements also carry a copy of themselves as copied to the clipboard (see
// sampleClipboardJson()) and their project, so that a drop on another project, in another window or another JaRA,
// imports the copy, while a drop on their own project moves them.
const QString ProjectJsonMimeType = QStringLiteral("application/x-jara-project+json");
const QString SourceProjectMimeType = QStringLiteral("application/x-jara-source-project");
// Dragged selections of a measurement: the cuts as copied to the clipboard (see cutsClipboardJson()), and the
// measurement, which they are not dropped on
const QString CutsMimeType = QStringLiteral("application/x-jara-cuts+json");
const QString SourceMeasurementMimeType = QStringLiteral("application/x-jara-source-measurement");

QByteArray dragData(const void *object) {
    return QByteArray::number(QCoreApplication::applicationPid()) + ' ' + QByteArray::number(reinterpret_cast<quintptr>(object));
}

const void *draggedObject(const QMimeData *mimeData, const QString &mimeType) {
    const QList<QByteArray> parts = mimeData->data(mimeType).split(' ');
    if(parts.size() != 2 || parts[0].toLongLong() != QCoreApplication::applicationPid()) {
        return nullptr;
    }
    return reinterpret_cast<const void *>(parts[1].toULongLong());
}

// Measurements can be dragged to another sample, depth profiles to another measurement and attached files between the
// samples and the project. The default drag of
// QTreeWidget would remove the dragged row itself, so the drag is started here and the drop is handled in
// ProjectPanel::eventFilter().
class ProjectTree : public QTreeWidget {
public:
    // A left click on an item, not on its expand arrow, or a middle click. New tab with Ctrl/Cmd or the middle button.
    std::function<void(QTreeWidgetItem *, bool newTab)> clicked;
    std::function<const AttachedFile *(QTreeWidgetItem *)> fileOf; // Of a file item, for dragging it
    // Adds the copy of a dragged sample or measurement and its project, see ProjectJsonMimeType
    std::function<void(QTreeWidgetItem *, QMimeData *)> addCopy;

protected:
    // Return or Enter opens the current item and F2 renames it, the same on all platforms (on macOS Qt would rename
    // with Return)
    void keyPressEvent(QKeyEvent *event) override {
        QTreeWidgetItem *item = currentItem();
        if(item && state() != QAbstractItemView::EditingState) {
            if(event->key() == Qt::Key_F2 && (item->flags() & Qt::ItemIsEditable)) {
                editItem(item);
                return;
            }
            if((event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) && clicked) {
                clicked(item, false);
                return;
            }
        }
        QTreeWidget::keyPressEvent(event);
    }
    void mousePressEvent(QMouseEvent *event) override {
        const QModelIndex index = indexAt(event->position().toPoint());
        m_pressed = index.isValid() && event->position().x() >= visualRect(index).left() ? itemFromIndex(index) : nullptr;
        QTreeWidget::mousePressEvent(event);
    }
    void mouseReleaseEvent(QMouseEvent *event) override {
        QTreeWidget::mouseReleaseEvent(event);
        QTreeWidgetItem *item = itemAt(event->position().toPoint());
        if(clicked && item && item == m_pressed && state() != QAbstractItemView::EditingState) {
            const bool newTab = event->button() == Qt::MiddleButton
                                || (event->modifiers() & (Qt::ControlModifier | Qt::MetaModifier));
            if(event->button() == Qt::LeftButton || event->button() == Qt::MiddleButton) {
                clicked(item, newTab);
            }
        }
        m_pressed = nullptr;
    }
    void startDrag(Qt::DropActions) override {
        QTreeWidgetItem *item = currentItem();
        if(!item) {
            return;
        }
        const bool profile = nodeType(item) == DepthProfileNode;
        auto *mimeData = new QMimeData;
        if(nodeType(item) == FileNode && fileOf) {
            mimeData->setData(FileMimeType, dragData(fileOf(item)));
        } else if(nodeType(item) == MeasurementNode || profile) {
            mimeData->setData(profile ? DepthProfileMimeType : MeasurementMimeType, dragData(objectOf(item)));
        } else if(nodeType(item) != SampleNode && nodeType(item) != SelectionsNode) {
            delete mimeData;
            return;
        }
        if((nodeType(item) == SampleNode || nodeType(item) == MeasurementNode || nodeType(item) == SelectionsNode) && addCopy) {
            addCopy(item, mimeData);
        }
        auto *drag = new QDrag(this);
        drag->setMimeData(mimeData);
        drag->setPixmap(item->icon(0).pixmap(16));
        // Moved within the project, copied to another
        const bool canMove = nodeType(item) == MeasurementNode || nodeType(item) == FileNode;
        drag->exec(canMove ? Qt::MoveAction | Qt::CopyAction : Qt::CopyAction, canMove ? Qt::MoveAction : Qt::CopyAction);
    }

private:
    QTreeWidgetItem *m_pressed = nullptr; // By a click that can open it
};

// Selections of a measurement that correspond to those of another, with the same element or isotope and type. Each
// selection corresponds to at most one.
QList<int> correspondingCutIds(const QList<int> &ids, const Measurement &source, const Measurement &target) {
    QList<int> result;
    for(const int id : ids) {
        const Cut *cut = source.cut(id);
        if(!cut) {
            continue;
        }
        for(const Cut &candidate : target.cuts) {
            if(candidate.z == cut->z && candidate.a == cut->a && candidate.type == cut->type && !result.contains(candidate.id)) {
                result.append(candidate.id);
                break;
            }
        }
    }
    return result;
}



const QString JsonMimeType = QStringLiteral("application/json");
const QString SettingsFileFilter = QStringLiteral("JSON files (*.json);;Potku requests (*.request);;All files (*)");

QStringList localFiles(const QMimeData *mimeData, const QString &suffix) {
    QStringList files;
    for(const QUrl &url : mimeData->urls()) {
        if(url.isLocalFile() && url.toLocalFile().endsWith(suffix, Qt::CaseInsensitive)) {
            files.append(url.toLocalFile());
        }
    }
    return files;
}

// Lets the user pick which settings sets to import, removes the others from the collection
bool chooseSettings(QWidget *parent, SettingsCollection &collection, const QString &fileName) {
    QDialog dialog(parent);
    dialog.setWindowTitle(QString("Import Settings from %1").arg(QFileInfo(fileName).fileName()));
    auto *list = new QListWidget;
    auto addItems = [list](const QString &kind, const QStringList &names) {
        for(const QString &name : names) {
            auto *item = new QListWidgetItem(QString("%1: %2").arg(kind, displayName(name)));
            item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
            item->setCheckState(Qt::Checked);
            list->addItem(item);
        }
    };
    QStringList experimentalNames, detectorNames, physicsNames;
    for(const auto &settings : collection.experimental) {
        experimentalNames.append(settings.name);
    }
    for(const auto &detector : collection.detectors) {
        detectorNames.append(detector.name);
    }
    for(const auto &physics : collection.physics) {
        physicsNames.append(physics.name);
    }
    addItems("Experimental settings", experimentalNames);
    addItems("Detector settings", detectorNames);
    addItems("Physics settings", physicsNames);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    auto *layout = new QVBoxLayout(&dialog);
    layout->addWidget(new QLabel("Settings to import:"));
    layout->addWidget(list);
    layout->addWidget(buttons);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if(dialog.exec() != QDialog::Accepted) {
        return false;
    }
    SettingsCollection chosen;
    for(int i = 0; i < list->count(); i++) {
        if(list->item(i)->checkState() != Qt::Checked) {
            continue;
        }
        // The list has the experimental, detector and physics settings in this order
        const qsizetype detectorsStart = collection.experimental.size();
        const qsizetype physicsStart = detectorsStart + collection.detectors.size();
        if(i < detectorsStart) {
            chosen.experimental.append(collection.experimental.at(i));
        } else if(i < physicsStart) {
            chosen.detectors.append(collection.detectors.at(i - detectorsStart));
        } else {
            chosen.physics.append(collection.physics.at(i - physicsStart));
        }
    }
    collection = chosen;
    return true;
}
}

ProjectPanel::ProjectPanel(QWidget *parent) : QWidget(parent) {
    auto *tree = new ProjectTree;
    m_tree = tree;
    m_tree->setHeaderHidden(true);
    m_tree->setContextMenuPolicy(Qt::CustomContextMenu);

    // Renamed in place with F2 or from the context menu, see ProjectTree
    m_tree->setEditTriggers(QAbstractItemView::NoEditTriggers);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(m_tree);

    connect(m_tree, &QTreeWidget::currentItemChanged, this, &ProjectPanel::currentItemChanged);
    // Items open with a click or Enter, files other than images outside JaRA with a double click
    tree->clicked = [this](QTreeWidgetItem *item, bool newTab) { openItem(item, newTab); };
    tree->fileOf = [this](QTreeWidgetItem *item) { return &filesOf(item).at(nodeIndex(item)); };
    tree->addCopy = [this](QTreeWidgetItem *item, QMimeData *mimeData) {
        m_tree->setCurrentItem(item);
        if(nodeType(item) == SelectionsNode) {
            mimeData->setData(CutsMimeType, cutsClipboardJson(currentMeasurement()->cuts, currentMeasurement()->referenceCutId));
            mimeData->setData(SourceMeasurementMimeType, dragData(currentMeasurement()));
            return;
        }
        Sample *sample = currentSample();
        mimeData->setData(ProjectJsonMimeType, sampleClipboardJson(*sample, nodeType(item) == MeasurementNode
                                                                                ? currentMeasurement() : nullptr));
        mimeData->setData(SourceProjectMimeType, dragData(m_project));
    };
    connect(m_tree, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem *item) {
        if(nodeType(item) == FileNode && !isImageFile(filesOf(item)[nodeIndex(item)].path)) {
            m_tree->setCurrentItem(item);
            openCurrentFile();
        }
    });
    connect(m_tree, &QTreeWidget::itemChanged, this, &ProjectPanel::itemRenamed);
    connect(m_tree, &QTreeWidget::customContextMenuRequested, this, &ProjectPanel::showContextMenu);
    m_tree->setAcceptDrops(true);
    m_tree->setDragEnabled(true); // Measurements can be dragged to another sample, files between samples and the project
    m_tree->viewport()->installEventFilter(this); // Drops are handled in eventFilter()

    m_copyAction = new QAction("Copy", this);
    m_copyAction->setShortcut(QKeySequence::Copy);
    m_pasteAction = new QAction("Paste", this);
    m_pasteAction->setShortcut(QKeySequence::Paste);
    for(QAction *action : {m_copyAction, m_pasteAction}) {
        action->setShortcutContext(Qt::WidgetShortcut);
        m_tree->addAction(action);
    }
    connect(m_copyAction, &QAction::triggered, this, &ProjectPanel::copy);
    connect(m_pasteAction, &QAction::triggered, this, &ProjectPanel::paste);
}

void ProjectPanel::setProject(Project *project) {
    m_project = project;
    {
        const QSignalBlocker blocker(m_tree);
        m_tree->clear();
        if(project) {
            m_tree->addTopLevelItem(createProjectItem(*project));
            for(size_t i = 0; i < project->settingsCount(); i++) {
                m_tree->addTopLevelItem(createSettingsItem(*project->settings(i)));
            }
            for(size_t i = 0; i < project->detectorCount(); i++) {
                m_tree->addTopLevelItem(createDetectorItem(*project->detector(i)));
            }
            for(size_t i = 0; i < project->physicsCount(); i++) {
                m_tree->addTopLevelItem(createPhysicsItem(*project->physics(i)));
            }
            for(size_t i = 0; i < project->sampleCount(); i++) {
                m_tree->addTopLevelItem(createSampleItem(*project->sample(i)));
            }
            for(size_t i = 0; i < project->reportCount(); i++) {
                m_tree->addTopLevelItem(createReportItem(*project->report(i), static_cast<int>(i)));
            }
            for(int i = 0; i < project->files().size(); i++) {
                m_tree->addTopLevelItem(createFileItem(project->files().at(i), i));
            }
            m_tree->expandAll();
            m_tree->setCurrentItem(m_tree->topLevelItem(0));
        }
    }
    currentItemChanged(m_tree->currentItem());
}

QTreeWidgetItem *ProjectPanel::createSettingsItem(const ExperimentalSettings &settings) {
    auto *item = new QTreeWidgetItem({displayName(settings.name)});
    item->setFlags(item->flags() & ~Qt::ItemIsDragEnabled);
    item->setData(0, TypeRole, SettingsNode);
    item->setIcon(0, style()->standardIcon(QStyle::SP_FileDialogInfoView));
    return renamable(item);
}

QTreeWidgetItem *ProjectPanel::createDetectorItem(const DetectorSettings &detector) {
    auto *item = new QTreeWidgetItem({displayName(detector.name)});
    item->setFlags(item->flags() & ~Qt::ItemIsDragEnabled);
    item->setData(0, TypeRole, DetectorNode);
    item->setIcon(0, style()->standardIcon(QStyle::SP_DriveHDIcon));
    return renamable(item);
}

QTreeWidgetItem *ProjectPanel::createPhysicsItem(const PhysicsSettings &physics) {
    auto *item = new QTreeWidgetItem({displayName(physics.name)});
    item->setFlags(item->flags() & ~Qt::ItemIsDragEnabled);
    item->setData(0, TypeRole, PhysicsNode);
    item->setIcon(0, style()->standardIcon(QStyle::SP_FileDialogDetailedView));
    return renamable(item);
}

QTreeWidgetItem *ProjectPanel::createSampleItem(const Sample &sample) {
    auto *item = new QTreeWidgetItem({displayName(sample.name)}); // Can be dragged to another project
    item->setData(0, TypeRole, SampleNode);
    item->setData(0, ObjectRole, QVariant::fromValue(reinterpret_cast<quintptr>(&sample)));
    item->setIcon(0, style()->standardIcon(QStyle::SP_DirIcon));
    for(size_t i = 0; i < sample.measurements.size(); i++) {
        item->addChild(createMeasurementItem(*sample.measurements.at(i), static_cast<int>(i)));
    }
    for(int i = 0; i < sample.files.size(); i++) {
        item->addChild(createFileItem(sample.files.at(i), i));
    }
    return renamable(item);
}

int ProjectPanel::sampleIndexOf(QTreeWidgetItem *item) const {
    if(!m_project || !item) {
        return -1;
    }
    QTreeWidgetItem *top = topLevelOf(item);
    if(nodeType(top) != SampleNode) {
        return -1;
    }
    return m_tree->indexOfTopLevelItem(top) - firstSampleRow();
}

int ProjectPanel::firstSampleRow() const {
    return FirstSettingsRow + static_cast<int>(m_project->settingsCount() + m_project->detectorCount() + m_project->physicsCount());
}

void ProjectPanel::updateProjectName() {
    if(m_project) {
        const QSignalBlocker blocker(m_tree);
        m_tree->topLevelItem(0)->setText(0, m_project->displayName());
    }
}

int ProjectPanel::firstReportRow() const {
    return firstSampleRow() + static_cast<int>(m_project->sampleCount());
}

int ProjectPanel::firstFileRow() const {
    return firstReportRow() + static_cast<int>(m_project->reportCount());
}

Report *ProjectPanel::currentReport() const {
    QTreeWidgetItem *item = m_tree->currentItem();
    if(!m_project || !item || nodeType(item) != ReportNode) {
        return nullptr;
    }
    return m_project->report(static_cast<size_t>(nodeIndex(item)));
}

Sample *ProjectPanel::sampleOf(QTreeWidgetItem *item) const {
    const int index = sampleIndexOf(item);
    return index >= 0 ? m_project->sample(index) : nullptr;
}

ExperimentalSettings *ProjectPanel::settingsOf(QTreeWidgetItem *item) const {
    if(!m_project || !item || nodeType(item) != SettingsNode) {
        return nullptr;
    }
    return m_project->settings(m_tree->indexOfTopLevelItem(item) - FirstSettingsRow);
}

DetectorSettings *ProjectPanel::detectorOf(QTreeWidgetItem *item) const {
    if(!m_project || !item || nodeType(item) != DetectorNode) {
        return nullptr;
    }
    return m_project->detector(m_tree->indexOfTopLevelItem(item) - FirstSettingsRow - m_project->settingsCount());
}

DetectorSettings *ProjectPanel::currentDetector() const {
    return detectorOf(m_tree->currentItem());
}

PhysicsSettings *ProjectPanel::physicsOf(QTreeWidgetItem *item) const {
    if(!m_project || !item || nodeType(item) != PhysicsNode) {
        return nullptr;
    }
    return m_project->physics(m_tree->indexOfTopLevelItem(item) - FirstSettingsRow - m_project->settingsCount()
                              - m_project->detectorCount());
}

PhysicsSettings *ProjectPanel::currentPhysics() const {
    return physicsOf(m_tree->currentItem());
}

Sample *ProjectPanel::currentSample() const {
    return sampleOf(m_tree->currentItem());
}

ExperimentalSettings *ProjectPanel::currentSettings() const {
    return settingsOf(m_tree->currentItem());
}

AttachedFile &ProjectPanel::currentFile() const {
    return filesOf(m_tree->currentItem())[nodeIndex(m_tree->currentItem())];
}

QList<AttachedFile> &ProjectPanel::filesOf(QTreeWidgetItem *fileItem) const {
    return fileItem->parent() ? sampleOf(fileItem)->files : m_project->files();
}

Measurement *ProjectPanel::currentMeasurement() const {
    QTreeWidgetItem *item = m_tree->currentItem();
    if(isAnalysisNode(item)) {
        item = item->parent();
    }
    return currentSample()->measurements.at(nodeIndex(item)).get();
}

SplitAnalysis *ProjectPanel::currentSplit() const {
    QTreeWidgetItem *item = m_tree->currentItem();
    if(!m_project || !item || nodeType(item) != SplitNode) {
        return nullptr;
    }
    return currentMeasurement()->splitAnalyses.at(nodeIndex(item)).get();
}

DepthProfile *ProjectPanel::currentDepthProfile() const {
    QTreeWidgetItem *item = m_tree->currentItem();
    if(!m_project || !item || nodeType(item) != DepthProfileNode) {
        return nullptr;
    }
    return currentMeasurement()->depthProfiles.at(nodeIndex(item)).get();
}

EnergySpectrum *ProjectPanel::currentSpectrum() const {
    QTreeWidgetItem *item = m_tree->currentItem();
    if(!m_project || !item || nodeType(item) != SpectrumNode) {
        return nullptr;
    }
    return currentMeasurement()->spectra.at(nodeIndex(item)).get();
}

QTreeWidgetItem *ProjectPanel::measurementItem(const Measurement *measurement) const {
    if(!m_project) {
        return nullptr;
    }
    for(size_t i = 0; i < m_project->sampleCount(); i++) {
        const auto &measurements = m_project->sample(i)->measurements;
        for(size_t j = 0; j < measurements.size(); j++) {
            if(measurements[j].get() == measurement) {
                return m_tree->topLevelItem(firstSampleRow() + static_cast<int>(i))->child(static_cast<int>(j));
            }
        }
    }
    return nullptr;
}

void ProjectPanel::currentItemChanged(QTreeWidgetItem *item) {
    emit currentSampleChanged(sampleOf(item));
    emit currentSettingsChanged(settingsOf(item));
    emit currentDetectorChanged(detectorOf(item));
    emit currentPhysicsChanged(physicsOf(item));
}

void ProjectPanel::measurementRenamedElsewhere(Measurement *measurement) {
    if(QTreeWidgetItem *item = measurementItem(measurement)) {
        const QSignalBlocker blocker(m_tree);
        item->setText(0, displayName(measurement->name));
    }
}

void ProjectPanel::sampleRenamedElsewhere(Sample *sample) {
    for(int row = firstSampleRow(); row < firstReportRow(); row++) {
        if(QTreeWidgetItem *item = m_tree->topLevelItem(row); objectOf(item) == sample) {
            const QSignalBlocker blocker(m_tree);
            item->setText(0, displayName(sample->name));
        }
    }
}

void ProjectPanel::renameFinished() {
    sortSamples(); // By name, the selection is kept
}

void ProjectPanel::selectMeasurement(const Measurement *measurement) {
    if(QTreeWidgetItem *item = measurementItem(measurement)) {
        m_tree->setCurrentItem(item);
    }
}

void ProjectPanel::settingsEdited() {
    if(!m_project) {
        return;
    }
    for(int i = 0; i < m_tree->topLevelItemCount(); i++) {
        QTreeWidgetItem *item = m_tree->topLevelItem(i);
        if(const ExperimentalSettings *settings = settingsOf(item)) {
            item->setText(0, displayName(settings->name));
        } else if(const DetectorSettings *detector = detectorOf(item)) {
            item->setText(0, displayName(detector->name));
        } else if(const PhysicsSettings *physics = physicsOf(item)) {
            item->setText(0, displayName(physics->name));
        }
    }
}

void ProjectPanel::openItem(QTreeWidgetItem *item, bool newTab) {
    if(nodeType(item) == FileNode && !isImageFile(filesOf(item)[nodeIndex(item)].path)) {
        return; // Opened outside JaRA with a double click
    }
    m_tree->setCurrentItem(item); // The actions below work on the current item
    emit aboutToOpen(newTab);
    switch(nodeType(item)) {
        case SampleNode:
            emit sampleOpenRequested(currentSample());
            break;
        case MeasurementNode:
            emit measurementInfoOpenRequested(currentMeasurement());
            break;
        case HistogramNode:
            emit measurementOpenRequested(currentMeasurement());
            break;
        case SelectionsNode:
            emit selectionsOpenRequested(currentMeasurement());
            break;
        case SettingsNode:
            emit settingsOpenRequested(currentSettings());
            break;
        case DetectorNode:
            emit detectorOpenRequested(currentDetector());
            break;
        case PhysicsNode:
            emit physicsOpenRequested(currentPhysics());
            break;
        case SpectrumNode:
            emit spectrumOpenRequested(currentMeasurement(), currentSpectrum());
            break;
        case DepthProfileNode:
            emit depthProfileOpenRequested(currentMeasurement(), currentDepthProfile());
            break;
        case SplitNode:
            emit splitOpenRequested(currentMeasurement(), currentSplit());
            break;
        case ReportNode:
            emit reportOpenRequested(currentReport());
            break;
        case ProjectNode:
            emit projectInfoOpenRequested();
            break;
        case FileNode:
            emit imageOpenRequested(currentSample(), currentFile().path);
            break;
        default:
            break;
    }
}

void ProjectPanel::showContextMenu(const QPoint &pos) {
    if(!m_project) {
        return;
    }
    QMenu menu;
    QTreeWidgetItem *item = m_tree->itemAt(pos);
    if(item) {
        m_tree->setCurrentItem(item);
        if(nodeType(item) != FileNode) {
            menu.addAction("Open in New Tab", this, [this, item]() { openItem(item, true); });
        }
        if(item->flags() & Qt::ItemIsEditable) {
            menu.addAction("Rename", this, [this, item]() { m_tree->editItem(item); });
        }
        menu.addSeparator();
        if(nodeType(item) == SettingsNode || nodeType(item) == DetectorNode || nodeType(item) == PhysicsNode) {
            menu.addAction("Edit", this, [this, item]() { openItem(item, false); });
            menu.addAction("Duplicate", this, &ProjectPanel::duplicateCurrentSettings);
            menu.addSeparator();
            menu.addAction(m_copyAction);
            menu.addAction("Export...", this, &ProjectPanel::exportSettings);
            menu.addSeparator();
            if(nodeType(item) == SettingsNode) {
                menu.addAction("Remove Experimental Settings", this, &ProjectPanel::removeSettings);
            } else if(nodeType(item) == DetectorNode) {
                menu.addAction("Remove Detector Settings", this, &ProjectPanel::removeDetector);
            } else {
                menu.addAction("Remove Physics Settings", this, &ProjectPanel::removePhysics);
            }
        } else if(nodeType(item) == ProjectNode) {
            menu.addAction("Open Project Information", this, &ProjectPanel::projectInfoOpenRequested);
        } else if(nodeType(item) == FileNode && !item->parent()) {
            addFileActions(menu); // A file of the project
        } else if(nodeType(item) == ReportNode) {
            menu.addAction("Open Report", this, [this]() { emit reportOpenRequested(currentReport()); });
            menu.addAction("Remove Report", this, &ProjectPanel::removeCurrentReport);
        } else {
            if(nodeType(item) == SampleNode) {
                menu.addAction("Open Sample", this, [this]() { emit sampleOpenRequested(currentSample()); });
                menu.addAction(m_copyAction);
                menu.addSeparator();
            } else if(nodeType(item) == MeasurementNode) {
                menu.addAction("Open Measurement", this, [this]() { emit measurementInfoOpenRequested(currentMeasurement()); });
                menu.addAction("Open ToF-E Histogram", this, [this]() { emit measurementOpenRequested(currentMeasurement()); });
                menu.addAction("Reload Data", this, [this]() { emit dataReloadRequested(currentMeasurement()); })
                        ->setToolTip("Read the data file again, e.g. after it was changed outside JaRA");
                menu.addAction("Add Energy Spectrum", this, &ProjectPanel::addSpectrum);
                menu.addAction("Add Depth Profile", this, &ProjectPanel::addDepthProfile);
                menu.addAction("Add Split Analysis", this, &ProjectPanel::addSplit);
                menu.addAction("Remove Measurement", this, &ProjectPanel::removeCurrentMeasurement);
                menu.addSeparator();
                menu.addAction(m_copyAction);
                if(!cutsInClipboard().isEmpty()) {
                    menu.addAction("Paste Selections", this, &ProjectPanel::paste);
                }
                menu.addSeparator();
            } else if(nodeType(item) == HistogramNode) {
                menu.addAction("Open ToF-E Histogram", this, [this]() { emit measurementOpenRequested(currentMeasurement()); });
                menu.addSeparator();
            } else if(nodeType(item) == SelectionsNode) {
                menu.addAction("Open Selections", this, [this]() { emit selectionsOpenRequested(currentMeasurement()); });
                menu.addAction("Copy Selections", this, &ProjectPanel::copy)->setEnabled(!currentMeasurement()->cuts.isEmpty());
                menu.addAction("Paste Selections", this, &ProjectPanel::paste)->setEnabled(!cutsInClipboard().isEmpty());
                menu.addSeparator();
            } else if(nodeType(item) == SpectrumNode) {
                menu.addAction("Open Energy Spectrum", this, [this]() {
                    emit spectrumOpenRequested(currentMeasurement(), currentSpectrum());
                });
                menu.addAction("Duplicate", this, &ProjectPanel::duplicateCurrentAnalysis);
                menu.addAction("Remove Energy Spectrum", this, &ProjectPanel::removeCurrentSpectrum);
                menu.addSeparator();
            } else if(nodeType(item) == DepthProfileNode) {
                menu.addAction("Open Depth Profile", this, [this]() {
                    emit depthProfileOpenRequested(currentMeasurement(), currentDepthProfile());
                });
                menu.addAction("Duplicate", this, &ProjectPanel::duplicateCurrentAnalysis);
                menu.addAction("Remove Depth Profile", this, &ProjectPanel::removeCurrentDepthProfile);
                menu.addSeparator();
            } else if(nodeType(item) == SplitNode) {
                menu.addAction("Open Split Analysis", this, [this]() {
                    emit splitOpenRequested(currentMeasurement(), currentSplit());
                });
                menu.addAction("Duplicate", this, &ProjectPanel::duplicateCurrentAnalysis);
                menu.addAction("Remove Split Analysis", this, &ProjectPanel::removeCurrentSplit);
                menu.addSeparator();
            } else if(nodeType(item) == FileNode) {
                addFileActions(menu);
            }
            menu.addAction("Add Measurements...", this, &ProjectPanel::addMeasurements);
            menu.addAction("Add Files...", this, &ProjectPanel::addFiles);
            menu.addAction("Remove Sample", this, &ProjectPanel::removeSample);
        }
        menu.addSeparator();
    }
    menu.addAction("Add Sample", this, &ProjectPanel::addSample);
    menu.addAction("Add Experimental Settings", this, &ProjectPanel::addSettings);
    menu.addAction("Add Detector Settings", this, &ProjectPanel::addDetector);
    menu.addAction("Add Physics Settings", this, &ProjectPanel::addPhysics);
    menu.addAction("Add Report", this, &ProjectPanel::addReport);
    menu.addAction("Add Files to Project...", this, &ProjectPanel::addProjectFiles);
    menu.addSeparator();
    m_pasteAction->setEnabled(!settingsInClipboard().isEmpty() || projectInClipboard());
    menu.addAction(m_pasteAction);
    menu.addAction("Import...", this, &ProjectPanel::importSettings);
    menu.exec(m_tree->viewport()->mapToGlobal(pos));
    m_pasteAction->setEnabled(true); // The shortcut checks the clipboard itself
}

void ProjectPanel::addSettings() {
    if(!m_project) {
        return;
    }
    SettingsCollection collection;
    collection.experimental.append(Defaults::experimentalSettings());
    addSettingsCollection(collection);
    emit settingsOpenRequested(currentSettings());
}

void ProjectPanel::removeSettings() {
    const ExperimentalSettings *settings = currentSettings();
    if(!settings) {
        return;
    }
    const qsizetype users = m_project->measurementsUsing(settings).size();
    QString question = QString("Remove experimental settings \"%1\"?").arg(displayName(settings->name));
    if(users > 0) {
        question += QString(" %1 measurement(s) use them and will have no experimental settings.").arg(users);
    }
    if(QMessageBox::question(this, "Remove Experimental Settings", question) != QMessageBox::Yes) {
        return;
    }
    emit settingsAboutToBeRemoved(currentSettings());
    {
        const QSignalBlocker blocker(m_tree);
        QTreeWidgetItem *item = m_tree->currentItem();
        m_project->removeSettings(m_tree->indexOfTopLevelItem(item) - FirstSettingsRow);
        delete item;
    }
    currentItemChanged(m_tree->currentItem());
    emit modified();
}

void ProjectPanel::addDetector() {
    if(!m_project) {
        return;
    }
    SettingsCollection collection;
    collection.detectors.append(Defaults::detectorSettings());
    addSettingsCollection(collection);
    emit detectorOpenRequested(currentDetector());
}

void ProjectPanel::addPhysics() {
    if(!m_project) {
        return;
    }
    SettingsCollection collection;
    collection.physics.append(Defaults::physicsSettings());
    addSettingsCollection(collection);
    emit physicsOpenRequested(currentPhysics());
}

void ProjectPanel::addSettingsCollection(const SettingsCollection &collection) {
    // Names are made unique, the last added set becomes current
    QTreeWidgetItem *last = nullptr;
    for(ExperimentalSettings settings : collection.experimental) {
        settings.name = m_project->uniqueSettingsName(settings.name);
        last = createSettingsItem(*m_project->addSettings(settings));
        m_tree->insertTopLevelItem(FirstSettingsRow + static_cast<int>(m_project->settingsCount()) - 1, last); // After the other settings
    }
    for(DetectorSettings detector : collection.detectors) {
        detector.name = m_project->uniqueDetectorName(detector.name);
        last = createDetectorItem(*m_project->addDetector(detector));
        // After the other detectors, before the physics settings
        m_tree->insertTopLevelItem(FirstSettingsRow + static_cast<int>(m_project->settingsCount() + m_project->detectorCount()) - 1, last);
    }
    for(PhysicsSettings physics : collection.physics) {
        physics.name = m_project->uniquePhysicsName(physics.name);
        last = createPhysicsItem(*m_project->addPhysics(physics));
        m_tree->insertTopLevelItem(firstSampleRow() - 1, last); // After the other physics settings
    }
    if(last) {
        m_tree->setCurrentItem(last);
        emit modified();
    }
}

SettingsCollection ProjectPanel::currentSettingsCollection() const {
    SettingsCollection collection;
    if(const ExperimentalSettings *settings = currentSettings()) {
        collection.experimental.append(*settings);
    }
    if(const DetectorSettings *detector = currentDetector()) {
        collection.detectors.append(*detector);
    }
    if(const PhysicsSettings *physics = currentPhysics()) {
        collection.physics.append(*physics);
    }
    return collection;
}

void ProjectPanel::duplicateCurrentSettings() {
    // Copies of the settings, added as pasted ones are: the name is made unique
    addSettingsCollection(currentSettingsCollection());
}

void ProjectPanel::copy() {
    QTreeWidgetItem *item = m_tree->currentItem();
    if(!m_project || !item) {
        return;
    }
    QByteArray json;
    if(const SettingsCollection collection = currentSettingsCollection(); !collection.isEmpty()) {
        json = settingsCollectionToJson(collection);
    } else if(nodeType(item) == SampleNode) {
        json = sampleClipboardJson(*currentSample());
    } else if(nodeType(item) == MeasurementNode) {
        json = sampleClipboardJson(*currentSample(), currentMeasurement());
    } else if(nodeType(item) == SelectionsNode) {
        copyCutsToClipboard(currentMeasurement()->cuts, currentMeasurement()->referenceCutId);
        return;
    } else {
        return;
    }
    auto *mimeData = new QMimeData;
    mimeData->setData(JsonMimeType, json);
    mimeData->setText(QString::fromUtf8(json));
    QGuiApplication::clipboard()->setMimeData(mimeData);
}

SettingsCollection ProjectPanel::settingsInClipboard() {
    const QMimeData *mimeData = QGuiApplication::clipboard()->mimeData();
    SettingsCollection collection;
    QString errorMessage;
    if(mimeData) {
        const QByteArray data = mimeData->hasFormat(JsonMimeType) ? mimeData->data(JsonMimeType) : mimeData->text().toUtf8();
        settingsCollectionFromJson(data, collection, errorMessage);
    }
    return collection;
}

std::unique_ptr<Project> ProjectPanel::projectInClipboard(bool *copiedMeasurements) const {
    const QMimeData *mimeData = QGuiApplication::clipboard()->mimeData();
    if(!mimeData) {
        return nullptr;
    }
    return copiedProject(mimeData->hasFormat(JsonMimeType) ? mimeData->data(JsonMimeType) : mimeData->text().toUtf8(),
                         copiedMeasurements);
}

std::unique_ptr<Project> ProjectPanel::copiedProject(const QByteArray &data, bool *copiedMeasurements) const {
    if(QJsonDocument::fromJson(data).object()["format"].toString() != "jara-project") {
        return nullptr;
    }
    // Copied paths are absolute, others are taken to be relative to this project
    QString errorMessage;
    std::unique_ptr<Project> project = Project::fromJson(data, QDir(projectDirectory()), errorMessage);
    if(!project || project->sampleCount() == 0) {
        return nullptr;
    }
    if(copiedMeasurements) {
        *copiedMeasurements = isCopiedMeasurements(data);
    }
    return project;
}

void ProjectPanel::paste() {
    if(!m_project) {
        return;
    }
    // Selections go to the current measurement, or the one of the current item under it
    if(const CopiedCuts cuts = cutsInClipboard(); !cuts.isEmpty()) {
        if(Measurement *measurement = measurementOf(m_tree->currentItem())) {
            pasteCuts(measurement, cuts);
        }
        return;
    }
    bool copiedMeasurements = false;
    if(std::unique_ptr<Project> source = projectInClipboard(&copiedMeasurements)) {
        // Everything in the clipboard was chosen when it was copied
        importItems(*source, [](const void *) { return true; },
                    copiedMeasurements ? sampleIndexOf(m_tree->currentItem()) : -1, true);
        return;
    }
    addSettingsCollection(settingsInClipboard());
}

void ProjectPanel::exportSettings() {
    const SettingsCollection collection = currentSettingsCollection();
    if(collection.isEmpty()) {
        return;
    }
    const QString name = !collection.experimental.isEmpty() ? collection.experimental.first().name
                         : !collection.detectors.isEmpty()  ? collection.detectors.first().name
                                                            : collection.physics.first().name;
    const QString fileName = QFileDialog::getSaveFileName(this, "Export Settings", inProjectDirectory(name + ".json"),
                                                          SettingsFileFilter);
    if(fileName.isEmpty()) {
        return;
    }
    QSaveFile file(fileName);
    if(!file.open(QIODevice::WriteOnly) || file.write(settingsCollectionToJson(collection)) < 0 || !file.commit()) {
        QMessageBox::critical(this, "Export Settings", QString("Could not write %1:\n%2").arg(fileName, file.errorString()));
    }
}

void ProjectPanel::importSettings() {
    if(!m_project) {
        return;
    }
    const QString fileName = QFileDialog::getOpenFileName(this, "Import", projectDirectory(), SettingsFileFilter);
    if(!fileName.isEmpty()) {
        importFile(fileName);
    }
}

void ProjectPanel::importFile(const QString &fileName, int targetSample) {
    if(isPotkuRequest(fileName)) {
        QStringList warnings;
        QString errorMessage;
        QApplication::setOverrideCursor(Qt::WaitCursor);
        std::unique_ptr<Project> source = importPotkuRequest(fileName, warnings, errorMessage);
        QApplication::restoreOverrideCursor();
        if(!source) {
            QMessageBox::warning(this, "Import", QString("Could not import %1:\n%2").arg(fileName, errorMessage));
            return;
        }
        showPotkuImportWarnings(this, fileName, warnings);
        importProject(*source, fileName, targetSample);
        return;
    }
    QFile file(fileName);
    QByteArray data;
    if(file.open(QIODevice::ReadOnly)) {
        data = file.readAll();
    }
    // Projects are loaded in full, so that their paths are resolved relative to the project file
    if(QJsonDocument::fromJson(data).object()["format"].toString() == "jara-project") {
        QString errorMessage;
        std::unique_ptr<Project> source = Project::load(fileName, errorMessage);
        if(!source) {
            QMessageBox::warning(this, "Import", QString("Could not import %1:\n%2").arg(fileName, errorMessage));
            return;
        }
        importProject(*source, fileName, targetSample);
        return;
    }
    SettingsCollection collection;
    QString errorMessage = file.error() != QFile::NoError ? file.errorString() : QString();
    if(errorMessage.isEmpty()) {
        settingsCollectionFromJson(data, collection, errorMessage);
    }
    if(!errorMessage.isEmpty() || collection.isEmpty()) {
        QMessageBox::warning(this, "Import",
                             errorMessage.isEmpty() ? QString("%1 has no experimental, detector or physics settings.").arg(fileName)
                                                    : QString("Could not import %1:\n%2").arg(fileName, errorMessage));
        return;
    }
    // Choose which settings to import from a file with several sets
    if(collection.size() > 1 && !chooseSettings(this, collection, fileName)) {
        return;
    }
    addSettingsCollection(collection);
}

void ProjectPanel::importProject(Project &source, const QString &fileName, int targetSample) {
    ProjectImportDialog dialog(source, fileName, targetSample >= 0 ? m_project->sample(targetSample) : nullptr, this);
    if(dialog.exec() != QDialog::Accepted) {
        return;
    }
    importItems(source, [&dialog](const void *object) { return dialog.isSelectedObject(object); }, targetSample, false);
}

void ProjectPanel::importItems(Project &source, const std::function<bool(const void *)> &isSelected, int targetSample,
                               bool reuseIdenticalSettings) {
    // Imported measurements keep their settings when the settings are imported too. Settings are the same when they
    // are stored the same.
    QHash<const ExperimentalSettings *, ExperimentalSettings *> settingsCopies;
    QHash<const DetectorSettings *, DetectorSettings *> detectorCopies;
    QHash<const PhysicsSettings *, PhysicsSettings *> physicsCopies;
    SettingsCollection collection;
    QList<const ExperimentalSettings *> addedSettings;
    QList<const DetectorSettings *> addedDetectors;
    QList<const PhysicsSettings *> addedPhysics;
    for(size_t i = 0; i < source.settingsCount(); i++) {
        const ExperimentalSettings *settings = source.settings(i);
        if(!isSelected(settings)) {
            continue;
        }
        for(size_t j = 0; reuseIdenticalSettings && j < m_project->settingsCount() && !settingsCopies.contains(settings); j++) {
            if(settingsToJson(*m_project->settings(j)) == settingsToJson(*settings)) {
                settingsCopies.insert(settings, m_project->settings(j));
            }
        }
        if(!settingsCopies.contains(settings)) {
            collection.experimental.append(*settings);
            addedSettings.append(settings);
        }
    }
    for(size_t i = 0; i < source.detectorCount(); i++) {
        const DetectorSettings *detector = source.detector(i);
        if(!isSelected(detector)) {
            continue;
        }
        for(size_t j = 0; reuseIdenticalSettings && j < m_project->detectorCount() && !detectorCopies.contains(detector); j++) {
            if(detectorToJson(*m_project->detector(j)) == detectorToJson(*detector)) {
                detectorCopies.insert(detector, m_project->detector(j));
            }
        }
        if(!detectorCopies.contains(detector)) {
            collection.detectors.append(*detector);
            addedDetectors.append(detector);
        }
    }
    for(size_t i = 0; i < source.physicsCount(); i++) {
        const PhysicsSettings *physics = source.physics(i);
        if(!isSelected(physics)) {
            continue;
        }
        for(size_t j = 0; reuseIdenticalSettings && j < m_project->physicsCount() && !physicsCopies.contains(physics); j++) {
            if(physicsToJson(*m_project->physics(j)) == physicsToJson(*physics)) {
                physicsCopies.insert(physics, m_project->physics(j));
            }
        }
        if(!physicsCopies.contains(physics)) {
            collection.physics.append(*physics);
            addedPhysics.append(physics);
        }
    }
    const size_t settingsBefore = m_project->settingsCount();
    const size_t detectorsBefore = m_project->detectorCount();
    const size_t physicsBefore = m_project->physicsCount();
    addSettingsCollection(collection);
    for(qsizetype i = 0; i < addedSettings.size(); i++) {
        settingsCopies.insert(addedSettings[i], m_project->settings(settingsBefore + static_cast<size_t>(i)));
    }
    for(qsizetype i = 0; i < addedDetectors.size(); i++) {
        detectorCopies.insert(addedDetectors[i], m_project->detector(detectorsBefore + static_cast<size_t>(i)));
    }
    for(qsizetype i = 0; i < addedPhysics.size(); i++) {
        physicsCopies.insert(addedPhysics[i], m_project->physics(physicsBefore + static_cast<size_t>(i)));
    }
    auto importMeasurement = [&](const Measurement &measurement) {
        auto copy = copyMeasurement(measurement);
        copy->settings = settingsCopies.value(measurement.settings);
        copy->detector = detectorCopies.value(measurement.detector);
        copy->physics = physicsCopies.value(measurement.physics);
        // As with new measurements, settings are assigned when there is no choice to make
        if(!copy->settings && m_project->settingsCount() == 1) {
            copy->settings = m_project->settings(0);
        }
        if(!copy->detector && m_project->detectorCount() == 1) {
            copy->detector = m_project->detector(0);
        }
        if(!copy->physics && m_project->physicsCount() == 1) {
            copy->physics = m_project->physics(0);
        }
        return copy;
    };

    const void *select = nullptr;
    for(size_t i = 0; i < source.sampleCount(); i++) {
        const Sample *sample = source.sample(i);
        if(!isSelected(sample)) {
            continue;
        }
        Sample *target = nullptr;
        if(targetSample >= 0) {
            target = m_project->sample(targetSample);
        } else {
            auto copy = std::make_unique<Sample>();
            copy->name = m_project->uniqueSampleName(sample->name);
            copy->description = sample->description;
            copy->metadata = sample->metadata;
            copy->files = sample->files;
            target = m_project->addSample(std::move(copy));
            select = target;
        }
        for(const auto &measurement : sample->measurements) {
            if(isSelected(measurement.get())) {
                QStringList names;
                for(const auto &existing : target->measurements) {
                    names.append(existing->name);
                }
                target->measurements.push_back(importMeasurement(*measurement));
                target->measurements.back()->name = uniqueName(measurement->name, names);
                if(targetSample >= 0) {
                    select = target->measurements.back().get();
                }
            }
        }
    }
    if(select) {
        rebuildSampleItems(select);
        emit modified();
    }
}

bool ProjectPanel::eventFilter(QObject *watched, QEvent *event) {
    // JSON files dropped on the tree are imported, ASC files dropped on a sample or its children become its measurements
    if(watched == m_tree->viewport()
       && (event->type() == QEvent::DragEnter || event->type() == QEvent::DragMove || event->type() == QEvent::Drop)) {
        auto *dropEvent = static_cast<QDropEvent *>(event);
        const int sampleIndex = sampleIndexOf(m_tree->itemAt(dropEvent->position().toPoint()));
        if(dropEvent->mimeData()->hasFormat(CutsMimeType)) {
            handleCutsDrag(dropEvent, m_tree->itemAt(dropEvent->position().toPoint()));
            return true;
        }
        if(dropEvent->mimeData()->hasFormat(ProjectJsonMimeType)
           && draggedObject(dropEvent->mimeData(), SourceProjectMimeType) != m_project) {
            handleCopyDrag(dropEvent, sampleIndex);
            return true;
        }
        if(dropEvent->mimeData()->hasFormat(ProjectJsonMimeType) && !dropEvent->mimeData()->hasFormat(MeasurementMimeType)) {
            dropEvent->ignore(); // A sample of this project, which is already here
            return true;
        }
        if(dropEvent->mimeData()->hasFormat(MeasurementMimeType)) {
            handleMeasurementDrag(dropEvent, sampleIndex);
            return true;
        }
        if(dropEvent->mimeData()->hasFormat(DepthProfileMimeType)) {
            handleDepthProfileDrag(dropEvent, m_tree->itemAt(dropEvent->position().toPoint()));
            return true;
        }
        if(dropEvent->mimeData()->hasFormat(FileMimeType)) {
            handleFileDrag(dropEvent, m_tree->itemAt(dropEvent->position().toPoint()));
            return true;
        }
        const QStringList jsonFiles = m_project ? localFiles(dropEvent->mimeData(), ".json") : QStringList();
        const QStringList allAscFiles = m_project ? localFiles(dropEvent->mimeData(), ".asc") : QStringList();
        const QStringList ascFiles = sampleIndex >= 0 ? allAscFiles : QStringList();
        // A drag that is refused when it enters gets no further events, so it is accepted whenever it has files
        // to drop somewhere. Where they can be dropped is decided as the drag moves.
        const bool accept = event->type() == QEvent::DragEnter ? !jsonFiles.isEmpty() || !allAscFiles.isEmpty()
                                                               : !jsonFiles.isEmpty() || !ascFiles.isEmpty();
        if(!accept) {
            dropEvent->ignore();
            return true;
        }
        dropEvent->acceptProposedAction();
        if(event->type() == QEvent::Drop) {
            // Importing may show dialogs, which should not be run while the drop is being handled
            QTimer::singleShot(0, this, [this, jsonFiles, ascFiles, sampleIndex]() {
                // Measurements from a project dropped on a sample are added to it, otherwise samples are added
                for(const QString &file : jsonFiles) {
                    importFile(file, sampleIndex);
                }
                if(!ascFiles.isEmpty()) {
                    addMeasurementFiles(sampleIndex, ascFiles);
                }
            });
        }
        return true;
    }
    return QWidget::eventFilter(watched, event);
}

Measurement *ProjectPanel::measurementOf(QTreeWidgetItem *item) const {
    if(item && isAnalysisNode(item)) {
        item = item->parent();
    }
    return m_project && item && nodeType(item) == MeasurementNode ? objectOf<Measurement>(item) : nullptr;
}

void ProjectPanel::handleCutsDrag(QDropEvent *event, QTreeWidgetItem *target) {
    // Selections of a measurement in this or another project, dropped on another measurement or the items under it
    Measurement *measurement = measurementOf(target);
    const void *source = draggedObject(event->mimeData(), SourceMeasurementMimeType);
    // The drag is accepted when it enters, where it can be dropped is decided as it moves
    if(!m_project || (event->type() != QEvent::DragEnter && (!measurement || measurement == source))) {
        event->ignore();
        return;
    }
    event->setDropAction(Qt::CopyAction);
    event->accept();
    if(event->type() == QEvent::Drop) {
        const CopiedCuts cuts = cutsFromClipboardJson(event->mimeData()->data(CutsMimeType));
        // Asked after the drag has finished, so that the source is not kept waiting
        QTimer::singleShot(0, this, [this, measurement, cuts]() {
            // The measurement may have been removed meanwhile
            bool exists = false;
            m_project->forEachMeasurement([&exists, measurement](const Measurement *m) { exists = exists || m == measurement; });
            if(exists) {
                pasteCuts(measurement, cuts);
            }
        });
    }
}

void ProjectPanel::pasteCuts(Measurement *measurement, const CopiedCuts &copied) {
    if(copied.isEmpty()) {
        return;
    }
    if(addCopiedCuts(this, *measurement, copied).isEmpty()) {
        return; // Canceled
    }
    if(QTreeWidgetItem *item = measurementItem(measurement)) {
        m_tree->setCurrentItem(item->child(1)); // The selections
    }
    emit modified(); // Open views show the new selections
    emit aboutToOpen(false);
    emit selectionsOpenRequested(measurement);
}

void ProjectPanel::handleCopyDrag(QDropEvent *event, int targetSample) {
    // A sample or measurement of another project, imported as when pasted. A measurement goes to the sample it is
    // dropped on, or to a new sample, a sample becomes a new sample.
    if(!m_project) {
        event->ignore();
        return;
    }
    event->setDropAction(Qt::CopyAction);
    event->accept();
    if(event->type() == QEvent::Drop) {
        const QByteArray data = event->mimeData()->data(ProjectJsonMimeType);
        // Imported after the drag has finished, so that the source is not kept waiting
        QTimer::singleShot(0, this, [this, data, targetSample]() {
            bool copiedMeasurements = false;
            if(std::unique_ptr<Project> source = copiedProject(data, &copiedMeasurements)) {
                importItems(*source, [](const void *) { return true; }, copiedMeasurements ? targetSample : -1, true);
            }
        });
    }
}

void ProjectPanel::handleMeasurementDrag(QDropEvent *event, int targetSample) {
    // Only measurements of this project, dropped on another sample or the items under it
    const void *dragged = draggedObject(event->mimeData(), MeasurementMimeType);
    QTreeWidgetItem *item = nullptr;
    for(QTreeWidgetItemIterator it(m_tree); *it && dragged && !item; ++it) {
        if(nodeType(*it) == MeasurementNode && objectOf(*it) == dragged) {
            item = *it;
        }
    }
    // The drag is accepted when it enters, where it can be dropped is decided as it moves
    const bool valid = item && (event->type() == QEvent::DragEnter || (targetSample >= 0 && targetSample != sampleIndexOf(item)));
    if(!valid) {
        event->ignore();
        return;
    }
    event->setDropAction(Qt::MoveAction);
    event->accept();
    if(event->type() == QEvent::Drop) {
        auto *measurement = const_cast<Measurement *>(static_cast<const Measurement *>(dragged));
        // The tree is rebuilt after the drag has finished
        QTimer::singleShot(0, this, [this, measurement, targetSample]() {
            moveMeasurement(measurement, targetSample);
        });
    }
}

void ProjectPanel::handleDepthProfileDrag(QDropEvent *event, QTreeWidgetItem *target) {
    // Only depth profiles of this project, dropped on another measurement or the items under it
    const void *dragged = draggedObject(event->mimeData(), DepthProfileMimeType);
    QTreeWidgetItem *item = nullptr;
    for(QTreeWidgetItemIterator it(m_tree); *it && dragged && !item; ++it) {
        if(nodeType(*it) == DepthProfileNode && objectOf(*it) == dragged) {
            item = *it;
        }
    }
    if(target && isAnalysisNode(target)) {
        target = target->parent();
    }
    const bool onMeasurement = target && nodeType(target) == MeasurementNode && target != (item ? item->parent() : nullptr);
    // The drag is accepted when it enters, where it can be dropped is decided as it moves
    if(!item || (event->type() != QEvent::DragEnter && !onMeasurement)) {
        event->ignore();
        return;
    }
    event->setDropAction(Qt::CopyAction);
    event->accept();
    if(event->type() == QEvent::Drop) {
        const auto *profile = static_cast<const DepthProfile *>(dragged);
        auto *measurement = const_cast<Measurement *>(static_cast<const Measurement *>(objectOf(target)));
        // The tree is changed after the drag has finished
        QTimer::singleShot(0, this, [this, profile, measurement]() { copyDepthProfile(profile, measurement); });
    }
}

void ProjectPanel::copyDepthProfile(const DepthProfile *profile, Measurement *target) {
    // The source measurement, the profile may have been removed meanwhile
    const Measurement *source = nullptr;
    m_project->forEachMeasurement([&](const Measurement *measurement) {
        for(const auto &candidate : measurement->depthProfiles) {
            if(candidate.get() == profile) {
                source = measurement;
            }
        }
    });
    QTreeWidgetItem *targetItem = measurementItem(target);
    if(!source || !targetItem) {
        return;
    }
    // The settings are copied, the selections are those of the target with the same element or isotope and type
    auto copy = std::make_unique<DepthProfile>(*profile);
    copy->name = target->uniqueDepthProfileName(profile->name);
    copy->cutIds = correspondingCutIds(profile->cutIds, *source, *target);
    if(copy->cutIds.isEmpty()) {
        for(const Cut &cut : target->cuts) {
            copy->cutIds.append(cut.id); // None correspond, all are included as in a new profile
        }
    }
    copy->cutIdsExcludedFromAverage = correspondingCutIds(profile->cutIdsExcludedFromAverage, *source, *target);
    copy->cutIdsHiddenFromPlot = correspondingCutIds(profile->cutIdsHiddenFromPlot, *source, *target);
    copy->cutIdsWithoutLabel = correspondingCutIds(profile->cutIdsWithoutLabel, *source, *target);
    // Entries by cut id go to the corresponding cuts, the others are dropped
    auto corresponding = [source, target](int id) {
        const QList<int> ids = correspondingCutIds({id}, *source, *target);
        return ids.isEmpty() ? 0 : ids.first();
    };
    copy->labelPositions.clear();
    for(auto i = profile->labelPositions.begin(); i != profile->labelPositions.end(); ++i) {
        if(const int id = corresponding(i.key()); id > 0) {
            copy->labelPositions.insert(id, i.value());
        }
    }
    copy->cutRanges.clear();
    for(auto i = profile->cutRanges.begin(); i != profile->cutRanges.end(); ++i) {
        if(const int id = corresponding(i.key()); id > 0) {
            copy->cutRanges.insert(id, i.value());
        }
    }
    target->depthProfiles.push_back(std::move(copy));
    QTreeWidgetItem *profileItem = createDepthProfileItem(*target->depthProfiles.back(),
                                                          static_cast<int>(target->depthProfiles.size() - 1));
    // Depth profiles before split analyses
    targetItem->insertChild(FirstAnalysisChild - 1 + static_cast<int>(target->spectra.size() + target->depthProfiles.size()), profileItem);
    targetItem->setExpanded(true);
    m_tree->setCurrentItem(profileItem);
    emit modified();
}

void ProjectPanel::handleFileDrag(QDropEvent *event, QTreeWidgetItem *target) {
    // Only attached files of this project. Dropped on a sample or the items under it, the file moves to that sample,
    // dropped anywhere else to the project, where its files are listed last.
    const void *dragged = draggedObject(event->mimeData(), FileMimeType);
    QTreeWidgetItem *item = nullptr;
    for(QTreeWidgetItemIterator it(m_tree); m_project && *it && dragged && !item; ++it) {
        if(nodeType(*it) == FileNode && &filesOf(*it).at(nodeIndex(*it)) == dragged) {
            item = *it;
        }
    }
    if(!item) {
        event->ignore();
        return;
    }
    Sample *from = sampleOf(item);
    Sample *to = target ? sampleOf(target) : nullptr;
    const QString path = filesOf(item).at(nodeIndex(item)).path;
    const QList<AttachedFile> &targetFiles = to ? to->files : m_project->files();
    const bool alreadyThere = std::any_of(targetFiles.begin(), targetFiles.end(),
                                          [&path](const AttachedFile &file) { return file.path == path; });
    // The drag is accepted when it enters, where it can be dropped is decided as it moves
    if(event->type() != QEvent::DragEnter && (to == from || alreadyThere)) {
        event->ignore();
        return;
    }
    event->setDropAction(Qt::MoveAction);
    event->accept();
    if(event->type() == QEvent::Drop) {
        // The tree is changed after the drag has finished
        QTimer::singleShot(0, this, [this, from, path, to]() { moveFile(from, path, to); });
    }
}

QTreeWidgetItem *ProjectPanel::sampleItem(const Sample *sample) const {
    for(int row = firstSampleRow(); row < firstReportRow(); row++) {
        if(objectOf(m_tree->topLevelItem(row)) == sample) {
            return m_tree->topLevelItem(row);
        }
    }
    return nullptr;
}

void ProjectPanel::moveFile(Sample *from, const QString &path, Sample *to) {
    QList<AttachedFile> &source = from ? from->files : m_project->files();
    QList<AttachedFile> &target = to ? to->files : m_project->files();
    const auto found = std::find_if(source.begin(), source.end(), [&path](const AttachedFile &file) { return file.path == path; });
    if(found == source.end()) {
        return;
    }
    const qsizetype index = found - source.begin();
    // An image open in a tab belongs to its sample, it is closed and opened again from the new place
    emit fileAboutToBeRemoved(from, path);
    {
        const QSignalBlocker blocker(m_tree);
        target.append(source.takeAt(index));
        // The item of the file is removed from its old place and the remaining files there renumbered
        QTreeWidgetItem *fromItem = from ? sampleItem(from) : nullptr;
        const int fromRow = from ? 0 : firstFileRow();
        const int count = from ? fromItem->childCount() : m_tree->topLevelItemCount();
        for(int i = fromRow, fileIndex = 0; i < count; i++) {
            QTreeWidgetItem *child = from ? fromItem->child(i) : m_tree->topLevelItem(i);
            if(nodeType(child) != FileNode) {
                continue;
            }
            if(fileIndex == index) {
                delete child;
                break;
            }
            fileIndex++;
        }
        if(fromItem) {
            renumberChildren(fromItem, FileNode);
        } else {
            for(int row = firstFileRow(); row < m_tree->topLevelItemCount(); row++) {
                m_tree->topLevelItem(row)->setData(0, IndexRole, row - firstFileRow());
            }
        }
        QTreeWidgetItem *fileItem = createFileItem(target.last(), static_cast<int>(target.size() - 1));
        if(to) {
            QTreeWidgetItem *toItem = sampleItem(to);
            toItem->addChild(fileItem);
            toItem->setExpanded(true);
        } else {
            m_tree->addTopLevelItem(fileItem);
        }
        m_tree->setCurrentItem(fileItem);
    }
    currentItemChanged(m_tree->currentItem());
    emit modified();
}

void ProjectPanel::moveMeasurement(Measurement *measurement, int targetSample) {
    for(size_t i = 0; i < m_project->sampleCount(); i++) {
        auto &measurements = m_project->sample(i)->measurements;
        const auto found = std::find_if(measurements.begin(), measurements.end(),
                                        [measurement](const auto &m) { return m.get() == measurement; });
        if(found != measurements.end()) {
            // The measurement object itself is moved, so open views still refer to it
            m_project->sample(targetSample)->measurements.push_back(std::move(*found));
            measurements.erase(found);
            rebuildSampleItems(measurement);
            emit modified();
            return;
        }
    }
}

void ProjectPanel::removeDetector() {
    const DetectorSettings *detector = currentDetector();
    if(!detector) {
        return;
    }
    const qsizetype users = m_project->measurementsUsing(detector).size();
    QString question = QString("Remove detector settings \"%1\"?").arg(displayName(detector->name));
    if(users > 0) {
        question += QString(" %1 measurement(s) use them and will have no detector settings.").arg(users);
    }
    if(QMessageBox::question(this, "Remove Detector Settings", question) != QMessageBox::Yes) {
        return;
    }
    emit detectorAboutToBeRemoved(currentDetector());
    {
        const QSignalBlocker blocker(m_tree);
        QTreeWidgetItem *item = m_tree->currentItem();
        m_project->removeDetector(m_tree->indexOfTopLevelItem(item) - FirstSettingsRow - m_project->settingsCount());
        delete item;
    }
    currentItemChanged(m_tree->currentItem());
    emit modified();
}

void ProjectPanel::removePhysics() {
    const PhysicsSettings *physics = currentPhysics();
    if(!physics) {
        return;
    }
    const qsizetype users = m_project->measurementsUsing(physics).size();
    QString question = QString("Remove physics settings \"%1\"?").arg(displayName(physics->name));
    if(users > 0) {
        question += QString(" %1 measurement(s) use them and will use the default physics settings.").arg(users);
    }
    if(QMessageBox::question(this, "Remove Physics Settings", question) != QMessageBox::Yes) {
        return;
    }
    emit physicsAboutToBeRemoved(currentPhysics());
    {
        const QSignalBlocker blocker(m_tree);
        QTreeWidgetItem *item = m_tree->currentItem();
        m_project->removePhysics(m_tree->indexOfTopLevelItem(item) - FirstSettingsRow - m_project->settingsCount()
                                 - m_project->detectorCount());
        delete item;
    }
    currentItemChanged(m_tree->currentItem());
    emit modified();
}

void ProjectPanel::itemRenamed(QTreeWidgetItem *item) {
    // Called for any change of an item, also when its text is set below; only edits by the user change a name
    if(!m_project || !(item->flags() & Qt::ItemIsEditable)) {
        return;
    }
    const QString text = item->text(0).trimmed();
    QString *name = nullptr;
    bool sort = false;
    switch(nodeType(item)) {
        case ProjectNode:
            if(text == m_project->displayName()) {
                return;
            }
            m_project->setName(text);
            break;
        case SettingsNode:
            name = &settingsOf(item)->name;
            break;
        case DetectorNode:
            name = &detectorOf(item)->name;
            break;
        case PhysicsNode:
            name = &physicsOf(item)->name;
            break;
        case SampleNode:
            name = &objectOf<Sample>(item)->name;
            sort = true;
            break;
        case MeasurementNode:
            name = &objectOf<Measurement>(item)->name;
            sort = true;
            break;
        case SpectrumNode:
            name = &objectOf<EnergySpectrum>(item)->name;
            break;
        case DepthProfileNode:
            name = &objectOf<DepthProfile>(item)->name;
            break;
        case SplitNode:
            name = &objectOf<SplitAnalysis>(item)->name;
            break;
        case ReportNode:
            name = &objectOf<Report>(item)->name;
            break;
        default:
            return;
    }
    if(name) {
        if(text == *name || (text == displayName(QString()) && name->isEmpty())) {
            return;
        }
        *name = text;
    }
    // Not in the handler of the tree: sorting rebuilds the items and the views are updated
    const NodeType type = nodeType(item);
    const void *renamed = objectOf(item);
    const QString shown = displayName(name ? *name : text); // "(unnamed)" for an empty name
    QTimer::singleShot(0, this, [this, type, object = renamed, sort, shown]() {
        switch(type) {
            case ProjectNode:
                updateProjectName();
                emit projectRenamed();
                break;
            case SettingsNode:
            case DetectorNode:
            case PhysicsNode:
                settingsEdited(); // The names in the tree
                emit settingsRenamed();
                break;
            case MeasurementNode:
                emit measurementRenamed(const_cast<Measurement *>(static_cast<const Measurement *>(object)));
                break;
            case SpectrumNode:
                emit spectrumRenamed(const_cast<EnergySpectrum *>(static_cast<const EnergySpectrum *>(object)));
                break;
            case DepthProfileNode:
                emit depthProfileRenamed(const_cast<DepthProfile *>(static_cast<const DepthProfile *>(object)));
                break;
            case SplitNode:
                emit splitRenamed(const_cast<SplitAnalysis *>(static_cast<const SplitAnalysis *>(object)));
                break;
            case ReportNode:
                emit reportRenamed(const_cast<Report *>(static_cast<const Report *>(object)));
                break;
            default:
                break;
        }
        if(sort) {
            sortSamples();
        } else if(object) {
            for(QTreeWidgetItemIterator it(m_tree); *it; ++it) {
                if(objectOf(*it) == object) {
                    const QSignalBlocker blocker(m_tree);
                    (*it)->setText(0, shown);
                }
            }
        }
        emit modified();
    });
}

void ProjectPanel::addSample() {
    if(!m_project) {
        return;
    }
    const Sample *sample = m_project->addSample(m_project->uniqueSampleName(QString("Sample %1").arg(m_project->sampleCount() + 1)));
    rebuildSampleItems(sample);
    m_tree->editItem(m_tree->currentItem()); // Named right away
    emit modified();
}

void ProjectPanel::sortSamples() {
    if(!m_project) {
        return;
    }
    QTreeWidgetItem *current = m_tree->currentItem();
    const void *object = current ? objectOf(current) : nullptr;
    if(current && !object) {
        object = objectOf(topLevelOf(current)); // A file or settings, select its sample or keep the selection
    }
    rebuildSampleItems(object);
}

void ProjectPanel::rebuildSampleItems(const void *select) {
    // Samples and their measurements are sorted in the project, the sample items are rebuilt in that order
    m_project->sortByName();
    QSet<const void *> collapsed;
    QTreeWidgetItem *current = m_tree->currentItem();
    const bool keepCurrent = current && nodeType(topLevelOf(current)) != SampleNode && !select;
    {
        const QSignalBlocker blocker(m_tree);
        // Only the sample items, the reports after them stay
        for(int row = m_tree->topLevelItemCount() - 1; row >= firstSampleRow(); row--) {
            QTreeWidgetItem *item = m_tree->topLevelItem(row);
            if(nodeType(item) != SampleNode) {
                continue;
            }
            for(QTreeWidgetItemIterator it(item); *it && topLevelOf(*it) == item; ++it) {
                if((*it)->childCount() > 0 && !(*it)->isExpanded()) {
                    collapsed.insert(objectOf(*it));
                }
            }
            delete item;
        }
        QTreeWidgetItem *selected = keepCurrent ? current : nullptr;
        for(size_t i = 0; i < m_project->sampleCount(); i++) {
            const Sample *sample = m_project->sample(i);
            QTreeWidgetItem *item = createSampleItem(*sample);
            m_tree->insertTopLevelItem(firstSampleRow() + static_cast<int>(i), item);
            for(QTreeWidgetItemIterator it(item); *it && topLevelOf(*it) == item; ++it) {
                (*it)->setExpanded((*it)->childCount() > 0 && !collapsed.contains(objectOf(*it)));
                if(!selected && objectOf(*it) == select) {
                    selected = *it;
                }
            }
        }
        for(QTreeWidgetItem *parent = selected ? selected->parent() : nullptr; parent; parent = parent->parent()) {
            parent->setExpanded(true);
        }
        m_tree->setCurrentItem(selected);
    }
    // The properties are only refreshed when the selection changed, so that edits in progress are not disturbed
    if(!current || m_tree->currentItem() != current) {
        currentItemChanged(m_tree->currentItem());
    }
}

void ProjectPanel::removeSample() {
    Sample *sample = currentSample();
    if(!sample) {
        return;
    }
    const auto answer = QMessageBox::question(this, "Remove Sample",
                                              QString("Remove sample \"%1\" and all its metadata, file references and measurements?")
                                                      .arg(displayName(sample->name)));
    if(answer != QMessageBox::Yes) {
        return;
    }
    emit sampleAboutToBeRemoved(sample);
    {
        // Tree and project are updated together before the properties are refreshed for the new current item
        const QSignalBlocker blocker(m_tree);
        QTreeWidgetItem *item = topLevelOf(m_tree->currentItem());
        m_project->removeSample(sampleIndexOf(item));
        delete item;
    }
    currentItemChanged(m_tree->currentItem());
    emit modified();
}

void ProjectPanel::addMeasurements() {
    const int sampleIndex = sampleIndexOf(m_tree->currentItem());
    if(sampleIndex < 0) {
        return;
    }
    const QStringList fileNames = QFileDialog::getOpenFileNames(this, "Add Measurements", projectDirectory(),
                                                                "ToF-E event files (*.asc);;All files (*)");
    if(!fileNames.isEmpty()) {
        addMeasurementFiles(sampleIndex, fileNames);
    }
}

void ProjectPanel::addMeasurementFiles(int sampleIndex, const QStringList &fileNames) {
    const Measurement *last = addMeasurementsTo(m_project->sample(sampleIndex), fileNames);
    rebuildSampleItems(last);
    emit modified();
}

const Measurement *ProjectPanel::addMeasurementsTo(Sample *sample, const QStringList &fileNames, DetectorSettings *detector) {
    const Measurement *last = nullptr;
    QList<Measurement *> rewritten; // Their data files may have changed
    QApplication::setOverrideCursor(Qt::WaitCursor); // Checksums of large files take a while
    for(const QString &fileName : fileNames) {
        const QFileInfo fileInfo(fileName);
        const QString path = fileInfo.absoluteFilePath();
        // A file written again, e.g. converted with other parameters, is the same measurement. Its data is reloaded,
        // which also updates its checksum.
        const Measurement *existing = nullptr;
        for(size_t i = 0; i < m_project->sampleCount(); i++) {
            for(const auto &measurement : m_project->sample(i)->measurements) {
                if(measurement->path == path) {
                    if(!rewritten.contains(measurement.get())) {
                        rewritten.append(measurement.get());
                    }
                    if(m_project->sample(i) == sample) {
                        existing = measurement.get();
                    }
                }
            }
        }
        if(existing) {
            last = existing;
            continue;
        }
        // "sample_01.asc" is named "sample_01"
        const bool asc = fileInfo.suffix().compare(QLatin1String("asc"), Qt::CaseInsensitive) == 0;
        auto measurement = std::make_unique<Measurement>(asc ? fileInfo.completeBaseName() : fileInfo.fileName(),
                                                         QString(), path);
        measurement->sha256 = fileChecksum(path);
        // When there is no choice to make, assign the settings right away
        if(m_project->settingsCount() == 1) {
            measurement->settings = m_project->settings(0);
        }
        if(detector) {
            measurement->detector = detector;
        } else if(m_project->detectorCount() == 1) {
            measurement->detector = m_project->detector(0);
        }
        if(m_project->physicsCount() == 1) {
            measurement->physics = m_project->physics(0);
        }
        last = measurement.get();
        sample->measurements.push_back(std::move(measurement));
    }
    QApplication::restoreOverrideCursor();
    for(Measurement *measurement : rewritten) {
        emit dataReloadRequested(measurement);
    }
    return last;
}

void ProjectPanel::convertCoincidenceFiles() {
    if(!m_project) {
        return;
    }
    const QStringList fileNames = QFileDialog::getOpenFileNames(this, "Import Event Data", projectDirectory(),
                                                                "Coincidence files (*.evnt);;All files (*)");
    if(fileNames.isEmpty()) {
        return;
    }
    CoincidenceDialog dialog(*m_project, currentSample(), this);
    dialog.addFiles(fileNames);
    if(dialog.exec() != QDialog::Accepted) {
        return;
    }
    // Samples are found by name, new names create samples
    QMap<QString, QStringList> filesBySample;
    QStringList sampleOrder;
    for(const CoincidenceDialog::ConvertedFile &file : dialog.converted()) {
        if(!filesBySample.contains(file.sample)) {
            sampleOrder.append(file.sample);
        }
        filesBySample[file.sample].append(file.path);
    }
    const Measurement *last = nullptr;
    for(const QString &name : sampleOrder) {
        Sample *sample = nullptr;
        for(size_t i = 0; i < m_project->sampleCount() && !sample; i++) {
            if(m_project->sample(i)->name == name) {
                sample = m_project->sample(i);
            }
        }
        if(!sample) {
            sample = m_project->addSample(name);
        }
        last = addMeasurementsTo(sample, filesBySample.value(name), dialog.detector());
    }
    rebuildSampleItems(last);
    emit settingsRenamed(); // Settings tabs show the coincidence parameters stored in the detector
    emit modified();
}

void ProjectPanel::addFiles() {
    if(Sample *sample = m_project ? currentSample() : nullptr) {
        addFilesTo(sample);
    }
}

void ProjectPanel::addProjectFiles() {
    if(m_project) {
        addFilesTo(nullptr);
    }
}

void ProjectPanel::addFilesTo(Sample *sample) {
    // Files of a sample are under its item after the measurements, those of the project are the last top-level items
    QList<AttachedFile> &files = sample ? sample->files : m_project->files();
    const QStringList fileNames = QFileDialog::getOpenFileNames(this, sample ? "Add Files" : "Add Files to Project",
                                                                projectDirectory());
    if(fileNames.isEmpty()) {
        return;
    }
    QTreeWidgetItem *sampleItem = sample ? topLevelOf(m_tree->currentItem()) : nullptr;
    QTreeWidgetItem *lastItem = nullptr;
    QApplication::setOverrideCursor(Qt::WaitCursor);
    for(const QString &fileName : fileNames) {
        const QString path = QFileInfo(fileName).absoluteFilePath();
        files.append(AttachedFile{path, {}, fileChecksum(path)});
        lastItem = createFileItem(files.last(), static_cast<int>(files.size() - 1));
        if(sampleItem) {
            sampleItem->addChild(lastItem);
        } else {
            m_tree->addTopLevelItem(lastItem);
        }
    }
    QApplication::restoreOverrideCursor();
    if(sampleItem) {
        sampleItem->setExpanded(true);
    }
    m_tree->setCurrentItem(lastItem);
    emit modified();
}

void ProjectPanel::removeCurrentMeasurement() {
    QTreeWidgetItem *item = m_tree->currentItem();
    QTreeWidgetItem *parent = item->parent();
    auto &measurements = currentSample()->measurements;
    const int index = nodeIndex(item);
    emit measurementAboutToBeRemoved(measurements.at(index).get());
    m_project->removeFromReports(measurements.at(index).get());
    {
        const QSignalBlocker blocker(m_tree);
        measurements.erase(measurements.begin() + index);
        delete item;
        renumberChildren(parent, MeasurementNode);
        m_tree->setCurrentItem(parent);
    }
    currentItemChanged(parent);
    emit modified();
}

void ProjectPanel::addSpectrum() {
    QTreeWidgetItem *item = m_tree->currentItem();
    if(!m_project || !item || (nodeType(item) != MeasurementNode && nodeType(item) != SpectrumNode)) {
        return;
    }
    if(nodeType(item) == SpectrumNode) {
        item = item->parent();
    }
    Measurement *measurement = currentMeasurement();
    auto spectrum = std::make_unique<EnergySpectrum>();
    spectrum->name = measurement->uniqueSpectrumName("Energy spectrum");
    for(const Cut &cut : measurement->cuts) {
        if(isAnalyzed(cut)) {
            spectrum->cutIds.append(cut.id);
        }
    }
    measurement->spectra.push_back(std::move(spectrum));
    QTreeWidgetItem *spectrumItem = createSpectrumItem(*measurement->spectra.back(), static_cast<int>(measurement->spectra.size() - 1));
    item->insertChild(FirstAnalysisChild - 1 + static_cast<int>(measurement->spectra.size()), spectrumItem); // Before depth profiles
    item->setExpanded(true);
    m_tree->setCurrentItem(spectrumItem);
    emit modified();
    emit spectrumOpenRequested(measurement, currentSpectrum());
}

void ProjectPanel::removeCurrentSpectrum() {
    QTreeWidgetItem *item = m_tree->currentItem();
    if(!item || nodeType(item) != SpectrumNode) {
        return;
    }
    QTreeWidgetItem *parent = item->parent();
    auto &spectra = currentMeasurement()->spectra;
    const int index = nodeIndex(item);
    emit spectrumAboutToBeRemoved(spectra.at(index).get());
    {
        const QSignalBlocker blocker(m_tree);
        spectra.erase(spectra.begin() + index);
        delete item;
        renumberChildren(parent, SpectrumNode);
        m_tree->setCurrentItem(parent);
    }
    currentItemChanged(parent);
    emit modified();
}

void ProjectPanel::addDepthProfile() {
    QTreeWidgetItem *item = m_tree->currentItem();
    if(!m_project || !item) {
        return;
    }
    if(isAnalysisNode(item)) {
        item = item->parent();
    }
    if(nodeType(item) != MeasurementNode) {
        return;
    }
    m_tree->setCurrentItem(item);
    Measurement *measurement = currentMeasurement();
    auto profile = std::make_unique<DepthProfile>(Defaults::depthProfile());
    profile->name = measurement->uniqueDepthProfileName("Depth profile");
    for(const Cut &cut : measurement->cuts) {
        if(isAnalyzed(cut)) {
            profile->cutIds.append(cut.id);
        }
    }
    measurement->depthProfiles.push_back(std::move(profile));
    QTreeWidgetItem *profileItem = createDepthProfileItem(*measurement->depthProfiles.back(),
                                                          static_cast<int>(measurement->depthProfiles.size() - 1));
    // Depth profiles before split analyses
    item->insertChild(FirstAnalysisChild - 1 + static_cast<int>(measurement->spectra.size() + measurement->depthProfiles.size()), profileItem);
    item->setExpanded(true);
    m_tree->setCurrentItem(profileItem);
    emit modified();
    emit depthProfileOpenRequested(measurement, currentDepthProfile());
}

void ProjectPanel::removeCurrentDepthProfile() {
    QTreeWidgetItem *item = m_tree->currentItem();
    if(!item || nodeType(item) != DepthProfileNode) {
        return;
    }
    QTreeWidgetItem *parent = item->parent();
    auto &profiles = currentMeasurement()->depthProfiles;
    const int index = nodeIndex(item);
    emit depthProfileAboutToBeRemoved(profiles.at(index).get());
    m_project->removeFromReports(profiles.at(index).get());
    {
        const QSignalBlocker blocker(m_tree);
        profiles.erase(profiles.begin() + index);
        delete item;
        renumberChildren(parent, DepthProfileNode);
        m_tree->setCurrentItem(parent);
    }
    currentItemChanged(parent);
    emit modified();
}

void ProjectPanel::addSplit() {
    QTreeWidgetItem *item = m_tree->currentItem();
    if(!m_project || !item) {
        return;
    }
    if(isAnalysisNode(item)) {
        item = item->parent();
    }
    if(nodeType(item) != MeasurementNode) {
        return;
    }
    m_tree->setCurrentItem(item);
    Measurement *measurement = currentMeasurement();
    auto split = std::make_unique<SplitAnalysis>();
    split->name = measurement->uniqueSplitAnalysisName("Split analysis");
    for(const Cut &cut : measurement->cuts) {
        split->cutIds.append(cut.id);
    }
    measurement->splitAnalyses.push_back(std::move(split));
    QTreeWidgetItem *splitItem = createSplitItem(*measurement->splitAnalyses.back(),
                                                 static_cast<int>(measurement->splitAnalyses.size() - 1));
    item->addChild(splitItem);
    item->setExpanded(true);
    m_tree->setCurrentItem(splitItem);
    emit modified();
    emit splitOpenRequested(measurement, currentSplit());
}

void ProjectPanel::removeCurrentSplit() {
    QTreeWidgetItem *item = m_tree->currentItem();
    if(!item || nodeType(item) != SplitNode) {
        return;
    }
    QTreeWidgetItem *parent = item->parent();
    auto &splits = currentMeasurement()->splitAnalyses;
    const int index = nodeIndex(item);
    emit splitAboutToBeRemoved(splits.at(index).get());
    m_project->removeFromReports(splits.at(index).get());
    {
        const QSignalBlocker blocker(m_tree);
        splits.erase(splits.begin() + index);
        delete item;
        renumberChildren(parent, SplitNode);
        m_tree->setCurrentItem(parent);
    }
    currentItemChanged(parent);
    emit modified();
}

void ProjectPanel::addReport() {
    if(!m_project) {
        return;
    }
    Report *report = m_project->addReport("Report");
    QTreeWidgetItem *item = createReportItem(*report, static_cast<int>(m_project->reportCount() - 1));
    m_tree->insertTopLevelItem(firstFileRow() - 1, item); // After the other reports, before the files of the project
    m_tree->setCurrentItem(item);
    emit modified();
    emit reportOpenRequested(report);
}

void ProjectPanel::removeCurrentReport() {
    QTreeWidgetItem *item = m_tree->currentItem();
    if(!item || nodeType(item) != ReportNode) {
        return;
    }
    const int index = nodeIndex(item);
    emit reportAboutToBeRemoved(m_project->report(static_cast<size_t>(index)));
    {
        const QSignalBlocker blocker(m_tree);
        m_project->removeReport(static_cast<size_t>(index));
        delete item;
        // Renumbered, the reports are followed by the files of the project
        for(int row = firstReportRow(); row < firstFileRow(); row++) {
            m_tree->topLevelItem(row)->setData(0, IndexRole, row - firstReportRow());
        }
        m_tree->setCurrentItem(nullptr);
    }
    currentItemChanged(nullptr);
    emit modified();
}

void ProjectPanel::duplicateCurrentAnalysis() {
    QTreeWidgetItem *item = m_tree->currentItem();
    if(!m_project || !item || !isAnalysisNode(item) || nodeType(item) == HistogramNode || nodeType(item) == SelectionsNode) {
        return;
    }
    // A copy with all of its settings under the same measurement, its selections are the same, only the name changes.
    // After the others of its kind, which come after the histogram in the order spectra, depth profiles, split analyses.
    QTreeWidgetItem *parent = item->parent();
    Measurement *measurement = currentMeasurement();
    const int index = nodeIndex(item);
    QTreeWidgetItem *copy = nullptr;
    switch(nodeType(item)) {
        case SpectrumNode: {
            auto spectrum = std::make_unique<EnergySpectrum>(*measurement->spectra.at(index));
            spectrum->name = measurement->uniqueSpectrumName(spectrum->name);
            measurement->spectra.push_back(std::move(spectrum));
            copy = createSpectrumItem(*measurement->spectra.back(), static_cast<int>(measurement->spectra.size() - 1));
            parent->insertChild(FirstAnalysisChild - 1 + static_cast<int>(measurement->spectra.size()), copy);
            break;
        }
        case DepthProfileNode: {
            auto profile = std::make_unique<DepthProfile>(*measurement->depthProfiles.at(index));
            profile->name = measurement->uniqueDepthProfileName(profile->name);
            measurement->depthProfiles.push_back(std::move(profile));
            copy = createDepthProfileItem(*measurement->depthProfiles.back(),
                                          static_cast<int>(measurement->depthProfiles.size() - 1));
            parent->insertChild(FirstAnalysisChild - 1 + static_cast<int>(measurement->spectra.size() + measurement->depthProfiles.size()), copy);
            break;
        }
        case SplitNode: {
            auto split = std::make_unique<SplitAnalysis>(*measurement->splitAnalyses.at(index));
            split->name = measurement->uniqueSplitAnalysisName(split->name);
            measurement->splitAnalyses.push_back(std::move(split));
            copy = createSplitItem(*measurement->splitAnalyses.back(), static_cast<int>(measurement->splitAnalyses.size() - 1));
            parent->addChild(copy);
            break;
        }
        default:
            return;
    }
    m_tree->setCurrentItem(copy);
    emit modified();
}

void ProjectPanel::addFileActions(QMenu &menu) {
    if(isImageFile(currentFile().path)) {
        menu.addAction("Open Image", this, [this]() { emit imageOpenRequested(currentSample(), currentFile().path); });
        menu.addAction("Open Externally", this, &ProjectPanel::openCurrentFile);
    } else {
        menu.addAction("Open File", this, &ProjectPanel::openCurrentFile);
    }
    menu.addAction("Remove File", this, &ProjectPanel::removeCurrentFile);
    menu.addSeparator();
}

void ProjectPanel::openCurrentFile() {
    QDesktopServices::openUrl(QUrl::fromLocalFile(currentFile().path));
}

void ProjectPanel::removeCurrentFile() {
    QTreeWidgetItem *item = m_tree->currentItem();
    QTreeWidgetItem *parent = item->parent();
    emit fileAboutToBeRemoved(currentSample(), currentFile().path);
    {
        const QSignalBlocker blocker(m_tree);
        filesOf(item).removeAt(nodeIndex(item));
        delete item;
        if(parent) {
            renumberChildren(parent, FileNode);
        } else {
            for(int row = firstFileRow(); row < m_tree->topLevelItemCount(); row++) { // The files of the project
                m_tree->topLevelItem(row)->setData(0, IndexRole, row - firstFileRow());
            }
        }
        m_tree->setCurrentItem(parent);
    }
    currentItemChanged(parent);
    emit modified();
}

