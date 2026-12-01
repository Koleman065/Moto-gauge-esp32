package com.motogauge

import android.app.Notification
import android.content.ComponentName
import android.content.Context
import android.content.Intent
import android.graphics.Bitmap
import android.graphics.Canvas
import android.media.AudioManager
import android.media.MediaMetadata
import android.media.session.MediaController
import android.media.session.MediaSessionManager
import android.media.session.PlaybackState
import android.os.Handler
import android.os.Looper
import android.os.SystemClock
import android.service.notification.NotificationListenerService
import android.service.notification.StatusBarNotification
import android.view.KeyEvent
import org.json.JSONObject
import java.util.zip.CRC32

/**
 * Needs "Notification access". Does two jobs:
 *  1. reads Google Maps' ongoing navigation notification -> nav JSON
 *  2. tracks the active media session (YouTube Music, SiriusXM, ...) -> music JSON,
 *     and executes play/pause/next/prev/volume commands coming from the gauge.
 *     If play is pressed while nothing is active, it restarts the last app that played.
 */
class GaugeNotificationListener : NotificationListenerService() {

    private val main = Handler(Looper.getMainLooper())
    private var msm: MediaSessionManager? = null
    private var controller: MediaController? = null
    private var navKey: String? = null
    private var lastKeys: String = ""
    private var lastCompact: String = ""
    private var iconNullLogged = false
    private var lastIconError = ""
    private var connected = false

    // "Play" pressed with no media app running: 0 idle, 1 asked Android to resume, 2 opened the app
    private var resumeStage = 0
    private var resumeDeadline = 0L
    private var resumePlaySent = false

    private val component by lazy { ComponentName(this, GaugeNotificationListener::class.java) }

    private val sessionsListener =
        MediaSessionManager.OnActiveSessionsChangedListener { list -> pickController(list) }

    private val mediaCb = object : MediaController.Callback() {
        override fun onMetadataChanged(metadata: MediaMetadata?) = pushMusic()
        override fun onPlaybackStateChanged(state: PlaybackState?) = pushMusic()
    }

    private val ticker = object : Runnable {
        override fun run() {
            if (!connected) return
            try {
                pickController(msm?.getActiveSessions(component))
            } catch (_: SecurityException) { }
            pushMusic()
            main.postDelayed(this, 1000)
        }
    }

    // ---- lifecycle -----------------------------------------------------------
    override fun onListenerConnected() {
        connected = true
        GaugeLink.log("notification listener connected")
        // Android reconnects this listener by itself whenever the app's process comes back
        // (after an update, after "Close all", after a reboot). Use that moment to bring the
        // gauge link back too, so it never depends on the app having been opened.
        Perms.startLink(this)
        GaugeLink.commandHandler = { handleCommand(it) }
        lastPlayedPkg = mediaPrefs().getString("last_pkg", null)
        msm = getSystemService(MediaSessionManager::class.java)
        try {
            msm?.addOnActiveSessionsChangedListener(sessionsListener, component)
            pickController(msm?.getActiveSessions(component))
        } catch (e: SecurityException) {
            GaugeLink.log("media sessions denied: ${e.message}")
        }
        try {
            activeNotifications?.forEach { handleMaps(it) }
        } catch (_: Exception) { }
        main.removeCallbacks(ticker)
        main.post(ticker)
    }

    override fun onListenerDisconnected() {
        connected = false
        GaugeLink.log("notification listener disconnected")
        main.removeCallbacks(ticker)
        main.removeCallbacks(resumeCheck)
        resumeStage = 0
        GaugeLink.commandHandler = null
        controller?.unregisterCallback(mediaCb)
        controller = null
        try { msm?.removeOnActiveSessionsChangedListener(sessionsListener) } catch (_: Exception) { }
    }

    // ---- Google Maps ---------------------------------------------------------
    override fun onNotificationPosted(sbn: StatusBarNotification) = handleMaps(sbn)

    override fun onNotificationRemoved(sbn: StatusBarNotification) {
        if (sbn.packageName == MAPS && sbn.key == navKey) {
            navKey = null
            GaugeLink.log("navigation ended")
            GaugeLink.sendNav(NAV_CLEARED)
            GaugeLink.sendIcon(null)
        }
    }

