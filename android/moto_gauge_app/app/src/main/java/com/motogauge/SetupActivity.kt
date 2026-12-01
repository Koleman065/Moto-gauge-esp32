package com.motogauge

import android.app.Activity
import android.content.Context
import android.content.Intent
import android.graphics.Color
import android.os.Bundle
import android.os.Handler
import android.os.Looper
import android.provider.Settings
import android.view.MenuItem
import android.view.View
import android.widget.Button
import android.widget.EditText
import android.widget.LinearLayout
import android.widget.TextView
import android.widget.Toast

/**
 * Guided setup, one step per page: first the link to the gauge, then (optional) the garage
 * door through myQ. Each step says what to do, has one button that does it or opens the
 * right settings page, and shows whether it is done. Steps can be revisited at any time.
 */
class SetupActivity : Activity() {

    private class Step(
        val part: String,
        val title: String,
        val text: String,
        val action: String? = null,
        val onAction: (() -> Unit)? = null,
        /** Returns (status text, done?) or null when the app has no way to check this step. */
        val check: (() -> Pair<String, Boolean>)? = null,
        val showDoorName: Boolean = false,
    )

    private lateinit var steps: List<Step>
    private var index = 0

    private lateinit var progressView: TextView
    private lateinit var titleView: TextView
    private lateinit var textView: TextView
    private lateinit var doorNameView: EditText
    private lateinit var actionButton: Button
    private lateinit var statusView: TextView
    private lateinit var backButton: Button
    private lateinit var nextButton: Button

    private val main = Handler(Looper.getMainLooper())
    private val refresh = object : Runnable {
        override fun run() {
            updateStatus()
            main.postDelayed(this, 1000)
        }
    }

    private fun garagePrefs() = getSharedPreferences(GarageAccessibilityService.PREFS, Context.MODE_PRIVATE)

    private fun permStep(part: String, item: Perms.Item, text: String) = Step(
        part, item.title, text, item.action, { item.request(this) },
        { if (item.isGranted(this)) Pair("Done", true) else Pair("Not done yet", false) },
    )

