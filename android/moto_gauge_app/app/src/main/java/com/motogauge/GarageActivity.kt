package com.motogauge

import android.app.Activity
import android.content.Context
import android.os.Bundle
import android.os.Handler
import android.os.Looper
import android.view.MenuItem
import android.widget.EditText
import android.widget.TextView
import android.widget.Toast

/** Garage door (myQ) settings: the door's name, test buttons, and re-learning after a myQ redesign. */
class GarageActivity : Activity() {

    private lateinit var doorNameView: EditText
    private lateinit var statusView: TextView
    private val main = Handler(Looper.getMainLooper())
    private val refresh = object : Runnable {
        override fun run() {
            update()
            main.postDelayed(this, 1000)
        }
    }

    private fun prefs() = getSharedPreferences(GarageAccessibilityService.PREFS, Context.MODE_PRIVATE)

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        Ui.backArrow(this)
        val page = Ui.page(this)

        statusView = Ui.body(page)

        Ui.heading(page, "Door name")
        Ui.small(page, "Exactly as myQ shows it under the door.")
        doorNameView = EditText(this).apply {
            setSingleLine()
            setText(prefs().getString(GarageAccessibilityService.KEY_DOOR, GarageAccessibilityService.DEFAULT_DOOR))
        }
        page.addView(doorNameView)

        Ui.heading(page, "Test")
        Ui.button(page, "Dry run: find the door, press nothing") {
            saveDoorName()
            GarageAccessibilityService.trigger(dryRun = true)
        }
        Ui.button(page, "Press the door button (door will move)") {
            saveDoorName()
            GarageAccessibilityService.trigger(dryRun = false)
        }

        Ui.heading(page, "After a myQ redesign")
        Ui.small(
            page,
            "Normally the app finds the new button by itself. Use these only if the gauge " +
                "shows \"No change seen\".",
        )
        Ui.button(page, "Try the next button candidate (may move door)") {
            saveDoorName()
            val p = prefs()
            if (p.getBoolean(GarageAccessibilityService.KEY_GUESS_FAILED, false)) {
                p.edit()
                    .putInt(GarageAccessibilityService.KEY_SKIP, p.getInt(GarageAccessibilityService.KEY_SKIP, 0) + 1)
                    .putBoolean(GarageAccessibilityService.KEY_GUESS_FAILED, false)
                    .apply()
            }
            GarageAccessibilityService.trigger(dryRun = false, guessOnly = true)
        }
        Ui.button(page, "Forget the learned button, start over") {
            prefs().edit()
                .putBoolean(GarageAccessibilityService.KEY_LEARNED, false)
                .putInt(GarageAccessibilityService.KEY_SKIP, 0)
                .putBoolean(GarageAccessibilityService.KEY_GUESS_FAILED, false)
                .apply()
            Toast.makeText(this, "Learned button forgotten", Toast.LENGTH_SHORT).show()
        }
    }

    private fun saveDoorName() {
        prefs().edit()
            .putString(GarageAccessibilityService.KEY_DOOR, doorNameView.text.toString().trim())
            .apply()
    }

    override fun onResume() {
        super.onResume()
        main.post(refresh)
    }

    override fun onPause() {
        saveDoorName()
        main.removeCallbacks(refresh)
        super.onPause()
    }

    override fun onOptionsItemSelected(item: MenuItem): Boolean =
        Ui.handleBack(this, item) || super.onOptionsItemSelected(item)

    private fun update() {
        val p = prefs()
        statusView.text = buildString {
            append("Garage control: ")
            append(if (Perms.ACCESSIBILITY.isGranted(this@GarageActivity)) "On" else "Off - turn it on in Permissions")
            append("\nFinding the button by: ")
            append(
                if (p.getBoolean(GarageAccessibilityService.KEY_LEARNED, false))
                    "learned button (${p.getString(GarageAccessibilityService.KEY_LEARNED_ID, null) ?: "by position"})"
                else "myQ's known layout"
            )
            GaugeLink.lastGarageStatus?.let { append("\nLast result: ").append(it) }
        }
    }
}
