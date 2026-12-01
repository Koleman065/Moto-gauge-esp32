package com.motogauge

import android.accessibilityservice.AccessibilityService
import android.app.KeyguardManager
import android.content.Context
import android.content.Intent
import android.os.Handler
import android.os.Looper
import android.os.PowerManager
import android.os.SystemClock
import android.view.accessibility.AccessibilityEvent
import android.view.accessibility.AccessibilityNodeInfo

/**
 * Presses the garage door button in the myQ app on the rider's behalf. myQ has no way in
 * for other apps, so this opens it and taps the door on screen, like a finger would.
 *
 * Needs "Accessibility" access for Moto Gauge (Settings > Accessibility > Moto Gauge).
 *
 * Sequence for one request:
 *   1. wake + unlock the phone if needed (GarageUnlockActivity; needs Extend Unlock)
 *   2. open myQ and wait for the door to appear on screen (DoorFinder picks the button)
 *   3. press it (skipped in a dry run) and watch the door's status text for a change
 *   4. put the phone back: lock it again, or return to the app that was showing
 * If myQ is redesigned, DoorFinder falls back to a guess; a guess that makes the status
 * change is saved and used from then on.
 * Every step is written to the debug log with the prefix MYQ, including what myQ had on
 * screen, so the matching can be tuned from "Copy debug log".
 */
class GarageAccessibilityService : AccessibilityService() {

    private val main = Handler(Looper.getMainLooper())
    private var lastForegroundPkg: String? = null

    // ---- state of the request in progress (main thread only) -----------------------
    private var running = false
    private var dryRun = false
    private var deadline = 0L
    private var returnTo: String? = null
    private var relock = false
    private var sawMyq = false
    private var dumped = false
    private var lastNote = ""
    private var pressedAt = 0L
    private var guessOnly = false
    private var found: DoorFinder.Found? = null
    private var verified = false

    override fun onServiceConnected() {
        instance = this
        GaugeLink.log("MYQ accessibility service connected")
        Perms.startLink(this)        // same reason as in the notification listener
    }

    override fun onDestroy() {
        GaugeLink.log("MYQ accessibility service stopped by Android")
        if (instance === this) instance = null
        main.removeCallbacksAndMessages(null)
        super.onDestroy()
    }

    override fun onInterrupt() {}

    /** Only used to remember which app was in front, so it can be brought back afterwards. */
    override fun onAccessibilityEvent(event: AccessibilityEvent) {
        if (event.eventType != AccessibilityEvent.TYPE_WINDOW_STATE_CHANGED) return
        val pkg = event.packageName?.toString() ?: return
        if (pkg == MYQ || pkg == packageName || pkg == "com.android.systemui") return
        if (!running) lastForegroundPkg = pkg
    }

