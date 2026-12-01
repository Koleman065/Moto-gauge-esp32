package com.motogauge

import android.app.Activity
import android.app.KeyguardManager
import android.os.Bundle
import java.lang.ref.WeakReference

/**
 * Invisible helper for the garage action: wakes the screen and asks Android to dismiss
 * the lock screen. That only succeeds without a PIN while the phone is being kept
 * unlocked (Extend Unlock with the gauge as a trusted device); otherwise Android shows
 * the PIN prompt and the garage action gives up after its timeout.
 */
class GarageUnlockActivity : Activity() {

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        current = WeakReference(this)
        setShowWhenLocked(true)
        setTurnScreenOn(true)

        val km = getSystemService(KeyguardManager::class.java)
        if (km == null || !km.isKeyguardLocked) {
            done(true)
            return
        }
        km.requestDismissKeyguard(this, object : KeyguardManager.KeyguardDismissCallback() {
            override fun onDismissSucceeded() = done(true)
            override fun onDismissCancelled() = done(false)
            override fun onDismissError() = done(false)
        })
    }

    private fun done(ok: Boolean) {
        GarageAccessibilityService.instance?.onUnlockResult(ok)
        finish()
    }

    override fun onDestroy() {
        if (current?.get() === this) current = null
        super.onDestroy()
    }

    companion object {
        @Volatile private var current: WeakReference<GarageUnlockActivity>? = null

        /** Closes a PIN prompt that nobody answered. */
        fun cancel() {
            current?.get()?.finish()
        }
    }
}
