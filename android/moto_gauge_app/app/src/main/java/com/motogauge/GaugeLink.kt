package com.motogauge

import android.os.Handler
import android.os.Looper
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale

/** Process-wide hub shared by the foreground service, the notification listener and the UI. */
object GaugeLink {
    @Volatile var ble: GaugeBle? = null
    @Volatile var lastNav: String? = null
    @Volatile var lastMusic: String? = null
    @Volatile var lastIcon: ByteArray? = null
    /** Most recent garage result ("Opening door", "Phone locked", ...), for the app's screens. */
    @Volatile var lastGarageStatus: String? = null
    /** Set by the notification listener; handles commands coming from the gauge. */
    @Volatile var commandHandler: ((String) -> Unit)? = null

    private val main = Handler(Looper.getMainLooper())
    private val logBuf = StringBuilder()
    private val fmt = SimpleDateFormat("HH:mm:ss", Locale.US)

    @Synchronized
    fun log(line: String) {
        logBuf.append(fmt.format(Date())).append(' ').append(line).append('\n')
        if (logBuf.length > 60000) logBuf.delete(0, logBuf.length - 48000)
    }

    @Synchronized
    fun dump(): String = logBuf.toString()

    fun sendNav(json: String) {
        if (json == lastNav) return
        lastNav = json
        ble?.sendNav(json)
    }

    fun sendIcon(mask: ByteArray?) {
        if (mask == null) {
            if (lastIcon == null) return
            lastIcon = null
            ble?.sendIcon(null)
            return
        }
        val prev = lastIcon
        if (prev != null && prev.contentEquals(mask)) return
        lastIcon = mask
        log("icon changed -> sending ${mask.size} bytes (gauge link: ${ble?.status ?: "service stopped"})")
        ble?.sendIcon(mask)
    }

    fun sendMusic(json: String) {
        if (json == lastMusic) return
        lastMusic = json
        ble?.sendMusic(json)
    }

    fun handleCommand(cmd: String) {
        if (cmd.startsWith("boot:")) {
            log("GAUGE BOOTED, reset reason = ${cmd.removePrefix("boot:")}")
            return
        }
        log("gauge command: $cmd")
        if (cmd == "garage") {
            GarageAccessibilityService.trigger(dryRun = false)
            return
        }
        main.post { commandHandler?.invoke(cmd) }
    }

    /** Progress of a garage request: goes to the debug log and to the gauge's garage screen. */
    fun garageStatus(text: String) {
        log("garage status: $text")
        lastGarageStatus = text
        ble?.sendGarageStatus(Txt.clip(Txt.ascii(text), 40))
    }
}