    // ---- 1. start ------------------------------------------------------------------
    private fun start(dry: Boolean, guess: Boolean) {
        if (running) {
            GaugeLink.log("MYQ request ignored: one is already in progress")
            return
        }
        if (packageManager.getLaunchIntentForPackage(MYQ) == null) {
            GaugeLink.garageStatus("myQ not installed")
            return
        }
        val km = getSystemService(KeyguardManager::class.java)
        val pm = getSystemService(PowerManager::class.java)
        val locked = km?.isKeyguardLocked == true
        val screenOn = pm?.isInteractive == true

        running = true
        dryRun = dry
        sawMyq = false
        dumped = false
        lastNote = ""
        guessOnly = guess
        found = null
        verified = false
        relock = locked || !screenOn
        returnTo = lastForegroundPkg
        deadline = SystemClock.elapsedRealtime() + TIMEOUT_MS
        GaugeLink.log("MYQ start dryRun=$dry locked=$locked screenOn=$screenOn returnTo=$returnTo")
        GaugeLink.garageStatus("Opening myQ")

        if (relock) {
            try {
                startActivity(
                    Intent(this, GarageUnlockActivity::class.java)
                        .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK or Intent.FLAG_ACTIVITY_NO_ANIMATION)
                )
            } catch (e: Exception) {
                fail("Can't wake phone", "unlock activity: ${e.javaClass.simpleName}: ${e.message}")
                return
            }
            main.postDelayed(poll, POLL_MS)      // also covers a PIN prompt nobody answers
        } else {
            openMyq()
        }
    }

    /** Called by GarageUnlockActivity. */
    fun onUnlockResult(ok: Boolean) {
        main.post {
            if (!running || sawMyq) return@post
            if (ok) {
                GaugeLink.log("MYQ phone unlocked")
                openMyq()
            } else {
                fail("Phone locked", "keyguard was not dismissed")
            }
        }
    }

    // ---- 2. open myQ and wait for the door --------------------------------------------
    private fun openMyq() {
        val launch = packageManager.getLaunchIntentForPackage(MYQ)
        if (launch == null) {
            fail("myQ not installed", "no launch intent")
            return
        }
        try {
            startActivity(launch.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK))
        } catch (e: Exception) {
            fail("Can't open myQ", "launch: ${e.javaClass.simpleName}: ${e.message}")
            return
        }
        sawMyq = true
        main.removeCallbacks(poll)
        main.postDelayed(poll, POLL_MS)
    }

    private val poll = object : Runnable {
        override fun run() {
            if (!running) return
            val timedOut = SystemClock.elapsedRealtime() > deadline
            val root = try { rootInActiveWindow } catch (_: Exception) { null }
            val inMyq = root?.packageName?.toString() == MYQ

            if (inMyq) {
                if (!dumped) {
                    dumped = true
                    dump("first screen", root)
                }
                val target = findDoor(root)
                if (target != null) {
                    press(target)
                    return
                }
            }
            if (timedOut) {
                if (inMyq) dump("at timeout", root)
                when {
                    !sawMyq -> fail("Phone locked", "timed out waiting for unlock")
                    !inMyq -> fail("myQ didn't open", "front app is ${root?.packageName}")
                    else -> fail("Door not found", "gave up looking for \"${doorName()}\"")
                }
                return
            }
            main.postDelayed(this, POLL_MS)
        }
    }

    /** The myQ screen as plain data for DoorFinder, plus the real nodes in the same order. */
    private fun flatten(root: AccessibilityNodeInfo): Pair<List<UiNode>, List<AccessibilityNodeInfo>> {
        val plain = ArrayList<UiNode>()
        val real = ArrayList<AccessibilityNodeInfo>()
        walk(root, 0) { n, depth ->
            plain.add(UiNode(depth, idOf(n), n.text?.toString(), n.contentDescription?.toString(), n.isClickable))
            real.add(n)
        }
        return Pair(plain, real)
    }

    private fun findDoor(root: AccessibilityNodeInfo): AccessibilityNodeInfo? {
        val (plain, real) = flatten(root)
        return when (val o = DoorFinder.find(plain, doorName(), loadLearned(), prefs().getInt(KEY_SKIP, 0), guessOnly)) {
            is DoorFinder.Missing -> {
                note(o.note)
                null
            }
            is DoorFinder.Found -> {
                found = o
                note("door status=\"${o.status}\" -> ${o.note}")
                real[o.index]
            }
        }
    }

    /** Logs a line once, not on every poll. */
    private fun note(msg: String) {
        if (msg == lastNote) return
        lastNote = msg
        GaugeLink.log("MYQ $msg")
    }

    private fun idOf(n: AccessibilityNodeInfo): String? = n.viewIdResourceName?.substringAfterLast('/')

    // ---- 3. press ------------------------------------------------------------------
    private fun press(target: AccessibilityNodeInfo) {
        val f = found
        val before = DoorFinder.word(f?.status)
        if (dryRun) {
            GaugeLink.log("MYQ dry run: would press [${describe(target)}] - nothing pressed")
            GaugeLink.garageStatus(
                when {
                    f?.how == DoorFinder.How.GUESS -> "Found by guess"
                    before.isNotEmpty() -> "Found: $before"
                    else -> "Dry run: found"
                }
            )
            running = false                       // leave myQ open so it can be looked at
            return
        }
        val ok = target.performAction(AccessibilityNodeInfo.ACTION_CLICK)
        GaugeLink.log("MYQ pressed [${describe(target)}] accepted=$ok")
        if (!ok) {
            fail("Press refused", "performAction returned false")
            return
        }
        val guessing = f?.how == DoorFinder.How.GUESS
        // Say which way it is going, from what myQ showed just before the press.
        GaugeLink.garageStatus(
            when {
                guessing -> "Trying a button"
                before == "closed" -> "Opening door"
                before == "open" -> "Closing door"
                else -> "Door pressed"
            }
        )
        // Record what myQ shows next (a confirmation? the door moving?) for tuning.
        main.postDelayed({
            val root = try { rootInActiveWindow } catch (_: Exception) { null }
            if (root != null && root.packageName?.toString() == MYQ) dump("after press", root)
        }, 1500)
        pressedAt = SystemClock.elapsedRealtime()
        main.postDelayed({ verify(before) }, VERIFY_POLL_MS)
    }

    /**
     * Proof that the right thing was pressed: the door's status text changes
     * ("Closed for 8 hours" -> "Opening"). A guessed button is only saved after this.
     */
    private fun verify(before: String) {
        if (!running) return
        val elapsed = SystemClock.elapsedRealtime() - pressedAt
        if (!verified) {
            val root = try { rootInActiveWindow } catch (_: Exception) { null }
            if (root != null && root.packageName?.toString() == MYQ) {
                val now = DoorFinder.word(DoorFinder.statusOf(flatten(root).first, doorName()))
                if (now.isNotEmpty() && before.isNotEmpty() && now != before) {
                    verified = true
                    GaugeLink.log("MYQ confirmed: door status went \"$before\" -> \"$now\"")
                }
            }
        }
        val f = found
        val guessing = f?.how == DoorFinder.How.GUESS
        val wait = if (guessing) GUESS_VERIFY_MS else AFTER_PRESS_MS
        if (elapsed < wait && !(verified && elapsed >= AFTER_PRESS_MS)) {
            main.postDelayed({ verify(before) }, VERIFY_POLL_MS)
            return
        }
        if (!verified) GaugeLink.log("MYQ not confirmed: door status still \"$before\" after ${elapsed / 1000} s")
        if (guessing) {
            if (verified) {
                saveLearned(f.asLearned)
                GaugeLink.log("MYQ learned the new door button: ${f.asLearned}")
                GaugeLink.garageStatus("Learned button")
            } else {
                prefs().edit().putBoolean(KEY_GUESS_FAILED, true).apply()
                GaugeLink.garageStatus("No change seen")
                // A wrong button usually opens some other myQ page: step back out of it so
                // the next attempt starts from the door list again.
                performGlobalAction(GLOBAL_ACTION_BACK)
                main.postDelayed({ finish() }, 600)
                return
            }
        }
        finish()
    }

    // ---- 4. put the phone back -------------------------------------------------------
    private fun fail(status: String, detail: String) {
        GaugeLink.log("MYQ FAILED: $detail")
        GaugeLink.garageStatus(status)
        finish()
    }

    private fun finish() {
        if (!running) return
        running = false
        main.removeCallbacks(poll)
        GarageUnlockActivity.cancel()
        if (relock) {
            performGlobalAction(GLOBAL_ACTION_LOCK_SCREEN)
            return
        }
        val back = returnTo?.let { packageManager.getLaunchIntentForPackage(it) }
        if (back != null) {
            try {
                startActivity(back.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK))
                return
            } catch (_: Exception) { }
        }
        performGlobalAction(GLOBAL_ACTION_HOME)
    }

    // ---- helpers -------------------------------------------------------------------
    private fun prefs() = getSharedPreferences(PREFS, Context.MODE_PRIVATE)

    private fun doorName(): String = prefs().getString(KEY_DOOR, DEFAULT_DOOR)?.trim() ?: ""

    private fun loadLearned(): LearnedButton? {
        val p = prefs()
        if (!p.getBoolean(KEY_LEARNED, false)) return null
        return LearnedButton(p.getString(KEY_LEARNED_ID, null), p.getString(KEY_LEARNED_HINT, "") ?: "", p.getInt(KEY_LEARNED_ORD, 0))
    }

    private fun saveLearned(b: LearnedButton) {
        prefs().edit()
            .putBoolean(KEY_LEARNED, true)
            .putString(KEY_LEARNED_ID, b.id)
            .putString(KEY_LEARNED_HINT, b.hint)
            .putInt(KEY_LEARNED_ORD, b.ordinal)
            .putInt(KEY_SKIP, 0)
            .putBoolean(KEY_GUESS_FAILED, false)
            .apply()
    }

    private fun walk(node: AccessibilityNodeInfo?, depth: Int, visit: (AccessibilityNodeInfo, Int) -> Unit) {
        if (node == null || depth > 40) return
        visit(node, depth)
        for (i in 0 until node.childCount) {
            val child = try { node.getChild(i) } catch (_: Exception) { null }
            walk(child, depth + 1, visit)
        }
    }

    private fun describe(n: AccessibilityNodeInfo): String {
        val sb = StringBuilder()
        sb.append(n.className?.toString()?.substringAfterLast('.') ?: "?")
        n.viewIdResourceName?.let { sb.append(" id=").append(it.substringAfterLast('/')) }
        n.text?.let { sb.append(" text=\"").append(it.toString().take(60)).append('"') }
        n.contentDescription?.let { sb.append(" desc=\"").append(it.toString().take(60)).append('"') }
        if (n.isClickable) sb.append(" TAPPABLE")
        return sb.toString().replace('\n', ' ')
    }

    /** Logs everything on the myQ screen that has a label, an id or can be tapped. */
    private fun dump(label: String, root: AccessibilityNodeInfo) {
        val sb = StringBuilder("MYQ SCREEN ($label)\n")
        var lines = 0
        walk(root, 0) { node, depth ->
            val interesting = node.text != null || node.contentDescription != null ||
                node.viewIdResourceName != null || node.isClickable
            if (interesting && lines < DUMP_MAX_LINES) {
                lines++
                sb.append("   ").append(".".repeat(minOf(depth, 20))).append(describe(node)).append('\n')
            }
        }
        if (lines >= DUMP_MAX_LINES) sb.append("   (more not shown)\n")
        GaugeLink.log(sb.toString().trimEnd())
    }

    companion object {
        const val MYQ = "com.chamberlain.android.liftmaster.myq"
        const val PREFS = "garage"
        const val KEY_DOOR = "door_name"
        const val DEFAULT_DOOR = "Garage"
        const val KEY_LEARNED = "learned"
        const val KEY_LEARNED_ID = "learned_id"
        const val KEY_LEARNED_HINT = "learned_hint"
        const val KEY_LEARNED_ORD = "learned_ordinal"
        const val KEY_SKIP = "guess_skip"
        const val KEY_GUESS_FAILED = "guess_failed"

        private const val TIMEOUT_MS = 20_000L        // unlock + myQ start + door list loading
        private const val POLL_MS = 400L
        private const val AFTER_PRESS_MS = 5_000L     // give myQ time to send before leaving it
        private const val VERIFY_POLL_MS = 500L
        private const val GUESS_VERIFY_MS = 10_000L   // a guess gets longer to prove itself
        private const val DUMP_MAX_LINES = 120

        @Volatile var instance: GarageAccessibilityService? = null
            private set

        /** Entry point for the gauge's "garage" command and for the test buttons in the app. */
        fun trigger(dryRun: Boolean, guessOnly: Boolean = false) {
            val s = instance
            if (s == null) {
                GaugeLink.log("MYQ request dropped: accessibility access for Moto Gauge is off")
                GaugeLink.garageStatus("Setup needed")
                return
            }
            s.main.post { s.start(dryRun, guessOnly) }
        }
    }
}
