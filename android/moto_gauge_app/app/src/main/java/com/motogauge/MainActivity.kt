package com.motogauge

import android.app.Activity
import android.content.Context
import android.content.Intent
import android.graphics.Typeface
import android.os.Bundle
import android.os.Handler
import android.os.Looper
import android.view.Menu
import android.view.MenuItem
import android.widget.Button
import android.widget.TextView
import org.json.JSONObject

/**
 * Home screen: what the gauge link is doing right now, and nothing else. Setup, permissions,
 * garage settings and the debug log live behind the menu. The link starts by itself, here
 * and (once auto-start is set up) whenever Android sees the gauge.
 */
class MainActivity : Activity() {

    private lateinit var linkView: TextView
    private lateinit var navView: TextView
    private lateinit var musicView: TextView
    private lateinit var garageView: TextView
    private lateinit var attentionView: TextView
    private lateinit var attentionButton: Button

    private val main = Handler(Looper.getMainLooper())
    private val refresh = object : Runnable {
        override fun run() {
            updateViews()
            main.postDelayed(this, 1000)
        }
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        val page = Ui.page(this)

        Ui.small(page, "GAUGE")
        linkView = Ui.body(page).apply {
            textSize = 26f
            typeface = Typeface.DEFAULT_BOLD
        }
        Ui.gap(page)
        Ui.small(page, "NAVIGATION")
        navView = Ui.body(page)
        Ui.small(page, "MUSIC")
        musicView = Ui.body(page)
        Ui.small(page, "GARAGE DOOR")
        garageView = Ui.body(page)

        Ui.gap(page, 20)
        attentionView = Ui.body(page)
        attentionButton = Ui.button(page, "Fix in Permissions") {
            startActivity(Intent(this, PermissionsActivity::class.java))
        }
        Ui.gap(page, 20)
        Ui.small(page, "Setup guide, permissions, garage door settings and the debug log are in the menu (top right).")
    }

    override fun onCreateOptionsMenu(menu: Menu): Boolean {
        menu.add(0, MENU_SETUP, 0, "Setup guide")
        menu.add(0, MENU_PERMS, 1, "Permissions")
        menu.add(0, MENU_GARAGE, 2, "Garage door")
        menu.add(0, MENU_LOG, 3, "Debug log")
        return true
    }

    override fun onOptionsItemSelected(item: MenuItem): Boolean {
        val target = when (item.itemId) {
            MENU_SETUP -> SetupActivity::class.java
            MENU_PERMS -> PermissionsActivity::class.java
            MENU_GARAGE -> GarageActivity::class.java
            MENU_LOG -> LogActivity::class.java
            else -> return super.onOptionsItemSelected(item)
        }
        startActivity(Intent(this, target))
        return true
    }

    override fun onResume() {
        super.onResume()
        Perms.observeAll(this)
        Perms.startLink(this)
        Perms.promptNext(this)
        main.post(refresh)
    }

    override fun onPause() {
        main.removeCallbacks(refresh)
        super.onPause()
    }

    override fun onDestroy() {
        Perms.dismissPrompt()
        super.onDestroy()
    }

    override fun onActivityResult(requestCode: Int, resultCode: Int, data: Intent?) {
        super.onActivityResult(requestCode, resultCode, data)
        if (requestCode == Perms.REQ_ASSOC && resultCode == RESULT_OK) Perms.observeAll(this)
    }

    override fun onRequestPermissionsResult(
        requestCode: Int, permissions: Array<out String>, grantResults: IntArray,
    ) {
        super.onRequestPermissionsResult(requestCode, permissions, grantResults)
        Perms.startLink(this)
        Perms.promptNext(this)
    }

    private fun updateViews() {
        linkView.text = if (!Perms.hasBt(this)) "Bluetooth not allowed" else Ui.linkText(GaugeLink.ble?.status)
        navView.text = navSummary(GaugeLink.lastNav)
        musicView.text = musicSummary(GaugeLink.lastMusic)
        garageView.text = garageSummary()

        val missing = Perms.missing(this)
        if (missing.isEmpty()) {
            attentionView.text = ""
            attentionButton.visibility = android.view.View.GONE
        } else {
            attentionView.text = "Needs attention: " + missing.joinToString(", ") { it.title }
            attentionButton.visibility = android.view.View.VISIBLE
        }
    }

    private fun navSummary(json: String?): String {
        if (json == null) return "No navigation"
        return try {
            val o = JSONObject(json)
            val dist = o.optString("d")
            val what = o.optString("s").ifEmpty { o.optString("m") }
            if (dist.isEmpty() && o.optInt("a") == 0) "No navigation"
            else listOf(dist, what).filter { it.isNotEmpty() }.joinToString("  -  ")
        } catch (e: Exception) {
            "No navigation"
        }
    }

    private fun musicSummary(json: String?): String {
        if (json == null) return "Nothing playing"
        return try {
            val o = JSONObject(json)
            val title = o.optString("t")
            if (title.isEmpty()) "Nothing playing"
            else listOf(title, o.optString("r")).filter { it.isNotEmpty() }.joinToString("  -  ") +
                if (o.optInt("p") == 1) "" else "  (paused)"
        } catch (e: Exception) {
            "Nothing playing"
        }
    }

    private fun garageSummary(): String {
        if (!Perms.ACCESSIBILITY.isGranted(this)) return "Not set up (optional - see Setup guide)"
        val door = getSharedPreferences(GarageAccessibilityService.PREFS, Context.MODE_PRIVATE)
            .getString(GarageAccessibilityService.KEY_DOOR, GarageAccessibilityService.DEFAULT_DOOR)
        val last = GaugeLink.lastGarageStatus
        return "Ready - door \"$door\"" + if (last != null) "\nLast: $last" else ""
    }

    companion object {
        private const val MENU_SETUP = 1
        private const val MENU_PERMS = 2
        private const val MENU_GARAGE = 3
        private const val MENU_LOG = 4
    }
}