    private fun handleMaps(sbn: StatusBarNotification) {
        if (sbn.packageName != MAPS) return
        val n = sbn.notification
        val ex = n.extras
        dumpMaps(sbn)

        val ongoing = (n.flags and Notification.FLAG_ONGOING_EVENT) != 0
        if (!ongoing) return

        // Newer Maps builds use a "live update" style notification; the distance and
        // next street are in the ongoingActivityNoti extras, the full instruction is the title.
        val primary = ex.getCharSequence("android.ongoingActivityNoti.primaryInfo")?.toString()
        val secondary = ex.getCharSequence("android.ongoingActivityNoti.secondaryInfo")?.toString()
        val nav = MapsParser.parse(
            listOf(
                primary, secondary,
                ex.getCharSequence(Notification.EXTRA_TEXT)?.toString(),
                ex.getCharSequence(Notification.EXTRA_BIG_TEXT)?.toString(),
            ),
            ex.getCharSequence(Notification.EXTRA_TITLE)?.toString(),
            ex.getCharSequence(Notification.EXTRA_SUB_TEXT)?.toString(),
        ) ?: return

        navKey = sbn.key
        val json = JSONObject()
            .put("a", nav.arrow)
            .put("d", Txt.clip(Txt.ascii(nav.dist), 15))
            .put("m", Txt.clip(Txt.ascii(nav.maneuver), 44))
            .put("s", Txt.clip(Txt.ascii(nav.street), 44))
            .put("eta", Txt.clip(Txt.ascii(nav.eta), 15))
            .put("rem", Txt.clip(Txt.ascii(nav.remaining), 15))
            .toString()
        GaugeLink.sendNav(json)
        val mask = iconMask(n)
        if (mask == null) {
            if (!iconNullLogged) {
                iconNullLogged = true
                GaugeLink.log("icon: none available in this notification")
            }
            GaugeLink.sendIcon(null)   // fall back to the gauge's symbol arrow
        } else {
            iconNullLogged = false
            GaugeLink.sendIcon(mask)
        }
    }

    /** Full field dump only when the set of fields changes, plus a compact line per change. */
    @Suppress("DEPRECATION")
    private fun dumpMaps(sbn: StatusBarNotification) {
        val n = sbn.notification
        val ex = n.extras
        val keys = ex.keySet().sorted()
        val keyStr = keys.joinToString(",")
        if (keyStr != lastKeys) {
            lastKeys = keyStr
            val sb = StringBuilder()
            sb.append("MAPS FULL id=${sbn.id} ongoing=${(n.flags and Notification.FLAG_ONGOING_EVENT) != 0}")
            sb.append(" cat=${n.category} ch=${n.channelId}\n")
            for (k in keys) {
                sb.append("   $k=").append(ex.get(k).toString().take(160).replace('\n', '|')).append('\n')
            }
            GaugeLink.log(sb.toString().trimEnd())
        }
        val compact = "NAV primary=${ex.getCharSequence("android.ongoingActivityNoti.primaryInfo")}" +
            " secondary=${ex.getCharSequence("android.ongoingActivityNoti.secondaryInfo")}" +
            " title=${ex.getCharSequence(Notification.EXTRA_TITLE)}" +
            " text=${ex.getCharSequence(Notification.EXTRA_TEXT)}" +
            " sub=${ex.getCharSequence(Notification.EXTRA_SUB_TEXT)}" +
            " icon=${iconHash(n)}"
        if (compact != lastCompact) {
            lastCompact = compact
            GaugeLink.log(compact)
        }
    }

    /** Renders the Maps maneuver icon to a 64x64 alpha mask (one byte per pixel). */
    private fun iconMask(n: Notification): ByteArray? {
        return try {
            val icon = n.getLargeIcon() ?: return null
            val d = icon.loadDrawable(this) ?: return null
            val w = if (d.intrinsicWidth > 0) d.intrinsicWidth else 128
            val h = if (d.intrinsicHeight > 0) d.intrinsicHeight else 128
            val src = Bitmap.createBitmap(w, h, Bitmap.Config.ARGB_8888)
            d.setBounds(0, 0, w, h)
            d.draw(Canvas(src))
            val scaled = Bitmap.createScaledBitmap(src, 64, 64, true)
            val px = IntArray(64 * 64)
            scaled.getPixels(px, 0, 64, 0, 0, 64, 64)
            val out = ByteArray(64 * 64)
            var sumA = 0L
            for (i in px.indices) {
                val a = px[i] ushr 24
                out[i] = a.toByte()
                sumA += a
            }
            if (sumA / px.size > 230) {   // fully opaque icon: fall back to inverted brightness
                for (i in px.indices) {
                    val r = (px[i] shr 16) and 0xFF
                    val g = (px[i] shr 8) and 0xFF
                    val b = px[i] and 0xFF
                    out[i] = (255 - (r * 299 + g * 587 + b * 114) / 1000).toByte()
                }
            }
            out
        } catch (e: Exception) {
            val msg = "icon render failed: ${e.javaClass.simpleName}: ${e.message}"
            if (msg != lastIconError) {
                lastIconError = msg
                GaugeLink.log(msg)
            }
            null
        }
    }

