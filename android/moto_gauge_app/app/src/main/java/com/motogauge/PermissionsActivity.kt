package com.motogauge

import android.app.Activity
import android.content.Intent
import android.graphics.Color
import android.os.Bundle
import android.view.MenuItem
import android.widget.Button
import android.widget.TextView

/** Every permission the app uses, whether it is on, and a button to turn it on. */
class PermissionsActivity : Activity() {

    private class Row(val item: Perms.Item, val status: TextView, val button: Button)
    private val rows = ArrayList<Row>()

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        Ui.backArrow(this)
        val page = Ui.page(this)
        Ui.small(page, "Green items are on. Tap the button under anything that is off.")
        for (item in Perms.all) {
            Ui.heading(page, item.title)
            val status = Ui.body(page)
            Ui.small(page, item.why)
            val button = Ui.button(page, item.action) { item.request(this) }
            rows.add(Row(item, status, button))
        }
    }

    override fun onResume() {
        super.onResume()
        Perms.observeAll(this)
        update()
    }

    override fun onWindowFocusChanged(hasFocus: Boolean) {
        super.onWindowFocusChanged(hasFocus)
        if (hasFocus) update()          // a system permission dialog just closed
    }

    override fun onRequestPermissionsResult(
        requestCode: Int, permissions: Array<out String>, grantResults: IntArray,
    ) {
        super.onRequestPermissionsResult(requestCode, permissions, grantResults)
        Perms.startLink(this)
        update()
    }

    override fun onActivityResult(requestCode: Int, resultCode: Int, data: Intent?) {
        super.onActivityResult(requestCode, resultCode, data)
        if (requestCode == Perms.REQ_ASSOC && resultCode == RESULT_OK) Perms.observeAll(this)
        update()
    }

    override fun onOptionsItemSelected(item: MenuItem): Boolean =
        Ui.handleBack(this, item) || super.onOptionsItemSelected(item)

    private fun update() {
        for (r in rows) {
            val on = r.item.isGranted(this)
            r.status.text = if (on) "On" else "Off  (${r.item.level})"
            r.status.setTextColor(if (on) Color.rgb(0x4C, 0xAF, 0x50) else Color.rgb(0xFF, 0x70, 0x43))
            r.button.visibility = if (on) android.view.View.GONE else android.view.View.VISIBLE
        }
    }
}
