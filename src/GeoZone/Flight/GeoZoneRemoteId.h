/****************************************************************************
 *
 * (c) 2009-2024 QGROUNDCONTROL PROJECT <http://www.qgroundcontrol.org>
 *
 * QGroundControl is licensed according to the terms in the file
 * COPYING.md in the root of the source code directory.
 *
 ****************************************************************************/

#pragma once

#include <QtCore/QString>

#include <optional>

#include "GeoZoneOperatorDetails.h"

class Fact;
class QObject;
class Vehicle;

/// The Remote ID of QGroundControl's Remote ID settings and of the vehicle's RemoteIDManager, which flights in U-space
/// airspace need: for the pre-flight checklist and the mission check, and the operator and aircraft details of the
/// exports
namespace GeoZoneRemoteId {

/// Whether the Remote ID is ready for a flight, see RemoteIDManager
struct Status {
    bool vehicle = false;           ///< A vehicle is connected, otherwise only the operator ID is known
    bool available = false;         ///< The vehicle sends OPEN_DRONE_ID_ARM_STATUS
    bool commsGood = false;         ///< It sent it recently
    bool armStatusGood = false;     ///< The Remote ID is ready to arm
    QString armStatusError;         ///< Why it isn't, as the Remote ID reports
    bool operatorIdGood = false;    ///< The operator ID of the Remote ID region is set, see RemoteIDSettings
};

/// @return The operator ID setting of the region of the Remote ID settings
Fact *operatorIdFact();

/// Connects the changes of the operator ID read by status() to a slot without arguments of the receiver
template<typename Receiver, typename Slot>
void connectOperatorIdChanged(Receiver *receiver, Slot slot);

/// @return Status of the vehicle's Remote ID and the operator ID of the settings, only the latter without vehicle
Status status(Vehicle *vehicle);

/// @return Why the Remote ID isn't ready for a flight in U-space, empty when it is. Without a vehicle, only the
///         operator ID is checked.
QString problem(const Status &status);

/// @return The operator and aircraft of the Remote ID settings
GeoZoneOperatorDetails operatorDetails();
/// @return The operator details when the exports include them, see GeoZoneSettings::includeOperatorDetails
std::optional<GeoZoneOperatorDetails> exportedOperatorDetails();

} // namespace GeoZoneRemoteId

#include "RemoteIDSettings.h"
#include "SettingsManager.h"

template<typename Receiver, typename Slot>
void GeoZoneRemoteId::connectOperatorIdChanged(Receiver *receiver, Slot slot)
{
    (void) QObject::connect(SettingsManager::instance()->remoteIDSettings(), &RemoteIDSettings::operatorIDValidForRegionChanged, receiver, slot);
}
