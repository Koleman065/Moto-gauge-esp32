package com.motogauge

import android.Manifest
import android.app.Activity
import android.app.AlertDialog
import android.companion.AssociationInfo
import android.companion.AssociationRequest
import android.companion.BluetoothLeDeviceFilter
import android.companion.CompanionDeviceManager
import android.content.Context
import android.content.Intent
import android.content.IntentSender
import android.content.pm.PackageManager
import android.net.Uri
import android.os.PowerManager
import android.provider.Settings
import android.widget.Toast
import java.util.regex.Pattern

/**
 * Everything the app needs the rider to allow, in one place: what it is, why, whether it is
 * currently allowed, and how to ask for it. Used by the first-run pop-ups, the Permissions
 * screen and the setup guide, so they can never disagree.
 */
object Perms {
    const val REQ_RUNTIME = 1
    const val REQ_ASSOC = 1001
    private const val PREFS = "perms"
    private const val RESTRICTED_HINT =
        "\n\nIf the switch is greyed out: open App info for Moto Gauge, tap the three-dot menu, " +
            "choose \"Allow restricted settings\", then come back and try again."

    class Item(
        val key: String,
        val title: String,
        val why: String,
        val level: String,                 // "Required", "Recommended" or "Garage door only"
        val action: String,                // label of the button that asks for it
        val isGranted: (Context) -> Boolean,
        val request: (Activity) -> Unit,
    )

    val BLUETOOTH = Item(
        "bluetooth", "Bluetooth",
        "Lets the phone find and talk to the gauge.",
        "Required", "Allow",
        { hasBt(it) },
        { runtime(it, "bluetooth", arrayOf(Manifest.permission.BLUETOOTH_SCAN, Manifest.permission.BLUETOOTH_CONNECT)) },
    )
    val NOTIFICATIONS = Item(
        "notifications", "Show notifications",
        "Shows the small \"Linked to your gauge\" notification that keeps the link running.",
        "Recommended", "Allow",
        { it.checkSelfPermission(Manifest.permission.POST_NOTIFICATIONS) == PackageManager.PERMISSION_GRANTED },
        { runtime(it, "notifications", arrayOf(Manifest.permission.POST_NOTIFICATIONS)) },
    )
    val NOTIFICATION_ACCESS = Item(
        "notification_access", "Notification access",
        "Reads Google Maps' directions and what's playing, so they can be shown on the gauge. " +
            "On the next screen, turn on Moto Gauge." + RESTRICTED_HINT,
        "Required", "Open settings",
        { (Settings.Secure.getString(it.contentResolver, "enabled_notification_listeners") ?: "").contains(it.packageName) },
        { open(it, Intent(Settings.ACTION_NOTIFICATION_LISTENER_SETTINGS)) },
    )
    val BACKGROUND = Item(
        "background", "Run in the background",
        "Stops Android from putting the app to sleep mid-ride, which would freeze the gauge.",
        "Recommended", "Allow",
        { it.getSystemService(PowerManager::class.java)?.isIgnoringBatteryOptimizations(it.packageName) == true },
        { a ->
            try {
                a.startActivity(
                    Intent(Settings.ACTION_REQUEST_IGNORE_BATTERY_OPTIMIZATIONS, Uri.parse("package:${a.packageName}"))
                )
            } catch (e: Exception) {
                open(a, Intent(Settings.ACTION_IGNORE_BATTERY_OPTIMIZATION_SETTINGS))
            }
        },
    )
    val AUTO_START = Item(
        "auto_start", "Start when the gauge turns on",
        "Android wakes the app when it sees the gauge, so you never have to open it before a ride. " +
            "Turn the gauge on first, then pick \"MotoGauge\" from the list.",
        "Recommended", "Choose gauge",
        { isAssociated(it) },
        { associate(it) },
    )
    val ACCESSIBILITY = Item(
        "accessibility", "Garage door control",
        "Lets the app open myQ and press your garage door button when you ask from the gauge. " +
            "Skip this if you don't use myQ. On the next screen, find Moto Gauge under " +
            "Installed apps and turn it on." + RESTRICTED_HINT,
        "Garage door only", "Open settings",
        { (Settings.Secure.getString(it.contentResolver, Settings.Secure.ENABLED_ACCESSIBILITY_SERVICES) ?: "")
            .contains(it.packageName + "/") },
        { open(it, Intent(Settings.ACTION_ACCESSIBILITY_SETTINGS)) },
    )

    val all = listOf(BLUETOOTH, NOTIFICATIONS, NOTIFICATION_ACCESS, BACKGROUND, AUTO_START, ACCESSIBILITY)

    fun hasBt(ctx: Context): Boolean =
        ctx.checkSelfPermission(Manifest.permission.BLUETOOTH_CONNECT) == PackageManager.PERMISSION_GRANTED &&
            ctx.checkSelfPermission(Manifest.permission.BLUETOOTH_SCAN) == PackageManager.PERMISSION_GRANTED

    /** Required or recommended items that are currently off (garage is optional, so not counted). */
    fun missing(ctx: Context): List<Item> = all.filter { it !== ACCESSIBILITY && !it.isGranted(ctx) }

    // ---- first-run pop-ups ---------------------------------------------------------------
    // Per item: 0 = never asked, 1 = asked (don't nag), 2 = was seen allowed.
    // A pop-up appears when an item is off and it was either never asked (fresh install) or
    // was allowed before (so it has been removed since). "Not now" is respected after that.
    private var dialog: AlertDialog? = null

