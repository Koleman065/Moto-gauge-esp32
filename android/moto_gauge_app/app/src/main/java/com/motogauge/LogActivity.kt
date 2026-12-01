package com.motogauge

import android.app.Activity
import android.content.ClipData
import android.content.ClipboardManager
import android.content.Context
import android.content.Intent
import android.graphics.Bitmap
import android.graphics.Color
import android.graphics.Typeface
import android.os.Bundle
import android.os.Handler
import android.os.Looper
import android.view.MenuItem
import android.widget.ImageView
import android.widget.LinearLayout
import android.widget.TextView
import android.widget.Toast

/** Troubleshooting screen: the running log, the raw data last sent, and a link restart. */
class LogActivity : Activity() {

    private lateinit var rawView: TextView
    private lateinit var logView: TextView
    private lateinit var iconView: ImageView
    private var shownMask: ByteArray? = null
    private val main = Handler(Looper.getMainLooper())
    private val refresh = object : Runnable {
        override fun run() {
            update()
            main.postDelayed(this, 1000)
        }
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        Ui.backArrow(this)
        val page = Ui.page(this)

        Ui.button(page, "Copy debug log") {
            val cm = getSystemService(Context.CLIPBOARD_SERVICE) as ClipboardManager
            cm.setPrimaryClip(ClipData.newPlainText("gauge log", GaugeLink.dump()))
            Toast.makeText(this, "Log copied", Toast.LENGTH_SHORT).show()
        }
        Ui.button(page, "Restart gauge link") {
            stopService(Intent(this, GaugeService::class.java))
            main.postDelayed({ Perms.startLink(this) }, 500)
        }

        rawView = Ui.small(page)
        Ui.small(page, "Maneuver icon sent to the gauge:")
        iconView = ImageView(this).apply {
            setBackgroundColor(Color.BLACK)
            scaleType = ImageView.ScaleType.FIT_CENTER
        }
        page.addView(iconView, LinearLayout.LayoutParams(Ui.dp(this, 96), Ui.dp(this, 96)))

        logView = TextView(this).apply {
            typeface = Typeface.MONOSPACE
            textSize = 10f
            setTextIsSelectable(true)
        }
        page.addView(logView)
    }

    override fun onResume() {
        super.onResume()
        main.post(refresh)
    }

    override fun onPause() {
        main.removeCallbacks(refresh)
        super.onPause()
    }

    override fun onOptionsItemSelected(item: MenuItem): Boolean =
        Ui.handleBack(this, item) || super.onOptionsItemSelected(item)

    private fun update() {
        rawView.text = "Gauge link: ${GaugeLink.ble?.status ?: "service stopped"}\n" +
            "Last nav: ${GaugeLink.lastNav ?: "-"}\n" +
            "Last music: ${GaugeLink.lastMusic ?: "-"}"
        val mask = GaugeLink.lastIcon
        if (mask !== shownMask) {
            shownMask = mask
            if (mask == null) {
                iconView.setImageBitmap(null)
            } else {
                val px = IntArray(64 * 64) {
                    val v = mask[it].toInt() and 0xFF
                    Color.argb(255, v, v, v)
                }
                val bmp = Bitmap.createBitmap(64, 64, Bitmap.Config.ARGB_8888)
                bmp.setPixels(px, 0, 64, 0, 0, 64, 64)
                iconView.setImageBitmap(bmp)
            }
        }
        val text = GaugeLink.dump()
        if (text != logView.text.toString()) logView.text = text
    }
}
