package com.motogauge

import android.app.Activity
import android.content.Context
import android.graphics.Typeface
import android.view.MenuItem
import android.view.View
import android.widget.Button
import android.widget.LinearLayout
import android.widget.ScrollView
import android.widget.TextView

/** Small helpers so every screen is built the same way (plain views, no layout files). */
object Ui {
    fun dp(ctx: Context, v: Int): Int = (v * ctx.resources.displayMetrics.density + 0.5f).toInt()

    /** A scrolling vertical page with standard margins; returns the column to add views to. */
    fun page(activity: Activity): LinearLayout {
        val col = LinearLayout(activity).apply {
            orientation = LinearLayout.VERTICAL
            val p = dp(activity, 20)
            setPadding(p, p, p, p)
        }
        activity.setContentView(ScrollView(activity).apply {
            fitsSystemWindows = true
            addView(col)
        })
        return col
    }

    /** Adds the back arrow to the title bar of a secondary screen. */
    fun backArrow(activity: Activity) {
        activity.actionBar?.setDisplayHomeAsUpEnabled(true)
    }

    /** Call from onOptionsItemSelected: closes the screen when the back arrow is pressed. */
    fun handleBack(activity: Activity, item: MenuItem): Boolean {
        if (item.itemId == android.R.id.home) {
            activity.finish()
            return true
        }
        return false
    }

    fun heading(parent: LinearLayout, text: String): TextView = TextView(parent.context).apply {
        this.text = text
        textSize = 20f
        typeface = Typeface.DEFAULT_BOLD
        setPadding(0, dp(context, 12), 0, dp(context, 4))
        parent.addView(this)
    }

    fun body(parent: LinearLayout, text: String = ""): TextView = TextView(parent.context).apply {
        this.text = text
        textSize = 16f
        setPadding(0, dp(context, 4), 0, dp(context, 4))
        parent.addView(this)
    }

    fun small(parent: LinearLayout, text: String = ""): TextView = TextView(parent.context).apply {
        this.text = text
        textSize = 13f
        alpha = 0.7f
        setPadding(0, dp(context, 2), 0, dp(context, 6))
        parent.addView(this)
    }

    fun button(parent: LinearLayout, label: String, onClick: () -> Unit): Button = Button(parent.context).apply {
        text = label
        isAllCaps = false
        setOnClickListener { onClick() }
        parent.addView(this)
    }

    fun gap(parent: LinearLayout, dpHeight: Int = 12) {
        parent.addView(View(parent.context), LinearLayout.LayoutParams(1, dp(parent.context, dpHeight)))
    }

    /** Plain-language version of GaugeBle.status. */
    fun linkText(status: String?): String = when {
        status == null || status == "stopped" || status == "idle" -> "Not running"
        status == "connected" -> "Connected"
        status.startsWith("scanning") -> "Looking for the gauge..."
        status.startsWith("connecting") || status.startsWith("connected,") -> "Connecting..."
        status.startsWith("pairing:") -> "Pairing - type the code shown on the gauge"
        status == "disconnected" -> "Disconnected - retrying"
        else -> status.replaceFirstChar { it.uppercase() }
    }
}
