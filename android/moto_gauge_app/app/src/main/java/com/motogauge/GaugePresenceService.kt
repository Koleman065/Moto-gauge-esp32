package com.motogauge

import android.companion.AssociationInfo
import android.companion.CompanionDeviceService

/**
 * Android binds this service when the paired gauge appears in range. Apps holding the
 * companion-device permissions are allowed to start a foreground service from here,
 * which is how the link starts without opening the app.
 */
class GaugePresenceService : CompanionDeviceService() {

    override fun onDeviceAppeared(associationInfo: AssociationInfo) {
        GaugeLink.log("auto-start: gauge appeared")
        Perms.startLink(this)
    }

    override fun onDeviceDisappeared(associationInfo: AssociationInfo) {
        GaugeLink.log("auto-start: gauge out of range")
    }
}
