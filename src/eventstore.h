/*

    JaRA, a program for time-of-flight elastic recoil detection analysis
    Copyright (C) 2026 Jaakko Julin

    This program is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation; either version 2 of the License, or
    (at your option) any later version.

    See LICENSE.txt for the full license.

 */

#ifndef JARA_EVENTSTORE_H
#define JARA_EVENTSTORE_H

#include <map>
#include <memory>
#include <vector>

#include <QList>
#include <QObject>
#include <QSet>
#include <QString>

#include "tofedata.h"

class Project;
struct Measurement;

// The events of one measurement's data file, as read
struct MeasurementEvents {
    std::vector<ToFEEvent> list;
    QString path; // The file they were read from
    QString sha256; // Of the file as read, empty when it could not be read
    QString errorMessage; // Why it could not be read, the list is then empty
    bool isLoaded() const { return errorMessage.isEmpty(); }
};

// Reads the data files of a project's measurements and keeps one copy of the events of each in memory while they are
// used. The events in memory are the data: a file changed or removed after reading does not matter until the
// measurement's data is reloaded. Selections without an event count are counted when the events are in memory.
class EventStore : public QObject {
    Q_OBJECT

public:
    explicit EventStore(Project &project);

    // The measurement's events, read when they are not in memory. They stay in memory while the user is registered,
    // until it calls release() or is destroyed. The reference is valid until eventsChanged() for the measurement: do not
    // keep it past that, call events() again.
    const MeasurementEvents &events(Measurement *measurement, QObject *user);
    void release(Measurement *measurement, QObject *user); // Freed when no users are left
    // nullptr when not in memory, never reads the file
    const MeasurementEvents *loadedEvents(const Measurement *measurement) const;
    // Reads the data file again for the user, who releases the events when done with them. eventsChanged() is emitted
    // before the events in memory are freed, so that the old and the new ones are not in memory together; the users stay
    // registered. The measurement gets the checksum of the file as read. When it has changed, the event counts of the
    // selections are cleared, and counted again from the new events.
    void reload(Measurement *measurement, QObject *user);
    // Counts the events in the selections that have no count, of measurements whose events are in memory. Call after
    // the project changed. Forgets measurements no longer in the project.
    void countCutEvents();
    // Counts the events in the selections of the measurement that have no count. When its events are not in memory, the
    // data file is read for it and freed after. A file that cannot be read is not tried again until reload().
    void countCutEvents(Measurement *measurement);

signals:
    // The events of the measurement are about to be freed, users drop whatever refers to them before this returns
    void eventsChanged(Measurement *measurement);
    void cutEventsCounted(Measurement *measurement); // Some selections of the measurement got their event counts

private slots:
    void userDestroyed(QObject *user);

private:
    struct Entry {
        std::unique_ptr<MeasurementEvents> events; // nullptr when not read
        QList<QObject *> users;
    };

    Entry &use(Measurement *measurement, QObject *user); // The entry, with the user registered
    static void read(const Measurement *measurement, Entry &entry); // The events of the data file into the entry

    Project &m_project;
    std::map<const Measurement *, Entry> m_entries; // Only of measurements with users
    QSet<const Measurement *> m_unreadable; // Their data files could not be read for counting
};

#endif // JARA_EVENTSTORE_H