    /** Tiny fingerprint of the notification's icon, handy for mapping arrow shapes later. */
    private fun iconHash(n: Notification): String {
        return try {
            val icon = n.getLargeIcon() ?: n.smallIcon ?: return "none"
            val d = icon.loadDrawable(this) ?: return "nodrawable"
            val bmp = Bitmap.createBitmap(16, 16, Bitmap.Config.ARGB_8888)
            d.setBounds(0, 0, 16, 16)
            d.draw(Canvas(bmp))
            val px = IntArray(256)
            bmp.getPixels(px, 0, 16, 0, 0, 16, 16)
            val crc = CRC32()
            for (p in px) crc.update(if ((p ushr 24) > 128) 1 else 0)
            java.lang.Long.toHexString(crc.value)
        } catch (e: Exception) {
            "err"
        }
    }

    // ---- media ---------------------------------------------------------------
    /**
     * Which app the gauge follows: whatever is playing right now; otherwise the app that
     * played last, if it is still running. Another app that merely has a paused session
     * left over (e.g. YouTube Music sitting in the background after SiriusXM was closed)
     * is not picked up, so the gauge shows "Nothing playing" and play restarts the last app.
     */
    private fun pickController(list: List<MediaController>?) {
        val last = lastPlayedPkg
        val best = list?.firstOrNull { it.playbackState?.state == PlaybackState.STATE_PLAYING }
            ?: if (last != null) list?.firstOrNull { it.packageName == last } else list?.firstOrNull()
        if (best?.sessionToken == controller?.sessionToken) return
        controller?.unregisterCallback(mediaCb)
        controller = best
        best?.registerCallback(mediaCb, main)
        GaugeLink.log("media session: ${best?.packageName ?: "none"}")
        pushMusic()
    }

    private fun pushMusic() {
        val c = controller
        val md = c?.metadata
        val st = c?.playbackState

        val title = md?.getString(MediaMetadata.METADATA_KEY_TITLE) ?: ""
        val artist = md?.getString(MediaMetadata.METADATA_KEY_ARTIST)
            ?: md?.getString(MediaMetadata.METADATA_KEY_ALBUM_ARTIST) ?: ""
        val durS = ((md?.getLong(MediaMetadata.METADATA_KEY_DURATION) ?: 0L).coerceAtLeast(0L)) / 1000

        val playing = st?.state == PlaybackState.STATE_PLAYING ||
            st?.state == PlaybackState.STATE_BUFFERING
        if (st?.state == PlaybackState.STATE_PLAYING) rememberApp(c.packageName)
        var pos = 0L
        if (st != null) {
            pos = st.position
            if (st.state == PlaybackState.STATE_PLAYING) {
                pos += ((SystemClock.elapsedRealtime() - st.lastPositionUpdateTime) * st.playbackSpeed).toLong()
            }
        }
        var posS = pos.coerceAtLeast(0L) / 1000
        if (durS > 0) posS = minOf(posS, durS)

        val json = JSONObject()
            .put("t", Txt.clip(Txt.ascii(title), 48))
            .put("r", Txt.clip(Txt.ascii(artist), 48))
            .put("p", if (playing) 1 else 0)
            .put("pos", posS)
            .put("dur", durS)
            .toString()
        GaugeLink.sendMusic(json)
    }

    // ---- restart the last media app ------------------------------------------------
    private fun mediaPrefs() = getSharedPreferences("media", Context.MODE_PRIVATE)

    /** Remembers the app that is actually playing, so "play" can bring it back later. */
    private fun rememberApp(pkg: String) {
        if (pkg == lastPlayedPkg) return
        lastPlayedPkg = pkg
        mediaPrefs().edit().putString("last_pkg", pkg).apply()
        GaugeLink.log("last media app is now $pkg")
    }

    private var lastPlayedPkg: String? = null