    private fun buildSteps(): List<Step> {
        val gauge = "Gauge"
        val garage = "Garage door (optional)"
        return listOf(
            Step(
                gauge, "Turn the gauge on",
                "Power up the gauge. Its screen should read \"Waiting for phone\" with a red " +
                    "Bluetooth symbol at the top.\n\nKeep it within a few feet of the phone for the rest of setup.",
            ),
            permStep(gauge, Perms.BLUETOOTH, "Lets the phone find and talk to the gauge. Tap Allow, then allow \"Nearby devices\"."),
            permStep(gauge, Perms.NOTIFICATIONS, "Lets the app show a small \"Linked to your gauge\" notification while it is running."),
            permStep(
                gauge, Perms.NOTIFICATION_ACCESS,
                "This is how directions and music reach the gauge: the app reads Google Maps' " +
                    "navigation notification and what's playing.\n\nTap the button, then turn on Moto Gauge.\n\n" +
                    "If the switch is greyed out: open App info for Moto Gauge, tap the three-dot menu, " +
                    "choose \"Allow restricted settings\", then try again.",
            ),
            permStep(gauge, Perms.BACKGROUND, "Stops Android from putting the app to sleep during a ride."),
            Step(
                gauge, "Pair with the gauge",
                "Tap Connect. The gauge shows a 6-digit code and the phone asks for it - type the " +
                    "code in.\n\nThis is only needed once. To pair a different phone later, hold the " +
                    "gauge's knob in for 5 seconds first.",
                "Connect", { Perms.startLink(this) },
                {
                    val s = GaugeLink.ble?.status
                    Pair(Ui.linkText(s), s == "connected")
                },
            ),
            permStep(
                gauge, Perms.AUTO_START,
                "With this on, Android starts the link by itself whenever the gauge powers up - " +
                    "no need to open the app before a ride.\n\nTap the button and pick \"MotoGauge\" from the list.",
            ),
            Step(
                gauge, "Try it",
                "Start a route in Google Maps and play some music. Within a few seconds the gauge " +
                    "should show the next turn and the track.\n\nTurn the knob to skip tracks, push it to " +
                    "play/pause, hold it to change screens.\n\nThat's the gauge done. Tap Next to set up " +
                    "the garage door, or close this guide if you don't use myQ.",
            ),
            Step(
                garage, "Get myQ ready",
                "Install the myQ app, sign in, and check you can open and close the door from myQ " +
                    "itself.\n\nThen type the door's name below, exactly as myQ shows it under the door.",
                check = {
                    if (packageManager.getLaunchIntentForPackage(GarageAccessibilityService.MYQ) != null)
                        Pair("myQ is installed", true)
                    else Pair("myQ is not installed", false)
                },
                showDoorName = true,
            ),
            permStep(
                garage, Perms.ACCESSIBILITY,
                "myQ offers no way in for other apps, so Moto Gauge opens myQ and taps the door " +
                    "button for you. That needs Accessibility access.\n\nTap the button, find Moto Gauge " +
                    "under Installed apps, and turn it on.\n\nIf the switch is greyed out: App info for " +
                    "Moto Gauge, three-dot menu, \"Allow restricted settings\", then try again.",
            ),
            Step(
                garage, "Keep the phone unlocked near the gauge",
                "The phone will be locked in your pocket, so it has to unlock itself for a moment. " +
                    "Add the gauge as a trusted device:\n\n" +
                    "Samsung: Settings > Lock screen and AOD > Extend Unlock > Trusted devices\n" +
                    "Others: Settings > Security > Extend Unlock > Trusted devices\n\n" +
                    "Add \"MotoGauge\".\n\nThe app can't check this one for you. Android only keeps an " +
                    "already-unlocked phone unlocked, for up to 4 hours.",
                "Open security settings",
                {
                    try {
                        startActivity(Intent(Settings.ACTION_SECURITY_SETTINGS))
                    } catch (e: Exception) {
                        Toast.makeText(this, "Open Settings and search for \"Extend Unlock\"", Toast.LENGTH_LONG).show()
                    }
                },
            ),
            Step(
                garage, "Dry run",
                "Stand where you can see the door. Tap the button: the app opens myQ and finds " +
                    "your door but presses nothing.\n\nCome back here afterwards. You should see \"Found: closed\" " +
                    "(or open) below.",
                "Dry run", { GarageAccessibilityService.trigger(dryRun = true) },
                {
                    val s = GaugeLink.lastGarageStatus
                    Pair(if (s == null) "Not tried yet" else "Result: $s", s?.startsWith("Found") == true)
                },
            ),
            Step(
                garage, "Real test from the gauge",
                "Lock the phone and put it in your pocket.\n\nOn the gauge, hold the knob until the " +
                    "Garage screen shows, then push the knob twice. The gauge shows \"Opening door\" or " +
                    "\"Closing door\" and the door moves.\n\nIf the gauge shows \"Phone locked\", the trusted-device " +
                    "step isn't working yet. For anything else, open Debug log from the menu.",
                check = {
                    val s = GaugeLink.lastGarageStatus
                    Pair(
                        if (s == null) "Waiting for a request from the gauge" else "Last result: $s",
                        s == "Opening door" || s == "Closing door" || s == "Door pressed",
                    )
                },
            ),
        )
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        Ui.backArrow(this)
        steps = buildSteps()
        index = savedInstanceState?.getInt("index") ?: 0
        val page = Ui.page(this)

        progressView = Ui.small(page)
        titleView = Ui.heading(page, "")
        textView = Ui.body(page)
        doorNameView = EditText(this).apply {
            setSingleLine()
            hint = "Door name in myQ"
            setText(garagePrefs().getString(GarageAccessibilityService.KEY_DOOR, GarageAccessibilityService.DEFAULT_DOOR))
        }
        page.addView(doorNameView)
        Ui.gap(page, 8)
        actionButton = Ui.button(page, "") { steps[index].onAction?.invoke() }
        statusView = Ui.body(page)
        Ui.gap(page, 16)

        val nav = LinearLayout(this).apply { orientation = LinearLayout.HORIZONTAL }
        backButton = Button(this).apply {
            text = "Back"
            isAllCaps = false
            setOnClickListener { go(index - 1) }
        }
        nextButton = Button(this).apply {
            isAllCaps = false
            setOnClickListener { if (index == steps.size - 1) finish() else go(index + 1) }
        }
        nav.addView(backButton, LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.WRAP_CONTENT, 1f))
        nav.addView(nextButton, LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.WRAP_CONTENT, 1f))
        page.addView(nav)

        show()
    }

    override fun onSaveInstanceState(outState: Bundle) {
        super.onSaveInstanceState(outState)
        outState.putInt("index", index)
    }

    private fun go(to: Int) {
        saveDoorName()
        index = to.coerceIn(0, steps.size - 1)
        show()
    }

    private fun show() {
        val s = steps[index]
        title = "Setup: ${s.part}"
        progressView.text = "Step ${index + 1} of ${steps.size}"
        titleView.text = s.title
        textView.text = s.text
        doorNameView.visibility = if (s.showDoorName) View.VISIBLE else View.GONE
        actionButton.visibility = if (s.action != null) View.VISIBLE else View.GONE
        actionButton.text = s.action ?: ""
        backButton.isEnabled = index > 0
        nextButton.text = if (index == steps.size - 1) "Finish" else "Next"
        updateStatus()
    }

    private fun updateStatus() {
        val result = steps[index].check?.invoke()
        if (result == null) {
            statusView.text = ""
            return
        }
        statusView.text = result.first
        statusView.setTextColor(if (result.second) Color.rgb(0x4C, 0xAF, 0x50) else Color.rgb(0xFF, 0x70, 0x43))
    }

    private fun saveDoorName() {
        garagePrefs().edit()
            .putString(GarageAccessibilityService.KEY_DOOR, doorNameView.text.toString().trim())
            .apply()
    }

    override fun onResume() {
        super.onResume()
        Perms.observeAll(this)
        main.post(refresh)
    }

    override fun onPause() {
        saveDoorName()
        main.removeCallbacks(refresh)
        super.onPause()
    }

    override fun onRequestPermissionsResult(
        requestCode: Int, permissions: Array<out String>, grantResults: IntArray,
    ) {
        super.onRequestPermissionsResult(requestCode, permissions, grantResults)
        Perms.startLink(this)
        updateStatus()
    }

    override fun onActivityResult(requestCode: Int, resultCode: Int, data: Intent?) {
        super.onActivityResult(requestCode, resultCode, data)
        if (requestCode == Perms.REQ_ASSOC && resultCode == RESULT_OK) Perms.observeAll(this)
        updateStatus()
    }

    override fun onOptionsItemSelected(item: MenuItem): Boolean =
        Ui.handleBack(this, item) || super.onOptionsItemSelected(item)
}
