package com.motogauge

/** One element of the myQ screen, in the order myQ lists them. Plain data, no Android types. */
data class UiNode(
    val depth: Int,
    val id: String?,
    val text: String?,
    val desc: String?,
    val tappable: Boolean,
)

/** A button that was found by guessing and then confirmed by the door's status changing. */
data class LearnedButton(val id: String?, val hint: String, val ordinal: Int)

/**
 * Decides which element of the myQ screen is the door button. Three methods, in order:
 *
 *  1. BUILT_IN - myQ's layout as of October 2026: device_name, device_status and
 *     device_state_icon side by side. Exact and fast.
 *  2. LEARNED  - a button remembered from an earlier successful guess.
 *  3. GUESS    - layout-independent: find the label that reads exactly the door's name
 *     (the one with an open/closed status next to it, which rules out a camera of the same
 *     name), then rank the tappable elements that follow it. Things that look like
 *     settings/camera/close are dropped, things that look like a door control come first.
 *
 * A guess is only trusted after the press: GarageAccessibilityService watches the door's
 * status text, and saves the button as LEARNED when it changes.
 */
object DoorFinder {
    enum class How { BUILT_IN, LEARNED, GUESS }

    sealed class Outcome
    class Found(
        val index: Int,               // which node to press
        val how: How,
        val status: String?,          // myQ's status text for the door, if any
        val asLearned: LearnedButton, // what to remember if this turns out to be right
        val note: String,
    ) : Outcome()
    class Missing(val note: String) : Outcome()

    private val STATE = Regex("\\b(open|opened|opening|close|closed|closing|stopped)\\b")
    private val AVOID = listOf("setting", "camera", "wifi", "close_button", "share", "snooze", "tip", "history", "menu", "toolbar", "switcher", "navigation")
    private val PREFER = listOf("state", "door", "toggle", "control", "garage", "action", "open")
    private const val MAX_CANDIDATES = 6
    private const val LOOKAHEAD = 40

    /**
     * @param skip       GUESS only: how many ranked candidates to pass over (earlier ones failed)
     * @param guessOnly  ignore BUILT_IN and LEARNED (used by "try the next candidate")
     */
    fun find(nodes: List<UiNode>, doorName: String, learned: LearnedButton?, skip: Int, guessOnly: Boolean): Outcome {
        val name = doorName.trim().lowercase()
        if (name.isEmpty()) return Missing("no door name set in Moto Gauge")

        if (!guessOnly) builtIn(nodes, name)?.let { return it }

        val label = findLabel(nodes, name)
            ?: return Missing("nothing on screen is labelled \"$name\"")
        val status = statusAfter(nodes, label, name)
        val tappables = tappablesAfter(nodes, label, name)
        if (tappables.isEmpty()) return Missing("found the label \"$name\" but nothing tappable after it")

        fun remember(i: Int) = LearnedButton(nodes[i].id, hint(nodes, i), tappables.indexOf(i))

        if (!guessOnly && learned != null) {
            val hit = tappables.firstOrNull { i ->
                if (learned.id != null) nodes[i].id == learned.id
                else nodes[i].id == null && hint(nodes, i) == learned.hint && tappables.indexOf(i) == learned.ordinal
            }
            if (hit != null) {
                return Found(hit, How.LEARNED, status, remember(hit), "learned button [${show(nodes, hit)}]")
            }
        }

        val usable = tappables.filter { i -> AVOID.none { hint(nodes, i).contains(it) } }
        val ranked = usable.filter { i -> PREFER.any { hint(nodes, i).contains(it) } } +
            usable.filter { i -> PREFER.none { hint(nodes, i).contains(it) } }
        if (skip >= ranked.size) {
            return Missing("no more candidates to try (${ranked.size} looked plausible, all tried)")
        }
        val pick = ranked[skip]
        return Found(
            pick, How.GUESS, status, remember(pick),
            "guess ${skip + 1} of ${ranked.size} [${show(nodes, pick)}]",
        )
    }

    /** The door's status text right now ("Closed for 8 hours"), whichever layout is showing. */
    fun statusOf(nodes: List<UiNode>, doorName: String): String? {
        val name = doorName.trim().lowercase()
        val b = builtIn(nodes, name)
        if (b != null) return b.status
        val label = findLabel(nodes, name) ?: return null
        return statusAfter(nodes, label, name)
    }

    /** First word of a status text, lower case: "closed", "open", "opening", ... */
    fun word(status: String?): String = status?.trim()?.substringBefore(' ')?.lowercase() ?: ""

    // ---- 1. myQ's known layout -------------------------------------------------------
    private fun builtIn(nodes: List<UiNode>, name: String): Found? {
        val at = nodes.indices.firstOrNull {
            nodes[it].id == "device_name" && nodes[it].text?.trim()?.lowercase() == name
        } ?: return null
        var status: String? = null
        for (i in at + 1 until nodes.size) {
            val n = nodes[i]
            when (n.id) {
                "device_name" -> return null
                "device_status" -> status = n.text
                "device_state_icon" -> if (n.tappable) {
                    return Found(
                        i, How.BUILT_IN, status, LearnedButton(n.id, hint(nodes, i), 0),
                        "known layout [${show(nodes, i)}]",
                    )
                }
            }
        }
        return null
    }

    // ---- 3. layout-independent search ------------------------------------------------
    private fun isLabel(n: UiNode, name: String) =
        n.text?.trim()?.lowercase() == name && n.id?.contains("camera") != true

    private fun findLabel(nodes: List<UiNode>, name: String): Int? {
        val labels = nodes.indices.filter { isLabel(nodes[it], name) }
        return labels.firstOrNull { statusAfter(nodes, it, name) != null } ?: labels.firstOrNull()
    }

    private fun statusAfter(nodes: List<UiNode>, label: Int, name: String): String? {
        var seenTexts = 0
        for (i in label + 1 until minOf(nodes.size, label + LOOKAHEAD)) {
            val n = nodes[i]
            if (isLabel(n, name)) break
            val t = n.text ?: continue
            if (STATE.containsMatchIn(t.lowercase())) return t
            if (++seenTexts >= 3) break                  // the status sits right next to the name
        }
        return null
    }

    private fun tappablesAfter(nodes: List<UiNode>, label: Int, name: String): List<Int> {
        val out = ArrayList<Int>()
        var statuses = 0
        for (i in label + 1 until minOf(nodes.size, label + LOOKAHEAD)) {
            if (isLabel(nodes[i], name)) break
            // A second open/closed text means the next door's row has started: never go there.
            val t = nodes[i].text
            if (t != null && STATE.containsMatchIn(t.lowercase()) && ++statuses >= 2) break
            if (nodes[i].tappable) {
                out.add(i)
                if (out.size >= MAX_CANDIDATES) break
            }
        }
        return out
    }

    /** Ids and descriptions of a node and everything inside it, for keyword matching. */
    private fun hint(nodes: List<UiNode>, i: Int): String {
        val sb = StringBuilder()
        fun add(n: UiNode) {
            n.id?.let { sb.append(it).append(' ') }
            n.desc?.let { sb.append(it).append(' ') }
        }
        add(nodes[i])
        var j = i + 1
        while (j < nodes.size && nodes[j].depth > nodes[i].depth) {
            add(nodes[j])
            j++
        }
        return sb.toString().trim().lowercase()
    }

    private fun show(nodes: List<UiNode>, i: Int): String =
        "id=${nodes[i].id} looks like \"${hint(nodes, i).take(60)}\""
}