    /**
     * Play was pressed on the gauge but the last media app isn't running. Two ways back:
     *  1. a "play" media key, which restarts an app without opening anything - used only
     *     when Android says the key would go to the right app (or no app is known yet);
     *  2. otherwise, or if the key brought nothing up, open the last app and tell it to play.
     */
    private fun resumeLastApp() {
        if (resumeStage != 0) return                      // already working on it
        val pkg = mediaPrefs().getString("last_pkg", null)
        val keyGoesTo = try { msm?.mediaKeyEventSessionPackageName ?: "" } catch (_: Exception) { "" }
        resumePlaySent = false
        if (pkg != null && keyGoesTo != pkg) {
            GaugeLink.log("play with $pkg not running (a media key would go to \"$keyGoesTo\"): opening it")
            if (openLastApp()) {
                resumeStage = 2
                resumeDeadline = SystemClock.elapsedRealtime() + RESUME_OPEN_WAIT_MS
                main.postDelayed(resumeCheck, RESUME_POLL_MS)
            }
            return
        }
        GaugeLink.log("play with nothing running: asking Android to resume (last app: ${pkg ?: "unknown"})")
        try {
            val am = getSystemService(AudioManager::class.java)
            val t = SystemClock.uptimeMillis()
            am.dispatchMediaKeyEvent(KeyEvent(t, t, KeyEvent.ACTION_DOWN, KeyEvent.KEYCODE_MEDIA_PLAY, 0))
            am.dispatchMediaKeyEvent(KeyEvent(t, t, KeyEvent.ACTION_UP, KeyEvent.KEYCODE_MEDIA_PLAY, 0))
        } catch (e: Exception) {
            GaugeLink.log("media key failed: ${e.message}")
        }
        resumeStage = 1
        resumeDeadline = SystemClock.elapsedRealtime() + RESUME_KEY_WAIT_MS
        main.postDelayed(resumeCheck, RESUME_POLL_MS)
    }

    private val resumeCheck = object : Runnable {
        override fun run() {
            if (resumeStage == 0 || !connected) {
                resumeStage = 0
                return
            }
            try {
                pickController(msm?.getActiveSessions(component))
            } catch (_: SecurityException) { }
            val c = controller
            if (c != null) {
                val state = c.playbackState?.state
                if (state == PlaybackState.STATE_PLAYING || state == PlaybackState.STATE_BUFFERING) {
                    GaugeLink.log("resumed: ${c.packageName} is playing")
                    resumeStage = 0
                    return
                }
                if (!resumePlaySent) {                    // the app is up but idle: start it
                    resumePlaySent = true
                    GaugeLink.log("resume: ${c.packageName} is running, sending play")
                    try { c.transportControls.play() } catch (_: Exception) { }
                    resumeDeadline = maxOf(resumeDeadline, SystemClock.elapsedRealtime() + RESUME_KEY_WAIT_MS)
                }
            }
            if (SystemClock.elapsedRealtime() > resumeDeadline) {
                if (resumeStage == 1 && c == null && openLastApp()) {
                    resumeStage = 2
                    resumeDeadline = SystemClock.elapsedRealtime() + RESUME_OPEN_WAIT_MS
                } else {
                    GaugeLink.log(
                        if (c == null) "resume gave up: no media app started"
                        else "resume gave up: ${c.packageName} did not start playing"
                    )
                    resumeStage = 0
                    return
                }
            }
            main.postDelayed(this, RESUME_POLL_MS)
        }
    }

    private fun openLastApp(): Boolean {
        val pkg = mediaPrefs().getString("last_pkg", null)
        if (pkg == null) {
            GaugeLink.log("resume: no media app has played yet, nothing to open")
            return false
        }
        val launch = packageManager.getLaunchIntentForPackage(pkg)
        if (launch == null) {
            GaugeLink.log("resume: $pkg is no longer installed")
            return false
        }
        return try {
            startActivity(launch.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK))
            GaugeLink.log("resume: opened $pkg")
            true
        } catch (e: Exception) {
            GaugeLink.log("resume: couldn't open $pkg: ${e.javaClass.simpleName}: ${e.message}")
            false
        }
    }

    private fun handleCommand(cmd: String) {
        val c = controller
        if (c == null) {
            if (cmd == "play_pause") resumeLastApp()
            else GaugeLink.log("command $cmd ignored: no active media session")
            return
        }
        try {
            when (cmd) {
                "play_pause" ->
                    if (c.playbackState?.state == PlaybackState.STATE_PLAYING) c.transportControls.pause()
                    else c.transportControls.play()
                "next" -> c.transportControls.skipToNext()
                "prev" -> c.transportControls.skipToPrevious()
                "vol_up" -> c.adjustVolume(AudioManager.ADJUST_RAISE, 0)
                "vol_down" -> c.adjustVolume(AudioManager.ADJUST_LOWER, 0)
                else -> GaugeLink.log("unknown command: $cmd")
            }
        } catch (e: Exception) {
            GaugeLink.log("command $cmd failed: ${e.message}")
        }
    }

    companion object {
        private const val MAPS = "com.google.android.apps.maps"
        private const val RESUME_POLL_MS = 500L
        private const val RESUME_KEY_WAIT_MS = 3_000L     // time for the media key to take effect
        private const val RESUME_OPEN_WAIT_MS = 10_000L   // time for the opened app to start playing
        private const val NAV_CLEARED =
            """{"a":0,"d":"","m":"No navigation","s":"","eta":"","rem":""}"""
    }
}