    /** Shows at most one pop-up; call from onResume so the next one follows the last. */
    fun promptNext(activity: Activity) {
        if (dialog?.isShowing == true || activity.isFinishing || activity.isDestroyed) return
        val prefs = activity.getSharedPreferences(PREFS, Context.MODE_PRIVATE)
        var ask: Item? = null
        var removed = false
        for (item in all) {
            val state = prefs.getInt("state_" + item.key, 0)
            if (item.isGranted(activity)) {
                if (state != 2) prefs.edit().putInt("state_" + item.key, 2).apply()
            } else if (ask == null && state != 1) {
                ask = item
                removed = state == 2
            }
        }
        val item = ask ?: return
        prefs.edit().putInt("state_" + item.key, 1).apply()
        var requested = false
        dialog = AlertDialog.Builder(activity)
            .setTitle(if (removed) "${item.title} was turned off" else item.title)
            .setMessage(item.why + "\n\n(" + item.level + ")")
            .setPositiveButton(item.action) { _, _ ->
                requested = true
                item.request(activity)
            }
            .setNegativeButton("Not now") { _, _ -> }
            .setOnDismissListener {
                dialog = null
                // "Not now" doesn't leave the screen, so move on to the next one here. After
                // "Allow" the next one follows when the rider comes back (onResume / result).
                if (!requested && !activity.isFinishing) promptNext(activity)
            }
            .show()
    }

    /** Call from onDestroy so a pop-up never outlives its screen. */
    fun dismissPrompt() {
        dialog?.let { if (it.isShowing) it.dismiss() }
        dialog = null
    }

    // ---- how each one is asked for ----------------------------------------------------------
    private fun open(a: Activity, intent: Intent) {
        try {
            a.startActivity(intent)
        } catch (e: Exception) {
            Toast.makeText(a, "Couldn't open that settings page", Toast.LENGTH_LONG).show()
        }
    }

    /**
     * Android stops showing its permission dialog after two refusals. When that has
     * happened, send the rider to the app's settings page instead of doing nothing.
     */
    private fun runtime(a: Activity, key: String, perms: Array<String>) {
        val prefs = a.getSharedPreferences(PREFS, Context.MODE_PRIVATE)
        val askedBefore = prefs.getBoolean("requested_$key", false)
        val canAsk = perms.any { a.shouldShowRequestPermissionRationale(it) }
        if (askedBefore && !canAsk) {
            Toast.makeText(a, "Tap Permissions and allow it there", Toast.LENGTH_LONG).show()
            open(a, Intent(Settings.ACTION_APPLICATION_DETAILS_SETTINGS, Uri.parse("package:${a.packageName}")))
            return
        }
        prefs.edit().putBoolean("requested_$key", true).apply()
        a.requestPermissions(perms, REQ_RUNTIME)
    }

    // ---- auto-start (companion device pairing) -------------------------------------------------
    private fun isAssociated(ctx: Context): Boolean =
        ctx.getSystemService(CompanionDeviceManager::class.java)?.myAssociations?.isNotEmpty() == true

    /** One-time link with the gauge through the system chooser. The gauge must be on. */
    private fun associate(a: Activity) {
        val cdm = a.getSystemService(CompanionDeviceManager::class.java)
        if (cdm == null) {
            Toast.makeText(a, "This phone doesn't support auto-start", Toast.LENGTH_LONG).show()
            return
        }
        val filter = BluetoothLeDeviceFilter.Builder()
            .setNamePattern(Pattern.compile(GaugeBle.DEVICE_NAME))
            .build()
        val request = AssociationRequest.Builder()
            .addDeviceFilter(filter)
            .setSingleDevice(true)
            .build()
        cdm.associate(request, a.mainExecutor, object : CompanionDeviceManager.Callback() {
            override fun onAssociationPending(intentSender: IntentSender) {
                try {
                    a.startIntentSenderForResult(intentSender, REQ_ASSOC, null, 0, 0, 0)
                } catch (e: Exception) {
                    GaugeLink.log("auto-start chooser failed: ${e.javaClass.simpleName}: ${e.message}")
                }
            }

            override fun onAssociationCreated(associationInfo: AssociationInfo) {
                GaugeLink.log("auto-start: paired with gauge")
                observeAll(a)
            }

            override fun onFailure(error: CharSequence?) {
                GaugeLink.log("auto-start pairing failed: $error")
                if (error?.toString() != "user_rejected") {
                    Toast.makeText(a, "Gauge not found - is it switched on?", Toast.LENGTH_LONG).show()
                }
            }
        })
    }

    /** Asks Android to wake the app whenever a paired gauge appears. Safe to call repeatedly. */
    fun observeAll(ctx: Context) {
        val cdm = ctx.getSystemService(CompanionDeviceManager::class.java) ?: return
        for (assoc in cdm.myAssociations) {
            val mac = assoc.deviceMacAddress?.toString() ?: continue
            try {
                cdm.startObservingDevicePresence(mac)
            } catch (e: Exception) {
                GaugeLink.log("auto-start observe failed: ${e.javaClass.simpleName}: ${e.message}")
            }
        }
    }

    /** Starts the link service if Bluetooth is allowed. Safe to call repeatedly. */
    fun startLink(ctx: Context) {
        if (!hasBt(ctx)) return
        try {
            ctx.startForegroundService(Intent(ctx, GaugeService::class.java))
        } catch (e: Exception) {
            GaugeLink.log("link start failed: ${e.javaClass.simpleName}: ${e.message}")
        }
    }
}
